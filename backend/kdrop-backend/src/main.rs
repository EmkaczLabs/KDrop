mod discovery;
mod wake;

use std::collections::{HashMap, HashSet};
use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::net::{Ipv6Addr, SocketAddrV6};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Weak};
use std::time::Duration;

use owly_airdrop::driver::mdns::{Mdns, Registration};
use owly_airdrop::driver::receiver::{Options as ReceiverOptions, Receiver, ReceiverEvent};
use owly_airdrop::driver::sender::{Event as SendEvent, Payload, Sender};
use owly_airdrop::driver::tls::Identity;
use owly_airdrop::proto::mdns::{self, Burst, RECEIVER_FLAGS, SUPPORTS_DVZIP, Service};
use owly_airdrop::proto::messages::Offer;
use owlyd::api::{self, LinkInfo, RadioProxy};
use serde_json::{Value, json};
use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
use tokio::sync::{mpsc, watch};
use tokio::task::JoinHandle;
use tokio::time::timeout;
use uuid::Uuid;

const RECEIVER_PORT: u16 = 8771;

const MAX_COMMAND_BYTES: usize = 1 << 20;
const MAX_BROWSE_SECONDS: u64 = 120;
const MAX_COMPRESSED_UPLOAD_BYTES: u64 = 8 << 30;
const MAX_UNCOMPRESSED_UPLOAD_BYTES: u64 = 8 << 30;
const MAX_ARCHIVE_ENTRIES: u32 = 4096;
const MAX_RECEIVER_CONNECTIONS: usize = 8;
const MAX_OUTGOING_FILE_BYTES: u64 = owly_airdrop::proto::archive::cpio::ODC_MAX_SIZE;
const MAX_OUTGOING_TOTAL_BYTES: u64 = 8 << 30;
const IPC_PROTOCOL_VERSION: u32 = 1;
const OWLY_API_VERSION: &str = "0.5.0";

fn is_stale_lease_error(error: &zbus::Error) -> bool {
    is_stale_lease_name(api::api_error(error).map(|(name, _)| name))
}

fn is_stale_lease_name(name: Option<&str>) -> bool {
    name == Some("StaleLease")
}

#[derive(Debug)]
enum Event {
    Json(Value),
    Receiver {
        generation: u64,
        event: Box<ReceiverEvent>,
    },
    Scan {
        generation: u64,
        update: discovery::Update,
    },
    SessionEnded {
        generation: u64,
        reason: &'static str,
    },

    DiscoveryFinished {
        generation: u64,
    },
    SenderStage {
        transfer_id: String,
        stage: &'static str,
    },
    SenderProgress {
        transfer_id: String,
        event: SendEvent,
    },
    SenderDone {
        transfer_id: String,
        result: Result<owly_airdrop::proto::sender::Outcome, String>,
    },
}

struct OutgoingTask {
    task: JoinHandle<()>,
    snapshot_cancelled: Arc<AtomicBool>,
    cancel_tx: watch::Sender<bool>,
}

struct App {
    event_tx: mpsc::UnboundedSender<Event>,
    radio: Option<RadioProxy<'static>>,
    _connection: Option<zbus::Connection>,
    lease: Option<u64>,
    link: Option<LinkInfo>,
    service_id: String,
    destination: PathBuf,
    display_name: String,
    confirmed_radio_impact: bool,
    registration: Option<Registration>,
    server_task: Option<JoinHandle<()>>,
    receiver_events_task: Option<JoinHandle<()>>,
    pending: HashMap<u64, owly_airdrop::driver::receiver::Request>,
    incoming_ids: HashMap<u64, u64>,
    next_transfer_id: u64,
    receiver_generation: u64,
    browse_generation: u64,
    peers: HashMap<String, discovery::Peer>,
    peer_generations: HashMap<String, u64>,
    monitor_task: Option<JoinHandle<()>>,
    wake: Weak<wake::WakeRegistration>,
    browse_task: Option<JoinHandle<()>>,
    outgoing: HashMap<String, OutgoingTask>,
}

impl App {
    fn new(event_tx: mpsc::UnboundedSender<Event>) -> Self {
        Self {
            event_tx,
            radio: None,
            _connection: None,
            lease: None,
            link: None,
            service_id: String::new(),
            destination: default_destination(),
            display_name: computer_name(),
            confirmed_radio_impact: false,
            registration: None,
            server_task: None,
            receiver_events_task: None,
            pending: HashMap::new(),
            incoming_ids: HashMap::new(),
            next_transfer_id: initial_transfer_id(),
            receiver_generation: 0,
            browse_generation: 0,
            peers: HashMap::new(),
            peer_generations: HashMap::new(),
            monitor_task: None,
            wake: Weak::new(),
            browse_task: None,
            outgoing: HashMap::new(),
        }
    }

    async fn command(&mut self, input: Value) -> Value {
        let request_id = input.get("request_id").cloned().unwrap_or(Value::Null);
        let Some(command) = input.get("command").and_then(Value::as_str) else {
            return error_response(request_id, "command must be a string");
        };
        let result = match command {
            "status" => Ok(json!({
                "event": "status",
                "radio_owned": self.lease.is_some(),
                "interface": self.link.as_ref().map(|link| link.interface.clone()),
                "destination": self.destination,
                "receiver_active": self.server_task.as_ref().is_some_and(|task| !task.is_finished()),
                "mdns_registered": self.registration.is_some(),
                "discovering": self.browse_task.is_some(),
                "pending_offers": self.pending.len(),
            })),
            "probe" => self.probe().await,
            "start" => {
                if self.lease.is_some() {
                    Err("KDrop already owns an Owly radio lease".into())
                } else {
                    let requested_name = input
                        .get("display_name")
                        .and_then(Value::as_str)
                        .map(validate_display_name)
                        .transpose();
                    match requested_name {
                        Err(error) => Err(error),
                        Ok(display_name) => {
                            if let Some(display_name) = display_name {
                                self.display_name = display_name;
                            }
                            self.confirmed_radio_impact = input
                                .get("confirm_exclusive")
                                .and_then(Value::as_bool)
                                .unwrap_or(false);
                            let requested = input
                                .get("destination")
                                .and_then(Value::as_str)
                                .map(PathBuf::from);
                            if let Some(path) = requested {
                                if !path.is_absolute() {
                                    Err("destination must be an absolute path".to_string())
                                } else {
                                    self.destination = path;
                                    self.start().await
                                }
                            } else {
                                self.start().await
                            }
                        }
                    }
                }
            }
            "stop" => Ok(match self.stop().await {
                Ok(()) => json!({"event": "stopped", "radio_owned": false}),
                Err(_) => {
                    json!({"event": "session.ended", "code":"release_unconfirmed", "radio_owned": self.lease.is_some()})
                }
            }),
            "discover" => {
                let duration = input
                    .get("duration_seconds")
                    .and_then(Value::as_u64)
                    .unwrap_or(15);
                if duration == 0 || duration > MAX_BROWSE_SECONDS {
                    Err(format!(
                        "duration_seconds must be between 1 and {MAX_BROWSE_SECONDS}"
                    ))
                } else {
                    self.discover(duration).await
                }
            }
            "accept" | "decline" => {
                let Some(id) = input.get("transfer_id").and_then(parse_u64) else {
                    return error_response(request_id, "transfer_id must be an incoming offer ID");
                };
                match self.pending.remove(&id) {
                    Some(request) if command == "accept" => {
                        request.accept();
                        Ok(
                            json!({"event": "transfer.response", "transfer_id": transfer_id_string(id), "accepted": true}),
                        )
                    }
                    Some(request) => {
                        self.incoming_ids.remove(&request.id);
                        request.decline();
                        Ok(
                            json!({"event": "transfer.response", "transfer_id": transfer_id_string(id), "accepted": false}),
                        )
                    }
                    None => Err("incoming offer is no longer pending".to_string()),
                }
            }
            "send" => self.send(&input).await,
            "cancel" => {
                let Some(id) = input.get("transfer_id").and_then(Value::as_str) else {
                    return error_response(request_id, "transfer_id must be a string");
                };
                match self.outgoing.remove(id) {
                    Some(mut outgoing) => {
                        outgoing.snapshot_cancelled.store(true, Ordering::Release);
                        let _ = outgoing.cancel_tx.send(true);
                        if timeout(Duration::from_secs(2), &mut outgoing.task)
                            .await
                            .is_err()
                        {
                            outgoing.task.abort();
                            let _ = timeout(Duration::from_millis(250), outgoing.task).await;
                        }
                        Ok(
                            json!({"event": "transfer.cancelled", "transfer_id": id, "phase": "outgoing"}),
                        )
                    }
                    None => Err("outgoing transfer is not running".to_string()),
                }
            }
            _ => Err(format!("unsupported command: {command}")),
        };
        match result {
            Ok(mut value) => {
                if let Some(object) = value.as_object_mut()
                    && !request_id.is_null()
                {
                    object.insert("request_id".to_string(), request_id);
                }
                value
            }
            Err(message) => {
                let mut value = error_response(request_id, &message);
                value["radio_owned"] = json!(self.lease.is_some());
                value
            }
        }
    }

