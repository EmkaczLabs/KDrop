//! Receiver discovery on a KDrop-owned link, following Owly 0.5's two paths.
use super::{Event, RadioProxy};
use owly_airdrop::driver::mdns::Mdns;
use owly_airdrop::driver::sender::Sender;
use owly_airdrop::proto::mdns::{BrowseEvent, RECEIVER_FLAGS};
use owly_radio::radio::MacAddr;
use std::collections::{HashMap, HashSet};
use std::net::{Ipv6Addr, SocketAddrV6};
use std::time::Duration;
use tokio::sync::mpsc::UnboundedSender;
use tokio::time::timeout;

pub const APPLE_PORT: u16 = 8770;
const ATTEMPT: Duration = Duration::from_secs(3);

#[derive(Debug, Clone)]
pub struct Peer {
    pub address: SocketAddrV6,
    pub name: String,
    pub flags: u32,
    pub mdns: bool,
    pub awdl: bool,
}

#[derive(Debug)]
pub enum Update {
    Listed(Peer),
    Lost { addr: SocketAddrV6, mdns: bool },
    MdnsUnavailable,
    PeersUnavailable,
}

// Only a link-local address on the interface granted by the lease is eligible.
fn scoped(ip: Ipv6Addr, port: u16, index: u32, local: Ipv6Addr) -> Option<SocketAddrV6> {
    (index != 0 && port != 0 && ip.is_unicast_link_local() && ip != local)
        .then(|| SocketAddrV6::new(ip, port, 0, index))
}

pub struct Scan {
    pub index: u32,
    pub local: Ipv6Addr,
    pub generation: u64,
    pub tx: UnboundedSender<Event>,
    pub sender: Sender,
}

impl Scan {
    fn emit(&self, update: Update) {
        let _ = self.tx.send(Event::Scan {
            generation: self.generation,
            update,
        });
    }

    async fn confirm(&self, addr: SocketAddrV6, flags: u32, mdns: bool) -> bool {
        if let Ok(Ok(Some(peer))) = timeout(ATTEMPT, self.sender.discover(addr)).await {
            self.emit(Update::Listed(Peer {
                address: addr,
                name: peer.computer_name,
                flags,
                mdns,
                awdl: !mdns,
            }));
            return true;
        }
        false
    }

    pub async fn mdns(&self) {
        let Ok(mut browse) = Mdns::new(self.index).browse().await else {
            self.emit(Update::MdnsUnavailable);
            return;
        };
        let mut instances = HashMap::new();
        while let Some(event) = browse.events.recv().await {
            match event {
                BrowseEvent::Found(found) => {
                    if let Some(addr) = scoped(found.addr, found.port, self.index, self.local)
                        && self.confirm(addr, found.flags, true).await
                    {
                        instances.insert(found.instance, addr);
                    }
                }
                BrowseEvent::Lost(id) => {
                    if let Some(addr) = instances.remove(&id) {
                        self.emit(Update::Lost { addr, mdns: true });
                    }
                }
            }
        }
        self.emit(Update::MdnsUnavailable);
    }

    pub async fn peers(&self, radio: RadioProxy<'static>) {
        let mut listed = HashSet::new();
        let mut warned = false;
        loop {
            match radio.peers().await {
                Ok(peers) => {
                    let current: HashSet<_> = peers
                        .into_iter()
                        .filter_map(|row| {
                            let mac: MacAddr = row
                                .get("mac")?
                                .downcast_ref::<String>()
                                .ok()?
                                .parse()
                                .ok()?;
                            scoped(mac.link_local(), APPLE_PORT, self.index, self.local)
                        })
                        .collect();
                    for old in listed.difference(&current) {
                        self.emit(Update::Lost {
                            addr: *old,
                            mdns: false,
                        });
                    }
                    listed.retain(|addr| current.contains(addr));
                    for addr in current {
                        if !listed.contains(&addr)
                            && self
                                // Owly's AWDL peer list exposes the address,
                                // not the receiver's advertised feature flags.
                                // Keep this conservative so Sender selects a
                                // compatible format without claiming DVZip.
                                .confirm(addr, RECEIVER_FLAGS, false)
                                .await
                        {
                            listed.insert(addr);
                        }
                    }
                }
                Err(_) if !warned => {
                    self.emit(Update::PeersUnavailable);
                    warned = true;
                }
                Err(_) => {}
            }
            tokio::time::sleep(Duration::from_millis(500)).await;
        }
    }
}

