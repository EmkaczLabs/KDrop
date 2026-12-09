//! Receiver discovery on a KDrop-owned link, following Owly 0.5's two paths.
use super::{Event, RadioProxy};
use owly_airdrop::driver::mdns::Mdns;
use owly_airdrop::driver::sender::Sender;
use owly_airdrop::proto::mdns::BrowseEvent;
use owly_radio::radio::MacAddr;
use std::collections::{HashMap, HashSet};
use std::io;
use std::net::{Ipv6Addr, SocketAddrV6};
use std::sync::Arc;
use std::time::Duration;
use tokio::sync::{Semaphore, mpsc};
use tokio::task::{AbortHandle, JoinSet};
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
    pub tx: mpsc::UnboundedSender<Event>,
    pub sender: Arc<Sender>,
}

// A live DNS-SD instance can announce before its TLS listener is ready.
const MDNS_ATTEMPTS: u32 = 6;
const MAX_MDNS_INSTANCES: usize = 128;
const MAX_CONCURRENT_KNOCKS: usize = 4;

struct Instance {
    addr: SocketAddrV6,
    flags: u32,
    name: Option<String>,
    task: AbortHandle,
}

async fn discover_name(sender: &Sender, addr: SocketAddrV6) -> io::Result<Option<String>> {
    let peer = timeout(ATTEMPT, sender.discover(addr)).await??;
    Ok(peer.map(|peer| peer.computer_name))
}

async fn discover_mdns_name(sender: &Sender, addr: SocketAddrV6) -> io::Result<Option<String>> {
    // Let Owly's own CONNECT_TIMEOUT / DISCOVER_TIMEOUT (10 s) apply for
    // mDNS-advertised endpoints, matching `owly browse` on slow channel-6 links.
    Ok(sender.discover(addr).await?.map(|peer| peer.computer_name))
}

async fn confirm_instance<F, Fut>(
    addr: SocketAddrV6,
    permits: Arc<Semaphore>,
    mut delay: Duration,
    probe: F,
) -> Option<String>
where
    F: Fn(SocketAddrV6) -> Fut,
    Fut: Future<Output = io::Result<Option<String>>>,
{
    for attempt in 1..=MDNS_ATTEMPTS {
        let result = {
            let _permit = permits.acquire().await.ok()?;
            probe(addr).await
        };
        if let Ok(Some(name)) = result {
            return Some(name);
        }
        // Owly also returns None for non-200 or incomplete responses.
        if attempt < MDNS_ATTEMPTS {
            tokio::time::sleep(delay).await;
            delay = (delay * 2).min(Duration::from_secs(4));
        }
    }
    None
}

impl Scan {
    fn emit(&self, update: Update) {
        let _ = self.tx.send(Event::Scan {
            generation: self.generation,
            update,
        });
    }

    fn listed(&self, addr: SocketAddrV6, name: String, flags: u32, mdns: bool) {
        self.emit(Update::Listed(Peer {
            address: addr,
            name,
            flags,
            mdns,
            awdl: !mdns,
        }));
    }

    async fn confirm_awdl(&self, addr: SocketAddrV6) -> bool {
        if let Ok(Some(name)) = discover_name(&self.sender, addr).await {
            // Owly's peer table supplies no TXT flags. Zero selects its sender
            // default without reporting an advertised DVZip capability.
            self.listed(addr, name, 0, false);
            return true;
        }
        false
    }

    pub async fn mdns(&self) {
        let Ok(mut browse) = Mdns::new(self.index).browse().await else {
            self.emit(Update::MdnsUnavailable);
            return;
        };
        let sender = self.sender.clone();
        self.mdns_events(
            &mut browse.events,
            Duration::from_millis(500),
            move |addr| {
                let sender = sender.clone();
                async move { discover_mdns_name(&sender, addr).await }
            },
        )
        .await;
        self.emit(Update::MdnsUnavailable);
    }

    fn withdraw(&self, instances: &mut HashMap<String, Instance>, id: &str) {
        let Some(old) = instances.remove(id) else {
            return;
        };
        old.task.abort();
        if old.name.is_some() {
            let alias = instances
                .values()
                .filter(|other| other.addr == old.addr)
                .find_map(|other| Some((other.name.as_ref()?, other.flags)));
            if let Some((name, flags)) = alias {
                self.listed(old.addr, name.clone(), flags, true);
            } else {
                self.emit(Update::Lost {
                    addr: old.addr,
                    mdns: true,
                });
            }
        }
    }