    async fn start(&mut self) -> Result<Value, String> {
        if self.lease.is_some() {
            return Err("KDrop already owns an Owly radio lease".into());
        }
        if !self.destination.is_absolute() {
            return Err("destination must be an absolute path".into());
        }
        let connection = api::connect(None)
            .await
            .map_err(|e| format!("cannot connect to owlyd on the system bus: {e}"))?;
        let radio = api::radio(&connection)
            .await
            .map_err(|e| format!("cannot create owlyd radio proxy: {e}"))?;
        let report_text = radio
            .probe()
            .await
            .map_err(|e| format!("Owly hardware probe failed before radio startup: {e}"))?;
        let report: Value = serde_json::from_str(&report_text)
            .map_err(|_| "Owly returned invalid JSON from Probe".to_string())?;
        let mode = report
            .get("mode")
            .and_then(Value::as_str)
            .unwrap_or("unknown");
        if mode != "shared" && !self.confirmed_radio_impact {
            return Ok(json!({
                "event": "radio.confirmation_required",
                "mode": mode,
                "message": format!("Owly reports {mode} mode. Confirm that KDrop may take a radio lease and affect Wi-Fi before continuing."),
                "issues": report.get("issues").cloned().unwrap_or(Value::Array(Vec::new())),
                "radio_acquired": false,
            }));
        }
        // Acquire is deliberately explicit: this can take exclusive control of Wi-Fi.
        // Owly refuses a second owner; KDrop never kills or adopts another lease.
        let (lease, link_data) = radio
            .acquire(0)
            .await
            .map_err(|e| format!("Owly did not grant a radio lease: {e}"))?;
        // Keep every fallible setup step after acquire in this result. Any
        // failure reaches one cleanup path that releases only this lease.
        let service_id = mdns::service_id(Uuid::new_v4().as_bytes()[..6].try_into().unwrap());
        let setup = async {
            let link = LinkInfo::from_dict(&link_data)
                .ok_or_else(|| "Owly returned an invalid leased link".to_string())?;
            let ip: Ipv6Addr = link
                .address
                .parse()
                .map_err(|_| "Owly returned an invalid link-local IPv6 address".to_string())?;
            if !ip.is_unicast_link_local() || link.index == 0 {
                return Err("Owly did not return a scoped link-local interface".to_string());
            }
            let addr = SocketAddrV6::new(ip, RECEIVER_PORT, 0, link.index);
            let identity_dir = data_directory()?.join("identity");
            ensure_private_directory(&identity_dir).map_err(|e| {
                format!("cannot prepare the private AirDrop identity directory: {e}")
            })?;
            let identity = Identity::load_or_generate(&identity_dir)
                .map_err(|e| format!("cannot load AirDrop identity: {e}"))?;
            let mut config = owly_airdrop::proto::receiver::Config::new(self.display_name.clone());
            config.limits.max_upload_body = MAX_COMPRESSED_UPLOAD_BYTES;
            config.limits.extract.max_entries = MAX_ARCHIVE_ENTRIES;
            config.limits.extract.max_total = MAX_UNCOMPRESSED_UPLOAD_BYTES;
            let mut options = ReceiverOptions::new(config, self.destination.clone());
            options.max_connections = MAX_RECEIVER_CONNECTIONS;
            let (receiver, receiver_events) = Receiver::bind(addr, &identity, options)
                .await
                .map_err(|e| format!("cannot bind AirDrop receiver on the Owly link: {e}"))?;
            // As in owly receive, run the bound listener before advertising it.
            let server = tokio::spawn(receiver.run());
            let burst = link.announce.map(|announcement| Burst {
                count: announcement.count,
                interval: announcement.interval,
                pause: announcement.pause,
            });
            let mdns = Mdns::new(link.index).with_burst(burst);
            let service = Service {
                instance: service_id.clone(),
                host: format!("kdrop-{service_id}"),
                port: RECEIVER_PORT,
                addr: ip,
                flags: RECEIVER_FLAGS,
            };
            let registration = mdns
                .register(service)
                .await
                .map_err(|error| format!("cannot announce KDrop over mDNS: {error}"))?;
            Ok((link, server, receiver_events, registration))
        }
        .await;
        let (link, server_task, mut receiver_events, registration) = match setup {
            Ok(value) => value,
            Err(setup_error) => match radio.release(lease).await {
                Ok(()) => return Err(setup_error),
                Err(release_error) => {
                    // Keep the exact lease handle so `stop` can retry release.
                    // Dropping these only when the helper exits is the final
                    // Owly owner disconnect fallback, not our first cleanup.
                    self.radio = Some(radio);
                    self._connection = Some(connection);
                    self.lease = Some(lease);
                    return Err(format!(
                        "{setup_error}; additionally failed to release the acquired Owly lease: {release_error}; KDrop retained the lease so Stop can retry"
                    ));
                }
            },
        };
        let event_tx = self.event_tx.clone();
        self.receiver_generation = self.receiver_generation.wrapping_add(1);
        let receiver_generation = self.receiver_generation;
        let events_task = tokio::spawn(async move {
            while let Some(event) = receiver_events.recv().await {
                if event_tx
                    .send(Event::Receiver {
                        generation: receiver_generation,
                        event: Box::new(event),
                    })
                    .is_err()
                {
                    break;
                }
            }
            let _ = event_tx.send(Event::SessionEnded {
                generation: receiver_generation,
                reason: "receiver_ended",
            });
        });
        let tx = self.event_tx.clone();
        let lease_proxy = radio.clone();
        let server = server_task.abort_handle();
        self.monitor_task = Some(tokio::spawn(async move {
            let mut consecutive_errors = 0;
            loop {
                tokio::time::sleep(Duration::from_secs(2)).await;
                let reason = if server.is_finished() {
                    "receiver_ended"
                } else {
                    match timeout(Duration::from_secs(4), lease_proxy.lease()).await {
                        Ok(Ok(actual)) if actual == lease => {
                            consecutive_errors = 0;
                            continue;
                        }
                        Ok(Ok(_)) => "lease_ended",
                        _ => {
                            consecutive_errors += 1;
                            if consecutive_errors < 3 {
                                continue;
                            }
                            "daemon_unreachable"
                        }
                    }
                };
                let _ = tx.send(Event::SessionEnded {
                    generation: receiver_generation,
                    reason,
                });
                return;
            }
        }));
        self.service_id = service_id;
        self.radio = Some(radio);
        self._connection = Some(connection);
        self.lease = Some(lease);
        self.link = Some(link.clone());
        self.registration = Some(registration);
        self.receiver_events_task = Some(events_task);
        self.server_task = Some(server_task);
        Ok(json!({
            "event": "radio.started",
            "radio_owned": true,
            "interface": link.interface,
            "mode": mode,
            "issues": report.get("issues").cloned().unwrap_or(Value::Array(Vec::new())),
            "receiver_active": true,
            "mdns_registered": true,
            "burst_count": link.announce.map(|a| a.count),
            "destination": self.destination,
            "display_name": self.display_name,
            "receive_progress": false,
        }))
    }