/// Confirm the choice again before /Ask. Apple devices can rotate their AWDL
/// address. Names aren't authenticated, but a changed name invalidates the choice.
pub async fn reconfirm(sender: &Sender, addr: SocketAddrV6, expected: &str) -> std::io::Result<()> {
    timeout(Duration::from_secs(20), async {
        loop {
            match timeout(ATTEMPT, sender.discover(addr)).await {
                Ok(Ok(Some(peer))) if peer.computer_name == expected => return Ok(()),
                Ok(Ok(_)) => return Err(std::io::Error::other("Recipient changed or stopped receiving; find devices again")),
                _ => tokio::time::sleep(Duration::from_millis(500)).await,
            }
        }
    }).await.map_err(|_| std::io::Error::other("Recipient did not answer; unlock it, enable AirDrop for everyone and find devices again"))?
}

#[cfg(test)]
mod tests {
    use super::*;
    #[tokio::test]
    async fn confirms_real_discover_response_and_rejects_replaced_recipient() {
        use owly_airdrop::{
            driver::{
                receiver::{Options, Receiver},
                tls::Identity,
            },
            proto::{receiver, sender},
        };
        #[allow(deprecated)]
        let _ = rustls::crypto::ring::default_provider().install_default();
        let directory = tempfile::tempdir().unwrap();
        let identity = Identity::load_or_generate(directory.path()).unwrap();
        let opts = Options::new(
            receiver::Config::new("Known receiver".to_string()),
            directory.path().into(),
        );
        let (receiver, events) = Receiver::bind(
            SocketAddrV6::new(Ipv6Addr::LOCALHOST, 0, 0, 0),
            &identity,
            opts,
        )
        .await
        .unwrap();
        let addr = receiver.local_addr().unwrap();
        let serving = tokio::spawn(receiver.run());
        let (tx, mut rx) = tokio::sync::mpsc::unbounded_channel();
        let scan = Scan {
            index: 1,
            local: Ipv6Addr::LOCALHOST,
            generation: 1,
            tx,
            sender: Sender::new(sender::Config::new("Test sender", "0123456789ab")).unwrap(),
        };
        assert!(scan.confirm(addr, RECEIVER_FLAGS, true).await);
        assert!(
            matches!(rx.recv().await, Some(Event::Scan { update: Update::Listed(Peer { name, .. }), .. }) if name == "Known receiver")
        );
        assert!(
            reconfirm(&scan.sender, addr, "Changed receiver")
                .await
                .is_err()
        );
        assert!(
            reconfirm(&scan.sender, addr, "Known receiver")
                .await
                .is_ok()
        );
        drop(events);
        serving.await.unwrap();
        assert!(!scan.confirm(addr, RECEIVER_FLAGS, false).await);
        assert!(rx.try_recv().is_err());
    }

    #[test]
    fn only_dials_other_link_local_receivers_on_the_leased_interface() {
        let local = "fe80::1".parse().unwrap();
        let peer = "fe80::2".parse().unwrap();
        assert_eq!(
            scoped(peer, APPLE_PORT, 3, local),
            Some(SocketAddrV6::new(peer, 8770, 0, 3))
        );
        for ip in [
            local,
            Ipv6Addr::LOCALHOST,
            Ipv6Addr::UNSPECIFIED,
            "ff02::1".parse().unwrap(),
            "2001:db8::1".parse().unwrap(),
        ] {
            assert!(scoped(ip, APPLE_PORT, 3, local).is_none());
        }
        assert!(scoped(peer, 0, 3, local).is_none());
        assert!(scoped(peer, APPLE_PORT, 0, local).is_none());
    }
}