    async fn mdns_events<F, Fut>(
        &self,
        events: &mut mpsc::Receiver<BrowseEvent>,
        backoff: Duration,
        probe: F,
    ) where
        F: Fn(SocketAddrV6) -> Fut + Clone + Send + 'static,
        Fut: Future<Output = io::Result<Option<String>>> + Send,
    {
        let mut instances = HashMap::<String, Instance>::new();
        let mut jobs = JoinSet::new();
        let permits = Arc::new(Semaphore::new(MAX_CONCURRENT_KNOCKS));
        loop {
            tokio::select! {
                event = events.recv() => match event {
                    None => break,
                    Some(BrowseEvent::Lost(id)) => self.withdraw(&mut instances, &id),
                    Some(BrowseEvent::Found(found)) => {
                        let addr = scoped(found.addr, found.port, self.index, self.local);
                        if let Some(old) = instances.get_mut(&found.instance)
                            && Some(old.addr) == addr
                        {
                            if old.flags != found.flags {
                                old.flags = found.flags;
                                if let Some(name) = &old.name {
                                    self.listed(old.addr, name.clone(), old.flags, true);
                                }
                            }
                            continue;
                        }
                        self.withdraw(&mut instances, &found.instance);
                        let Some(addr) = addr else { continue };
                        if instances.len() >= MAX_MDNS_INSTANCES {
                            continue;
                        }
                        let id = found.instance.clone();
                        let probe = probe.clone();
                        let permits = permits.clone();
                        let task = jobs.spawn(async move {
                            (id, confirm_instance(addr, permits, backoff, probe).await)
                        });
                        instances.insert(found.instance, Instance {
                            addr, flags: found.flags, name: None, task,
                        });
                    }
                },
                joined = jobs.join_next_with_id(), if !jobs.is_empty() => {
                    // A completed job can still be queued after Lost or a
                    // replacement Found. Only the current instance may publish.
                    if let Some(Ok((job, (id, Some(name))))) = joined
                        && let Some(instance) = instances.get_mut(&id)
                        && instance.task.id() == job
                    {
                        instance.name = Some(name.clone());
                        self.listed(instance.addr, name, instance.flags, true);
                    }
                }
            }
        }
        for addr in instances
            .values()
            .filter(|i| i.name.is_some())
            .map(|i| i.addr)
            .collect::<HashSet<_>>()
        {
            self.emit(Update::Lost { addr, mdns: true });
        }
        // Dropping jobs also cancels all knocks when the enclosing scan ends.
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
                        if !listed.contains(&addr) && self.confirm_awdl(addr).await {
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
    timeout(Duration::from_secs(10), async {
        loop {
            match timeout(ATTEMPT, sender.discover(addr)).await {
                Ok(Ok(Some(peer))) if peer.computer_name == expected => return Ok(()),
                Ok(Ok(_)) => return Err(std::io::Error::other("Recipient changed or stopped receiving; find devices again")),
                _ => tokio::time::sleep(Duration::from_millis(750)).await,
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
            sender: Sender::new(sender::Config::new("Test sender", "0123456789ab"))
                .unwrap()
                .into(),
        };
        assert!(scan.confirm_awdl(addr).await);
        assert!(
            matches!(rx.recv().await, Some(Event::Scan { update: Update::Listed(Peer { name, flags: 0, mdns: false, awdl: true, .. }), .. }) if name == "Known receiver")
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
        assert!(!scan.confirm_awdl(addr).await);
        assert!(rx.try_recv().is_err());
    }

    fn browse_fixture() -> (Scan, mpsc::UnboundedReceiver<Event>) {
        use owly_airdrop::proto::sender::Config;
        #[allow(deprecated)]
        let _ = rustls::crypto::ring::default_provider().install_default();
        let (tx, rx) = mpsc::unbounded_channel();
        (
            Scan {
                index: 3,
                local: "fe80::1".parse().unwrap(),
                generation: 1,
                tx,
                sender: Sender::new(Config::new("Test sender", "0123456789ab"))
                    .unwrap()
                    .into(),
            },
            rx,
        )
    }

    fn announce(id: &str, port: u16) -> BrowseEvent {
        BrowseEvent::Found(owly_airdrop::proto::mdns::Found {
            instance: id.into(),
            host: "fixture".into(),
            port,
            addr: "fe80::2".parse().unwrap(),
            flags: 2,
        })
    }

    #[tokio::test]
    async fn mdns_retries_then_withdraws_changed_or_lost_endpoints_during_confirmation() {
        use tokio::sync::oneshot;
        let (scan, mut updates) = browse_fixture();
        let (events, mut rx) = mpsc::channel(8);
        let (attempts, mut knocks) = mpsc::unbounded_channel();
        let browser = tokio::spawn(async move {
            scan.mdns_events(&mut rx, Duration::from_millis(1), move |addr| {
                let (reply, result) = oneshot::channel();
                attempts.send((addr.port(), reply)).unwrap();
                async { result.await.unwrap() }
            })
            .await;
        });

        timeout(Duration::from_secs(3), async {
            events.send(announce("phone", 8770)).await.unwrap();
            let (port, first) = knocks.recv().await.unwrap();
            assert_eq!(port, 8770);
            first.send(Err(io::ErrorKind::ConnectionRefused.into())).unwrap();
            let (port, second) = knocks.recv().await.unwrap();
            assert_eq!(port, 8770);
            second.send(Ok(None)).unwrap();
            let (port, third) = knocks.recv().await.unwrap();
            assert_eq!(port, 8770);
            third.send(Ok(Some("awake".into()))).unwrap();
            assert!(matches!(updates.recv().await, Some(Event::Scan { update: Update::Listed(Peer { flags: 2, name, .. }), .. }) if name == "awake"));

            events.send(announce("phone", 8771)).await.unwrap();
            assert!(matches!(updates.recv().await, Some(Event::Scan { update: Update::Lost { addr, mdns: true }, .. }) if addr.port() == 8770));
            let (port, mut obsolete) = knocks.recv().await.unwrap();
            assert_eq!(port, 8771);
            events.send(announce("phone", 8772)).await.unwrap();
            obsolete.closed().await;
            let (port, mut withdrawn) = knocks.recv().await.unwrap();
            assert_eq!(port, 8772);
            events.send(BrowseEvent::Lost("phone".into())).await.unwrap();
            withdrawn.closed().await;

            events.send(announce("phone", 8773)).await.unwrap();
            let (port, current) = knocks.recv().await.unwrap();
            assert_eq!(port, 8773);
            current.send(Ok(Some("awake".into()))).unwrap();
            assert!(matches!(updates.recv().await, Some(Event::Scan { update: Update::Listed(Peer { address, .. }), .. }) if address.port() == 8773));
            events.send(BrowseEvent::Lost("phone".into())).await.unwrap();
            assert!(matches!(updates.recv().await, Some(Event::Scan { update: Update::Lost { addr, mdns: true }, .. }) if addr.port() == 8773));
            drop(events);
            browser.await.unwrap();
            assert!(updates.try_recv().is_err());
        }).await.expect("mDNS must keep processing changes during confirmation");
    }

    #[tokio::test]
    async fn mdns_bounds_attempts_for_unrecognized_and_unreachable_receivers() {
        let (scan, mut updates) = browse_fixture();
        let (events, mut rx) = mpsc::channel(8);
        let (attempts, mut knocks) = mpsc::unbounded_channel();
        let browser = tokio::spawn(async move {
            scan.mdns_events(&mut rx, Duration::ZERO, move |addr| {
                attempts.send(addr.port()).unwrap();
                async move {
                    if addr.port() == 8770 {
                        Ok(None)
                    } else {
                        Err(io::ErrorKind::TimedOut.into())
                    }
                }
            })
            .await;
        });
        events.send(announce("unrecognized", 8770)).await.unwrap();
        events.send(announce("unreachable", 8771)).await.unwrap();
        let mut observed = Vec::new();
        timeout(Duration::from_secs(3), async {
            for _ in 0..(2 * MDNS_ATTEMPTS) {
                observed.push(knocks.recv().await.unwrap());
            }
        })
        .await
        .unwrap();
        for port in [8770, 8771] {
            assert_eq!(
                observed.iter().filter(|&&p| p == port).count(),
                MDNS_ATTEMPTS as usize
            );
        }
        assert!(
            timeout(Duration::from_millis(30), knocks.recv())
                .await
                .is_err()
        );
        drop(events);
        browser.await.unwrap();
        assert!(updates.try_recv().is_err());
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