    async fn probe(&self) -> Result<Value, String> {
        let connection = api::connect(None)
            .await
            .map_err(|e| format!("cannot connect to owlyd on the system bus: {e}"))?;
        let radio = api::radio(&connection)
            .await
            .map_err(|e| format!("cannot create owlyd radio proxy: {e}"))?;
        let report = radio
            .probe()
            .await
            .map_err(|e| format!("Owly hardware probe failed: {e}"))?;
        let value: Value = serde_json::from_str(&report)
            .map_err(|_| "Owly returned invalid JSON from Probe".to_string())?;
        Ok(json!({"event": "radio.diagnostics", "report": value}))
    }

    async fn stop(&mut self) -> Result<(), String> {
        self.stop_discovery().await;
        self.receiver_generation = self.receiver_generation.wrapping_add(1);
        if let Some(task) = self.monitor_task.take() {
            task.abort();
        }
        self.registration.take(); // Dropping the registration sends a DNS-SD goodbye.
        let mut cancelled_incoming = HashSet::new();
        for (transfer_id, request) in self.pending.drain() {
            self.incoming_ids.remove(&request.id);
            request.decline();
            cancelled_incoming.insert(transfer_id);
            let _ = self.event_tx.send(Event::Json(json!({
                "event": "transfer.cancelled",
                "transfer_id": transfer_id_string(transfer_id),
                "phase": "incoming",
            })));
        }
        for (_, transfer_id) in self.incoming_ids.drain() {
            if cancelled_incoming.insert(transfer_id) {
                let _ = self.event_tx.send(Event::Json(json!({
                    "event": "transfer.cancelled",
                    "transfer_id": transfer_id_string(transfer_id),
                    "phase": "incoming",
                })));
            }
        }
        if let Some(task) = self.receiver_events_task.take() {
            task.abort(); // Closes Owly's event receiver; its accept loop then exits.
        }
        if let Some(mut task) = self.server_task.take()
            && timeout(Duration::from_secs(2), &mut task).await.is_err()
        {
            task.abort();
        }
        self.peers.clear();
        self.peer_generations.clear();
        for (transfer_id, mut outgoing) in self.outgoing.drain() {
            outgoing.snapshot_cancelled.store(true, Ordering::Release);
            let _ = outgoing.cancel_tx.send(true);
            if timeout(Duration::from_millis(500), &mut outgoing.task)
                .await
                .is_err()
            {
                outgoing.task.abort();
                let _ = timeout(Duration::from_millis(200), outgoing.task).await;
            }
            let _ = self.event_tx.send(Event::Json(json!({"event": "transfer.cancelled", "transfer_id": transfer_id, "phase": "outgoing"})));
        }
        let Some(lease) = self.lease else {
            self.radio = None;
            self._connection = None;
            self.link = None;
            return Ok(());
        };
        let result = if let Some(radio) = self.radio.as_ref() {
            match radio.release(lease).await {
                Ok(()) => Ok(()),
                // Owly's StaleLease response guarantees that this caller no
                // longer owns the named lease. Forget our obsolete local ID;
                // a retry can then acquire a fresh lease. Never call Release
                // for a lease ID obtained from another process.
                Err(error) if is_stale_lease_error(&error) => Ok(()),
                Err(error) => Err(format!("failed to release KDrop's Owly lease: {error}")),
            }
        } else {
            Err("KDrop lost its radio proxy before releasing its lease".to_string())
        };
        if result.is_ok() {
            self.lease = None;
            self.radio = None;
            self._connection = None;
            self.link = None;
        }
        result
    }

    async fn discover(&mut self, seconds: u64) -> Result<Value, String> {
        if self.lease.is_none() {
            return Err("start KDrop first to acquire an Owly radio lease".into());
        }
        let link = self.link.as_ref().ok_or("leased link is unavailable")?;
        let radio = self.radio.clone().ok_or("leased radio is unavailable")?;
        let index = link.index;
        let local = link.address.parse().map_err(|_| "invalid leased address")?;
        let sender = Sender::new(owly_airdrop::proto::sender::Config::new(
            self.display_name.clone(),
            self.service_id.clone(),
        ))
        .map_err(|_| "could not prepare AirDrop discovery")?;
        self.stop_discovery().await;
        let generation = self.browse_generation;
        let tx = self.event_tx.clone();
        let scan = discovery::Scan {
            index,
            local,
            generation,
            tx: tx.clone(),
            sender: sender.into(),
        };
        let wake = self.wake_guard().await;
        let ble_active = wake.is_some();
        self.browse_task = Some(tokio::spawn(async move {
            let _wake = wake;
            let _ = timeout(Duration::from_secs(seconds), async {
                tokio::join!(scan.mdns(), scan.peers(radio));
            })
            .await;
            let _ = tx.send(Event::DiscoveryFinished { generation });
        }));
        Ok(
            json!({"event": "discovery.started", "duration_seconds": seconds, "ble_active": ble_active}),
        )
    }

    async fn wake_guard(&mut self) -> Option<Arc<wake::WakeRegistration>> {
        if let Some(existing) = self.wake.upgrade() {
            return Some(existing);
        }
        let guard = Arc::new(
            timeout(Duration::from_secs(2), wake::register())
                .await
                .ok()?
                .ok()?,
        );
        self.wake = Arc::downgrade(&guard);
        Some(guard)
    }

    async fn send(&mut self, input: &Value) -> Result<Value, String> {
        if self.lease.is_none() {
            return Err("start KDrop first to acquire an Owly radio lease".into());
        }
        let peer_id = input
            .get("peer_id")
            .and_then(Value::as_str)
            .ok_or("peer_id must identify a discovered AirDrop receiver")?;
        let peer = self
            .peers
            .get(peer_id)
            .ok_or("the selected receiver is no longer available")?
            .clone();
        let file_selection = input
            .get("files")
            .cloned()
            .ok_or("files must be an array of absolute paths")?;
        if !file_selection
            .as_array()
            .is_some_and(|files| !files.is_empty())
        {
            return Err("select at least one file".into());
        }
        let transfer_id = Uuid::new_v4().to_string();
        let receiver_addr = peer.address;
        let wake = self.wake_guard().await;
        let sender_name = self.display_name.clone();
        let sender_id = self.service_id.clone();
        let (progress_tx, mut progress_rx) = mpsc::unbounded_channel();
        let event_tx = self.event_tx.clone();
        let transfer_id_for_task = transfer_id.clone();
        let snapshot_cancelled = Arc::new(AtomicBool::new(false));
        let cancellation_for_task = Arc::clone(&snapshot_cancelled);
        let (cancel_tx, mut cancel_rx) = watch::channel(false);
        let task = tokio::spawn(async move {
            let _wake = wake;
            let _ = event_tx.send(Event::SenderStage {
                transfer_id: transfer_id_for_task.clone(),
                stage: "preparing_snapshots",
            });
            let mut snapshot_job = tokio::task::spawn_blocking(move || {
                stage_selected_files_with_cancel(Some(&file_selection), &cancellation_for_task)
            });
            let selected_files = tokio::select! {
                res = &mut snapshot_job => res
                    .map_err(|_| "file snapshot worker failed".to_string())
                    .and_then(|result| result),
                _ = cancel_rx.wait_for(|cancelled| *cancelled) => {
                    return;
                }
            };
            let _selected_files = match selected_files {
                Ok(selected_files) => selected_files,
                Err(reason) => {
                    let _ = event_tx.send(Event::SenderDone {
                        transfer_id: transfer_id_for_task,
                        result: Err(reason),
                    });
                    return;
                }
            };
            // Owly's public sender API takes paths and opens them later in a
            // blocking worker. Retain the private snapshot until transfer
            // completion so later path or source-file changes cannot redirect
            // the payload.
            let config = owly_airdrop::proto::sender::Config::new(sender_name, sender_id);
            let result = match Sender::new(config) {
                Ok(sender) => {
                    if _wake.is_some() {
                        let _ = event_tx.send(Event::SenderStage {
                            transfer_id: transfer_id_for_task.clone(),
                            stage: "waking_recipient",
                        });
                    }
                    let _ = event_tx.send(Event::SenderStage {
                        transfer_id: transfer_id_for_task.clone(),
                        stage: "reconfirming_receiver",
                    });
                    let reconfirm = discovery::reconfirm(&sender, receiver_addr, &peer.name);
                    tokio::pin!(reconfirm);
                    let reconfirmed = tokio::select! {
                        res = &mut reconfirm => res,
                        _ = cancel_rx.wait_for(|cancelled| *cancelled) => {
                            return;
                        }
                    };
                    if let Err(error) = reconfirmed {
                        let _ = event_tx.send(Event::SenderDone {
                            transfer_id: transfer_id_for_task.clone(),
                            result: Err(error.to_string()),
                        });
                        return;
                    }
                    let _ = event_tx.send(Event::SenderStage {
                        transfer_id: transfer_id_for_task.clone(),
                        stage: "waiting_for_approval",
                    });
                    let payload = Payload::Files(_selected_files.paths.clone());
                    let send = sender.send(receiver_addr, &payload, peer.flags, Some(progress_tx));
                    tokio::pin!(send);
                    loop {
                        tokio::select! {
                            result = &mut send => {
                                let result = result.map_err(|error| error.to_string());
                                let _ = event_tx.send(Event::SenderDone { transfer_id: transfer_id_for_task.clone(), result });
                                return;
                            }
                            _ = cancel_rx.wait_for(|cancelled| *cancelled) => {
                                return;
                            }
                            event = progress_rx.recv() => if let Some(event) = event {
                                let _ = event_tx.send(Event::SenderProgress { transfer_id: transfer_id_for_task.clone(), event });
                            }
                        }
                    }
                }
                Err(error) => Err(error.to_string()),
            };
            let _ = event_tx.send(Event::SenderDone {
                transfer_id: transfer_id_for_task,
                result,
            });
        });
        self.outgoing.insert(
            transfer_id.clone(),
            OutgoingTask {
                task,
                snapshot_cancelled,
                cancel_tx,
            },
        );
        Ok(
            json!({"event": "transfer.started", "transfer_id": transfer_id, "peer_id": peer_id, "progress_unit": "compressed_archive_bytes", "cancellation_supported": true}),
        )
    }

    async fn stop_discovery(&mut self) {
        self.browse_generation = self.browse_generation.wrapping_add(1);
        if let Some(task) = self.browse_task.take() {
            task.abort(); // Dropping browse withdraws the query socket.
            let _ = timeout(Duration::from_millis(200), task).await;
        }
    }

    fn handle_background_event(&mut self, event: Event) -> Option<Value> {
        match event {
            Event::Json(value) => Some(value),
            Event::Scan { generation, .. } | Event::DiscoveryFinished { generation }
                if generation != self.browse_generation =>
            {
                None
            }
            Event::Scan {
                update: discovery::Update::Listed(mut peer),
                ..
            } => {
                let key = match self.peers.iter().find(|(_, p)| p.address == peer.address) {
                    Some((key, prior)) => {
                        // An actual TXT record takes precedence over assumed Apple flags.
                        if prior.mdns && !peer.mdns {
                            peer.flags = prior.flags;
                        }
                        peer.mdns |= prior.mdns;
                        peer.awdl |= prior.awdl;
                        key.clone()
                    }
                    None if self.peers.len() < 128 => Uuid::new_v4().to_string(),
                    None => return None,
                };
                let message = json!({"event":"device.found", "peer_id":key, "name":peer.name,
                    "capabilities":{"airdrop":true, "supports_dvzip":peer.flags & SUPPORTS_DVZIP != 0}});
                self.peer_generations
                    .insert(key.clone(), self.browse_generation);
                self.peers.insert(key, peer);
                Some(message)
            }
            Event::Scan {
                update: discovery::Update::Lost { addr, mdns },
                ..
            } => {
                let (id, peer) = self.peers.iter_mut().find(|(_, p)| p.address == addr)?;
                if mdns {
                    peer.mdns = false;
                } else {
                    peer.awdl = false;
                }
                if peer.mdns || peer.awdl {
                    // When the TXT-bearing mDNS route disappears, AWDL's
                    // address list cannot prove the receiver feature flags.
                    // Reset the sender hint to Owly's documented unknown (0)
                    // and refresh the UI capability rather than retaining a
                    // stale DVZip/gzip decision.
                    if mdns {
                        peer.flags = 0;
                        return Some(json!({"event":"device.found", "peer_id":id,
                            "name":peer.name,
                            "capabilities":{"airdrop":true, "supports_dvzip":false}}));
                    }
                    return None;
                }
                let id = id.clone();
                self.peers.remove(&id);
                self.peer_generations.remove(&id);
                Some(json!({"event":"device.lost","peer_id":id}))
            }
            Event::Scan { update, .. } => {
                Some(json!({"event":"discovery.warning", "code":match update {
                    discovery::Update::MdnsUnavailable => "mdns_unavailable",
                    _ => "peers_unavailable",
                }}))
            }
            Event::DiscoveryFinished { .. } => {
                self.browse_task.take();
                let current_generation = self.browse_generation;
                let stale_ids: Vec<String> = self
                    .peers
                    .keys()
                    .filter(|id| {
                        self.peer_generations.get(*id).copied() != Some(current_generation)
                    })
                    .cloned()
                    .collect();
                for id in stale_ids {
                    self.peers.remove(&id);
                    self.peer_generations.remove(&id);
                    let _ = self
                        .event_tx
                        .send(Event::Json(json!({"event": "device.lost", "peer_id": id})));
                }
                Some(json!({"event":"discovery.finished","receivers":self.peers.len()}))
            }
            Event::SessionEnded { .. } => None, // handled asynchronously in the event loop
            Event::Receiver { generation, .. } if generation != self.receiver_generation => None,
            Event::Receiver { event, .. } => self.handle_receiver_event(*event),
            Event::SenderStage { transfer_id, stage } => {
                if !self.outgoing.contains_key(&transfer_id) {
                    return None;
                }
                Some(json!({"event": "transfer.stage", "transfer_id": transfer_id, "stage": stage}))
            }
            Event::SenderProgress { transfer_id, event } => match event {
                _ if !self.outgoing.contains_key(&transfer_id) => None,
                SendEvent::Accepted => {
                    Some(json!({"event": "transfer.accepted", "transfer_id": transfer_id}))
                }
                SendEvent::Progress(progress) => Some(json!({
                    "event": "transfer.progress",
                    "transfer_id": transfer_id,
                    "sent": progress.sent,
                    "total": progress.total,
                    "unit": "compressed_archive_bytes",
                })),
            },
            Event::SenderDone {
                transfer_id,
                result,
            } => {
                if self.outgoing.remove(&transfer_id).is_none() {
                    return None;
                }
                match result {
                    Ok(owly_airdrop::proto::sender::Outcome::Delivered) => {
                        Some(json!({"event": "transfer.completed", "transfer_id": transfer_id}))
                    }
                    Ok(owly_airdrop::proto::sender::Outcome::Declined) => Some(
                        json!({"event": "transfer.declined_or_timed_out", "transfer_id": transfer_id}),
                    ),
                    Ok(owly_airdrop::proto::sender::Outcome::Failed(reason)) => Some(
                        json!({"event": "transfer.failed", "transfer_id": transfer_id, "reason": reason}),
                    ),
                    Err(reason) => Some(
                        json!({"event": "transfer.failed", "transfer_id": transfer_id, "reason": reason}),
                    ),
                }
            }
        }
    }

    fn handle_receiver_event(&mut self, event: ReceiverEvent) -> Option<Value> {
        match event {
            ReceiverEvent::Discovered { peer: _, request } => Some(json!({
                "event": "sender.discovered",
                "name": request.sender_computer_name,
                "model": request.sender_model_name,
            })),
            ReceiverEvent::Request(request) => {
                let upstream_id = request.id;
                if self.incoming_ids.contains_key(&upstream_id) {
                    request.decline();
                    return None;
                }
                let Some(id) = self.next_transfer_id.checked_add(1) else {
                    request.decline();
                    return Some(json!({
                        "event": "backend.error",
                        "message": "KDrop exhausted incoming transfer identifiers; restart the helper.",
                    }));
                };
                if self.pending.contains_key(&id)
                    || self.incoming_ids.values().any(|value| *value == id)
                {
                    request.decline();
                    return Some(json!({
                        "event": "backend.error",
                        "message": "KDrop detected an incoming transfer identifier collision.",
                    }));
                }
                self.next_transfer_id = id;
                let (files, urls) = describe_offer(&request.ask.offer);
                let sender_name = request.ask.sender_computer_name.clone();
                let sender_model = request.ask.sender_model_name.clone();
                self.pending.insert(id, request);
                self.incoming_ids.insert(upstream_id, id);
                Some(json!({
                    "event": "transfer.incoming",
                    "transfer_id": transfer_id_string(id),
                    "sender": {
                        "name": sender_name,
                        "model": sender_model,
                    },
                    "files": files,
                    "urls": urls,
                    "authorization_timeout_seconds": 15,
                    "acceptance_required": true,
                }))
            }
            ReceiverEvent::Withdrawn { id } => {
                let Some(public_id) = self.incoming_ids.remove(&id) else {
                    return None;
                };
                if let Some(request) = self.pending.remove(&public_id) {
                    request.decline();
                }
                Some(
                    json!({"event": "transfer.withdrawn", "transfer_id": transfer_id_string(public_id)}),
                )
            }
            ReceiverEvent::Urls { id, urls } => {
                let public_id = self.incoming_ids.remove(&id)?;
                Some(
                    json!({"event": "transfer.completed", "transfer_id": transfer_id_string(public_id), "urls": urls, "files": [], "automatically_opened": false}),
                )
            }
            ReceiverEvent::Received { id, paths } => {
                let public_id = self.incoming_ids.remove(&id)?;
                Some(json!({
                    "event": "transfer.completed",
                    "transfer_id": transfer_id_string(public_id),
                    "files": paths.iter().map(|path| path.to_string_lossy().to_string()).collect::<Vec<_>>(),
                    "progress_available": false,
                }))
            }
            ReceiverEvent::Failed { id, reason } => {
                let public_id = self.incoming_ids.remove(&id)?;
                Some(
                    json!({"event": "transfer.failed", "transfer_id": transfer_id_string(public_id), "reason": reason}),
                )
            }
        }
    }
}

#[tokio::main]
async fn main() {
    #[allow(deprecated)]
    let _ = rustls::crypto::ring::default_provider().install_default();
    let (event_tx, mut event_rx) = mpsc::unbounded_channel();
    let mut app = App::new(event_tx);
    let stdin = tokio::io::stdin();
    let mut lines = BufReader::new(stdin).lines();
    let mut stdout = tokio::io::stdout();
    let ready = json!({
        "event": "backend.ready",
        "protocol_version": IPC_PROTOCOL_VERSION,
        "backend_version": env!("CARGO_PKG_VERSION"),
        "owly_version": OWLY_API_VERSION,
        "radio_owned": false,
    });
    if write_json_line(&mut stdout, &ready).await.is_err() {
        return;
    }
    loop {
        tokio::select! {
            line = lines.next_line() => match line {
                Ok(Some(line)) => {
                    if line.len() > MAX_COMMAND_BYTES {
                        if write_json_line(&mut stdout, &error_response(Value::Null, "command exceeds the 1 MiB input limit")).await.is_err() { break; }
                        continue;
                    }
                    let input: Value = match parse_input_line(&line) {
                        Ok(value) => value,
                        Err(message) => {
                            if write_json_line(&mut stdout, &error_response(Value::Null, message)).await.is_err() { break; }
                            continue;
                        }
                    };
                    let response = app.command(input).await;
                    if write_json_line(&mut stdout, &response).await.is_err() { break; }
                }
                Ok(None) | Err(_) => break,
            },
            event = event_rx.recv() => match event {
                Some(event) => {
                    let message = match event {
                        Event::SessionEnded { generation, reason } if generation == app.receiver_generation => {
                            // Only our exact lease ID may be released, even if owlyd reassigned the radio.
                            let release_confirmed = app.stop().await.is_ok();
                            Some(json!({"event":"session.ended", "code": reason, "release_confirmed": release_confirmed, "radio_owned": app.lease.is_some()}))
                        }
                        event => app.handle_background_event(event),
                    };
                    if let Some(value) = message
                        && write_json_line(&mut stdout, &value).await.is_err() { break; }
                }
                None => break,
            },
        }
    }
    let _ = app.stop().await;
}

fn parse_u64(value: &Value) -> Option<u64> {
    value.as_u64().or_else(|| value.as_str()?.parse().ok())
}

fn error_response(request_id: Value, message: &str) -> Value {
    json!({"event": "error", "request_id": request_id, "message": message})
}

fn parse_input_line(line: &str) -> Result<Value, &'static str> {
    let value: Value = serde_json::from_str(line).map_err(|_| "input must be valid JSON")?;
    if !value.is_object() {
        return Err("each input line must be a JSON object");
    }
    Ok(value)
}

#[derive(Debug)]
struct StagedFiles {
    _directory: tempfile::TempDir,
    paths: Vec<PathBuf>,
}

#[cfg(test)]
fn stage_selected_files(value: Option<&Value>) -> Result<StagedFiles, String> {
    stage_selected_files_with_cancel(value, &AtomicBool::new(false))
}

fn stage_selected_files_with_cancel(
    value: Option<&Value>,
    cancelled: &AtomicBool,
) -> Result<StagedFiles, String> {
    stage_selected_files_with_limits(
        value,
        MAX_OUTGOING_FILE_BYTES,
        MAX_OUTGOING_TOTAL_BYTES,
        cancelled,
    )
}

fn stage_selected_files_with_limits(
    value: Option<&Value>,
    max_file_bytes: u64,
    max_total_bytes: u64,
    cancelled: &AtomicBool,
) -> Result<StagedFiles, String> {
    let files = value
        .and_then(Value::as_array)
        .ok_or("files must be an array of absolute paths")?;
    if files.is_empty() {
        return Err("select at least one file".into());
    }
    let directory = tempfile::Builder::new()
        .prefix("kdrop-send-")
        .tempdir()
        .map_err(|error| format!("cannot create private send staging directory: {error}"))?;
    ensure_private_directory(directory.path())
        .map_err(|error| format!("cannot secure private send staging directory: {error}"))?;
    let mut paths = Vec::with_capacity(files.len());
    let mut names = HashSet::with_capacity(files.len());
    let mut total_bytes = 0_u64;
    for value in files {
        let raw = value.as_str().ok_or("each file path must be a string")?;
        let path = PathBuf::from(raw);
        if !path.is_absolute() {
            return Err("file paths must be absolute".into());
        }
        let name = path
            .file_name()
            .and_then(|part| part.to_str())
            .ok_or("selected file names must be valid Unicode")?;
        if !names.insert(name.to_string()) {
            return Err("selected files must have unique file names".into());
        }
        #[cfg(unix)]
        let mut source = {
            use nix::fcntl::{OFlag, open};
            use nix::sys::stat::Mode;
            use std::os::fd::OwnedFd;

            let descriptor: OwnedFd = open(
                &path,
                OFlag::O_RDONLY | OFlag::O_CLOEXEC | OFlag::O_NOFOLLOW | OFlag::O_NONBLOCK,
                Mode::empty(),
            )
            .map_err(|error| format!("cannot securely open selected file: {error}"))?;
            File::from(descriptor)
        };
        #[cfg(not(unix))]
        let mut source =
            return Err("secure outgoing file snapshots are available on Unix systems".into());
        let before = source
            .metadata()
            .map_err(|error| format!("cannot inspect selected file: {error}"))?;
        if !before.is_file() {
            return Err(
                "selected paths must be regular files; directories and special files are not supported"
                    .into(),
            );
        }
        let alias = directory.path().join(name);
        let mut destination_options = OpenOptions::new();
        destination_options.write(true).create_new(true);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            destination_options.mode(0o600);
        }
        let mut destination = destination_options
            .open(&alias)
            .map_err(|error| format!("cannot create private outgoing file snapshot: {error}"))?;
        if before.len() > max_file_bytes {
            return Err(format!(
                "selected file exceeds the {max_file_bytes} byte archive limit"
            ));
        }
        let mut copied = 0_u64;
        let mut buffer = [0_u8; 64 * 1024];
        loop {
            if cancelled.load(Ordering::Acquire) {
                return Err("outgoing file snapshot was cancelled".into());
            }
            let count = source
                .read(&mut buffer)
                .map_err(|error| format!("cannot read selected file for snapshot: {error}"))?;
            if count == 0 {
                break;
            }
            copied = copied
                .checked_add(count as u64)
                .ok_or("selected files exceed the outgoing transfer size limit")?;
            total_bytes = total_bytes
                .checked_add(count as u64)
                .ok_or("selected files exceed the outgoing transfer size limit")?;
            if copied > max_file_bytes || total_bytes > max_total_bytes {
                return Err(format!(
                    "selected files exceed the {max_total_bytes} byte outgoing transfer limit"
                ));
            }
            destination
                .write_all(&buffer[..count])
                .map_err(|error| format!("cannot write outgoing file snapshot: {error}"))?;
        }
        destination
            .flush()
            .map_err(|error| format!("cannot finish outgoing file snapshot: {error}"))?;
        let after = source
            .metadata()
            .map_err(|error| format!("cannot recheck selected file: {error}"))?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::MetadataExt;
            if before.dev() != after.dev()
                || before.ino() != after.ino()
                || before.len() != after.len()
                || before.mtime() != after.mtime()
                || before.mtime_nsec() != after.mtime_nsec()
                || before.ctime() != after.ctime()
                || before.ctime_nsec() != after.ctime_nsec()
                || copied != before.len()
            {
                return Err("selected file changed while KDrop was preparing its snapshot".into());
            }
        }
        paths.push(alias);
    }
    Ok(StagedFiles {
        _directory: directory,
        paths,
    })
}

async fn write_json_line<W: AsyncWriteExt + Unpin>(
    writer: &mut W,
    value: &Value,
) -> std::io::Result<()> {
    let mut bytes = serde_json::to_vec(value).map_err(std::io::Error::other)?;
    bytes.push(b'\n');
    writer.write_all(&bytes).await?;
    writer.flush().await
}

fn describe_offer(offer: &Offer) -> (Vec<Value>, Vec<String>) {
    match offer {
        Offer::Files(files) => (
            files
                .iter()
                .map(|file| {
                    json!({
                        "name": file.name,
                        "size": file.size,
                        "directory": file.is_directory,
                        "type": file.file_type,
                    })
                })
                .collect(),
            Vec::new(),
        ),
        Offer::Urls(urls) => (Vec::new(), urls.clone()),
    }
}

fn default_destination() -> PathBuf {
    std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_default()
        .join("Downloads")
        .join("AirDrop")
}

fn data_directory() -> Result<PathBuf, String> {
    let path = match std::env::var_os("XDG_DATA_HOME").map(PathBuf::from) {
        Some(path) if path.is_absolute() => path,
        _ => std::env::var_os("HOME")
            .map(PathBuf::from)
            .filter(|path| path.is_absolute())
            .ok_or_else(|| "HOME or absolute XDG_DATA_HOME is required".to_string())?
            .join(".local/share"),
    };
    Ok(path.join("kdrop"))
}

fn ensure_private_directory(path: &std::path::Path) -> std::io::Result<()> {
    #[cfg(unix)]
    {
        use nix::fcntl::{OFlag, open};
        use nix::sys::stat::{Mode, fchmod};
        use nix::unistd::Uid;
        use std::fs::File;
        use std::os::unix::fs::MetadataExt;

        match std::fs::symlink_metadata(path) {
            Ok(metadata) if metadata.file_type().is_symlink() || !metadata.is_dir() => {
                return Err(std::io::Error::new(
                    std::io::ErrorKind::InvalidInput,
                    "identity location must be a real directory, not a symlink",
                ));
            }
            Ok(_) => {}
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => {
                use std::os::unix::fs::DirBuilderExt;
                let mut builder = std::fs::DirBuilder::new();
                builder.recursive(true).mode(0o700).create(path)?;
            }
            Err(error) => return Err(error),
        }

        // Open the directory without following a symlink, then inspect and
        // tighten permissions through that handle to avoid a path swap race.
        let directory = open(
            path,
            OFlag::O_RDONLY | OFlag::O_DIRECTORY | OFlag::O_NOFOLLOW | OFlag::O_CLOEXEC,
            Mode::empty(),
        )
        .map(File::from)
        .map_err(std::io::Error::from)?;
        let metadata = directory.metadata()?;
        if !metadata.is_dir() {
            return Err(std::io::Error::new(
                std::io::ErrorKind::InvalidInput,
                "identity location must be a directory",
            ));
        }
        if metadata.uid() != Uid::effective().as_raw() {
            return Err(std::io::Error::new(
                std::io::ErrorKind::PermissionDenied,
                "identity directory must be owned by the current user",
            ));
        }
        if metadata.mode() & 0o7777 != 0o700 {
            fchmod(&directory, Mode::from_bits_truncate(0o700)).map_err(std::io::Error::from)?;
        }
        return Ok(());
    }
    #[cfg(not(unix))]
    {
        match std::fs::symlink_metadata(path) {
            Ok(metadata) if metadata.file_type().is_symlink() || !metadata.is_dir() => {
                return Err(std::io::Error::new(
                    std::io::ErrorKind::InvalidInput,
                    "identity location must be a real directory, not a symlink",
                ));
            }
            Ok(_) => return Ok(()),
            Err(error) if error.kind() == std::io::ErrorKind::NotFound => {}
            Err(error) => return Err(error),
        }
        std::fs::create_dir_all(path)
    }
}

fn transfer_id_string(id: u64) -> String {
    id.to_string()
}

fn initial_transfer_id() -> u64 {
    let bytes = Uuid::new_v4();
    let random = u64::from_be_bytes(bytes.as_bytes()[..8].try_into().expect("UUID has 16 bytes"));
    // Keep room for a long sequence while making a restarted helper's IDs
    // overwhelmingly unlikely to overlap the previous process's IDs.
    (random & ((1_u64 << 53) - 1)) | (1_u64 << 53)
}

fn validate_display_name(value: &str) -> Result<String, String> {
    let value = value.trim();
    if value.is_empty() || value.chars().count() > 128 || value.chars().any(char::is_control) {
        return Err("display_name must be 1 to 128 characters without control characters".into());
    }
    Ok(value.to_string())
}

fn computer_name() -> String {
    std::env::var("KDROP_DEVICE_NAME")
        .ok()
        .and_then(|value| validate_display_name(&value).ok())
        .unwrap_or_else(|| "KDrop Linux".to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_owly_stale_lease_means_local_lease_is_already_gone() {
        assert!(is_stale_lease_name(Some("StaleLease")));
        assert!(!is_stale_lease_name(Some("Busy")));
        assert!(!is_stale_lease_name(Some("NotAuthorized")));
        assert!(!is_stale_lease_name(None));
    }

    #[tokio::test]
    async fn confirmed_routes_share_an_opaque_key_and_expire_independently() {
        use discovery::{Peer, Update};
        let (tx, _) = mpsc::unbounded_channel();
        let mut app = App::new(tx);
        let addr = SocketAddrV6::new("fe80::2".parse().unwrap(), 8770, 0, 3);
        let found = |generation, mdns| Event::Scan {
            generation,
            update: Update::Listed(Peer {
                address: addr,
                name: "Example".into(),
                flags: RECEIVER_FLAGS | SUPPORTS_DVZIP,
                mdns,
                awdl: !mdns,
            }),
        };
        let lost = |mdns| Event::Scan {
            generation: 0,
            update: Update::Lost { addr, mdns },
        };
        let first = app.handle_background_event(found(0, true)).unwrap();
        let second = app.handle_background_event(found(0, false)).unwrap();
        assert_eq!(first["peer_id"], second["peer_id"]);
        assert!(Uuid::parse_str(first["peer_id"].as_str().unwrap()).is_ok());
        assert_eq!(first["capabilities"]["supports_dvzip"], true);
        assert_eq!(second["capabilities"]["supports_dvzip"], true);
        assert!(app.handle_background_event(lost(false)).is_none());
        assert_eq!(app.peers.len(), 1);
        app.handle_background_event(found(0, false)).unwrap();
        assert_eq!(
            app.handle_background_event(lost(true)).unwrap()["capabilities"]["supports_dvzip"],
            false
        );
        assert_eq!(app.peers.len(), 1);
        assert_eq!(app.peers.values().next().unwrap().flags, 0);
        assert_eq!(
            app.handle_background_event(lost(false)).unwrap()["event"],
            "device.lost"
        );
        assert!(app.peers.is_empty());
        app.stop_discovery().await;
        assert!(app.handle_background_event(found(0, true)).is_none());
        assert!(app.peers.is_empty());
    }

    #[tokio::test]
    async fn cancel_awaits_task_cleanup_and_ignores_stale_events() {
        let (tx, _rx) = mpsc::unbounded_channel();
        let mut app = App::new(tx);
        let cleaned = Arc::new(AtomicBool::new(false));
        let cleaned_for_task = Arc::clone(&cleaned);
        let (cancel_tx, mut cancel_rx) = watch::channel(false);
        let snapshot_cancelled = Arc::new(AtomicBool::new(false));
        let task = tokio::spawn(async move {
            let _ = cancel_rx.wait_for(|cancelled| *cancelled).await;
            tokio::time::sleep(Duration::from_millis(20)).await;
            cleaned_for_task.store(true, Ordering::Release);
        });
        app.outgoing.insert(
            "t-cancel".to_string(),
            OutgoingTask {
                task,
                snapshot_cancelled: Arc::clone(&snapshot_cancelled),
                cancel_tx,
            },
        );

        let stage_before = app.handle_background_event(Event::SenderStage {
            transfer_id: "t-cancel".to_string(),
            stage: "reconfirming_receiver",
        });
        assert_eq!(stage_before.unwrap()["event"], "transfer.stage");

        let response = app
            .command(json!({"command": "cancel", "transfer_id": "t-cancel"}))
            .await;
        assert_eq!(response["event"], "transfer.cancelled");
        assert!(snapshot_cancelled.load(Ordering::Acquire));
        assert!(cleaned.load(Ordering::Acquire));

        assert!(
            app.handle_background_event(Event::SenderStage {
                transfer_id: "t-cancel".to_string(),
                stage: "waiting_for_approval",
            })
            .is_none()
        );
        assert!(
            app.handle_background_event(Event::SenderProgress {
                transfer_id: "t-cancel".to_string(),
                event: SendEvent::Accepted,
            })
            .is_none()
        );
        assert!(
            app.handle_background_event(Event::SenderDone {
                transfer_id: "t-cancel".to_string(),
                result: Ok(owly_airdrop::proto::sender::Outcome::Delivered),
            })
            .is_none()
        );
    }

    #[tokio::test]
    async fn discovery_finish_prunes_unconfirmed_peers_while_keeping_confirmed_ones() {
        use discovery::{Peer, Update};
        let (tx, mut rx) = mpsc::unbounded_channel();
        let mut app = App::new(tx);
        let addr_a = SocketAddrV6::new("fe80::10".parse().unwrap(), 8770, 0, 3);
        let addr_b = SocketAddrV6::new("fe80::11".parse().unwrap(), 8770, 0, 3);
        let found = |generation, addr, name: &str| Event::Scan {
            generation,
            update: Update::Listed(Peer {
                address: addr,
                name: name.into(),
                flags: RECEIVER_FLAGS | SUPPORTS_DVZIP,
                mdns: true,
                awdl: false,
            }),
        };

        let a = app
            .handle_background_event(found(0, addr_a, "Phone A"))
            .unwrap();
        let b = app
            .handle_background_event(found(0, addr_b, "Phone B"))
            .unwrap();
        let peer_a = a["peer_id"].as_str().unwrap().to_string();
        let peer_b = b["peer_id"].as_str().unwrap().to_string();
        assert_eq!(app.peers.len(), 2);

        app.stop_discovery().await;
        let a_again = app
            .handle_background_event(found(1, addr_a, "Phone A"))
            .unwrap();
        assert_eq!(a_again["peer_id"], peer_a);

        let finished = app
            .handle_background_event(Event::DiscoveryFinished { generation: 1 })
            .unwrap();
        assert_eq!(finished["event"], "discovery.finished");
        assert_eq!(finished["receivers"], 1);
        assert!(app.peers.contains_key(&peer_a));
        assert!(!app.peers.contains_key(&peer_b));

        let lost_event = match rx.try_recv().unwrap() {
            Event::Json(val) => val,
            other => panic!("expected Event::Json(device.lost), got {other:?}"),
        };
        assert_eq!(lost_event["event"], "device.lost");
        assert_eq!(lost_event["peer_id"], peer_b);
    }

    #[tokio::test]
    async fn finished_scan_does_not_report_discovery_running() {
        let (tx, _) = mpsc::unbounded_channel();
        let mut app = App::new(tx);
        app.browse_task = Some(tokio::spawn(async {}));
        app.handle_background_event(Event::DiscoveryFinished { generation: 0 });
        let status = app.command(json!({"command":"status"})).await;
        assert_eq!(status["discovering"], false);
        assert_eq!(status["receiver_active"], false);
        assert_eq!(status["mdns_registered"], false);
    }

    #[test]
    fn parses_numeric_or_string_transfer_ids() {
        assert_eq!(parse_u64(&json!(42)), Some(42));
        assert_eq!(parse_u64(&json!("42")), Some(42));
        assert_eq!(parse_u64(&json!("../42")), None);
        assert_eq!(parse_u64(&Value::Null), None);
    }

    #[test]
    fn serializes_large_transfer_ids_as_exact_decimal_strings() {
        let value = json!({"transfer_id": transfer_id_string(u64::MAX)});
        assert_eq!(value["transfer_id"].as_str(), Some("18446744073709551615"));
        assert_eq!(parse_u64(&value["transfer_id"]), Some(u64::MAX));
    }

    #[cfg(unix)]
    #[test]
    fn tightens_same_owner_identity_directory_to_private_mode() {
        use std::os::unix::fs::{MetadataExt, PermissionsExt};

        let temporary = tempfile::tempdir().unwrap();
        let identity = temporary.path().join("identity");
        std::fs::create_dir(&identity).unwrap();
        std::fs::set_permissions(&identity, std::fs::Permissions::from_mode(0o755)).unwrap();

        ensure_private_directory(&identity).unwrap();

        let metadata = std::fs::symlink_metadata(&identity).unwrap();
        assert_eq!(metadata.mode() & 0o7777, 0o700);
        assert_eq!(metadata.uid(), nix::unistd::Uid::effective().as_raw());
    }

    #[cfg(unix)]
    #[test]
    fn rejects_symlink_as_identity_directory() {
        let temporary = tempfile::tempdir().unwrap();
        let target = temporary.path().join("target");
        let identity = temporary.path().join("identity");
        std::fs::create_dir(&target).unwrap();
        std::os::unix::fs::symlink(&target, &identity).unwrap();

        assert!(ensure_private_directory(&identity).is_err());
    }

    #[test]
    fn accepts_json_objects_and_rejects_malformed_or_scalar_input() {
        assert!(parse_input_line(r#"{"command":"status"}"#).is_ok());
        assert_eq!(
            parse_input_line("[]").unwrap_err(),
            "each input line must be a JSON object"
        );
        assert_eq!(
            parse_input_line("not-json").unwrap_err(),
            "input must be valid JSON"
        );
    }

    #[test]
    fn rejects_relative_paths_and_special_input_shapes() {
        assert!(stage_selected_files(Some(&json!(["relative.txt"]))).is_err());
        assert!(stage_selected_files(Some(&json!([]))).is_err());
        assert!(stage_selected_files(Some(&json!("/tmp/file"))).is_err());
    }

    #[test]
    fn snapshots_unicode_regular_file_and_rejects_symlink() {
        let directory = tempfile::tempdir().unwrap();
        let file = directory.path().join("фото.jpg");
        std::fs::write(&file, b"image bytes").unwrap();
        let selected = stage_selected_files(Some(&json!([file.to_string_lossy()]))).unwrap();
        assert_eq!(selected.paths.len(), 1);
        assert_eq!(selected.paths[0].file_name().unwrap(), "фото.jpg");
        assert_eq!(std::fs::read(&selected.paths[0]).unwrap(), b"image bytes");
        #[cfg(unix)]
        {
            use std::os::unix::fs::MetadataExt;
            assert_eq!(
                selected._directory.path().metadata().unwrap().mode() & 0o777,
                0o700
            );
            assert_eq!(selected.paths[0].metadata().unwrap().mode() & 0o777, 0o600);
        }
        let staged_directory = selected._directory.path().to_path_buf();
        drop(selected);
        assert!(!staged_directory.exists());

        #[cfg(unix)]
        {
            let link = directory.path().join("alias.jpg");
            std::os::unix::fs::symlink(&file, &link).unwrap();
            assert!(stage_selected_files(Some(&json!([link.to_string_lossy()]))).is_err());
        }
    }

    #[test]
    fn snapshot_is_unchanged_when_selected_path_is_replaced_afterward() {
        let directory = tempfile::tempdir().unwrap();
        let file = directory.path().join("photo.jpg");
        std::fs::write(&file, b"selected bytes").unwrap();
        let selected = stage_selected_files(Some(&json!([file.to_string_lossy()]))).unwrap();

        std::fs::remove_file(&file).unwrap();
        std::fs::write(&file, b"replacement bytes").unwrap();

        assert_eq!(
            std::fs::read(&selected.paths[0]).unwrap(),
            b"selected bytes"
        );
    }

    #[test]
    fn hardlink_inputs_become_independent_private_snapshots() {
        let directory = tempfile::tempdir().unwrap();
        let original = directory.path().join("original.bin");
        let link = directory.path().join("linked.bin");
        std::fs::write(&original, b"hardlinked input").unwrap();
        std::fs::hard_link(&original, &link).unwrap();
        let selected = stage_selected_files(Some(&json!([link.to_string_lossy()]))).unwrap();

        std::fs::write(&original, b"changed input").unwrap();
        assert_eq!(
            std::fs::read(&selected.paths[0]).unwrap(),
            b"hardlinked input"
        );
    }

    #[test]
    fn cancelled_snapshot_stops_before_reading_file_contents() {
        let directory = tempfile::tempdir().unwrap();
        let file = directory.path().join("large.bin");
        std::fs::write(&file, vec![0_u8; 128 * 1024]).unwrap();
        let cancelled = AtomicBool::new(true);
        let error =
            stage_selected_files_with_cancel(Some(&json!([file.to_string_lossy()])), &cancelled)
                .unwrap_err();
        assert!(error.contains("cancelled"));
    }

    #[cfg(unix)]
    #[test]
    fn rejects_fifo_and_outgoing_size_limits() {
        use nix::sys::stat::Mode;
        use nix::unistd::mkfifo;

        let directory = tempfile::tempdir().unwrap();
        let fifo = directory.path().join("pipe");
        mkfifo(&fifo, Mode::S_IRUSR | Mode::S_IWUSR).unwrap();
        assert!(stage_selected_files(Some(&json!([fifo.to_string_lossy()]))).is_err());

        let first = directory.path().join("first.bin");
        let second = directory.path().join("second.bin");
        std::fs::write(&first, b"12345").unwrap();
        std::fs::write(&second, b"67890").unwrap();
        let error = stage_selected_files_with_limits(
            Some(&json!([first.to_string_lossy(), second.to_string_lossy()])),
            8,
            8,
            &AtomicBool::new(false),
        )
        .unwrap_err();
        assert!(error.contains("outgoing transfer limit"));

        let oversized = directory.path().join("oversized.bin");
        File::create(&oversized)
            .unwrap()
            .set_len(MAX_OUTGOING_FILE_BYTES + 1)
            .unwrap();
        let error = stage_selected_files(Some(&json!([oversized.to_string_lossy()]))).unwrap_err();
        assert!(error.contains("archive limit"));
    }

    #[test]
    fn rejects_directories_until_recursive_send_is_path_race_safe() {
        let directory = tempfile::tempdir().unwrap();
        let folder = directory.path().join("Folder");
        std::fs::create_dir(&folder).unwrap();

        let error = stage_selected_files(Some(&json!([folder.to_string_lossy()]))).unwrap_err();
        assert!(error.contains("directories"));
    }

    #[test]
    fn reports_truthful_received_offer_shape() {
        let offer = Offer::Urls(vec!["https://example.test/".into()]);
        let (files, urls) = describe_offer(&offer);
        assert!(files.is_empty());
        assert_eq!(urls, vec!["https://example.test/"]);
    }
}
