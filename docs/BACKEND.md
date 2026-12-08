# Backend integration

## Selected upstream

The production helper uses the Rust APIs from Owly 0.5.0, pinned in
`backend/kdrop-backend/Cargo.toml` and `Cargo.lock` to git revision
`9d4b0fe23ba0625922eb500115093a0d738da749` of
[`t4t5/owly`](https://github.com/t4t5/owly). The pinned workspace declares
MIT licensing. KDrop does not link Omdrop or NekoDrop.

The pin exposes `owlyd::api::{connect, radio, RadioProxy::probe, acquire,
release}`, and the `owly_airdrop` receiver, mDNS browse/register and sender
APIs. `Receiver::Request` carries an explicit `accept`/`decline` handle;
`ReceiverEvent` carries withdrawal, completed URL/file receipt and failure
events. Sender events include acceptance and compressed-body byte progress.
The receiver API does not expose receive progress.

## Radio and session lifecycle

KDrop only calls `Acquire(0)` after the user starts AirDrop. `0` requests a
lease that lasts until release. Owly returns a lease identifier and link data;
KDrop retains that exact identifier and calls `Release` on stop. It never uses
the root-only detached lease API, adopts another process's lease, or kills an
Owly owner. A busy lease is reported as an error. When KDrop's D-Bus connection
owner disappears, Owly releases its lease. Repeated start is rejected while a
lease is held.

Before acquiring, the helper probes Owly and returns a confirmation request
when its reported mode is not `shared`. Discovery and transfers require an
active KDrop lease. Visibility duration is an application setting (600, 1800,
or 0 seconds); the C++ controller measures it with Linux `CLOCK_BOOTTIME` and
stops only its own active lease at expiry. `0` means no automatic expiry.

## Owly CLI comparison and session diagnostics

Owly 0.5.0's [native client](https://github.com/t4t5/owly/blob/9d4b0fe23ba0625922eb500115093a0d738da749/crates/owly-cli/src/airdrop.rs)
uses two discovery paths at the same time. It browses mDNS on the leased
interface, and reads the daemon’s current AWDL peers, trying port 8770 on
the link-local address derived from each peer. It calls `Sender::discover`
on candidate endpoints and lists the receiver name from the response.
The previous KDrop build only listened for mDNS and used the instance
label as the device name. Owly records that iPhone mDNS replies may never
reach the AWDL interface.

KDrop now uses both discovery paths. It passes the lease's interface index
as the IPv6 scope and tries only link-local receivers. It issues the pinned
Owly anonymous Everyone-mode Bluetooth wake advert through BlueZ for a
search or send. It requires a powered adapter with LE advertising support.
If wake registration fails, the search continues and reports the limitation.
Each search clears earlier results, merges matching addresses, and gives
confirmed receivers opaque identifiers. Sending confirms the receiver again
before submitting the offer. Remote acceptance is still required. Contacts
Only authorization and receive progress are unavailable.

KDrop binds the scoped receiver on port 8771 and starts serving before
mDNS registration, using a fresh 12-hex-digit service instance and host
label each session. As in Owly, flag 0x089 and the announcement burst count,
interval and pause come from the upstream protocol and lease contract.
KDrop uses its own private, persistent TLS identity. The previous application
used a long UUID-based service instance and reused the host name across
sessions. Their impact on Apple caching requires physical testing.

The application shows an active receiver after the helper reports ownership,
a bound listener and successful local registration. It monitors the owned
lease and receiver. Loss of either clears the UI state and pending work.
Owly’s public mDNS registration handle provides no acknowledgement from a
peer. Local readiness cannot establish over-the-air delivery. Dropping the
handle schedules a best-effort DNS goodbye. Normal release uses the owned
lease ID and waits for owlyd's response. Closing the main window with the
tray active leaves this session running until expiry, Stop, or Quit.

The diagnostics view reports versions, lease ownership, listening and local
mDNS state, discovery, supported wake at scan time and a bounded list of
24 UTC lifecycle events. It excludes device names, network addresses,
filenames, paths and raw errors. Its loopback regression verifies the
actual pinned TLS `/Discover` handshake and name check. Testing a real Apple
device requires the physical acceptance procedure.

## JSON-lines protocol

The helper uses protocol version 1 over the child process's standard input and
output. Each line is one JSON object. Input is capped at 1 MiB. The helper is
started with an argument vector and a validated `KDROP_DEVICE_NAME`; no shell
is involved. `backend.ready` includes protocol and Owly versions. Events and
command replies are structured JSON; stderr is diagnostic only.

Commands are `status`, `probe`, `start`, `stop`, `discover`, `accept`, `decline`, `send`,
and `cancel`. A start request carries an absolute `destination`, a validated
`display_name`, and `confirm_exclusive` after the UI's explicit confirmation.
The `start` and `radio.started` messages include destination and display name.
Incoming file requests remain pending until an explicit `accept` or `decline`
command. Owly's pinned `ASK_TIMEOUT` is 15 seconds. URL offers are reported as
URLs without opening them. Outgoing selection accepts regular files only;
directories, symlinks, and special files are rejected.

Every transfer ID in an event or reply is a decimal string. This avoids loss
of precision in JSON consumers for `u64` IDs. Incoming Owly IDs restart with
each receiver, so KDrop maps them to a random-seeded monotonic ID for the
helper process lifetime. Duplicate and stale authorization requests are
rejected; events from stopped receiver/discovery generations are ignored.

Example:

```json
{"event":"backend.ready","protocol_version":1,"backend_version":"0.1.0","owly_version":"0.5.0","radio_owned":false}
{"command":"start","request_id":"1","destination":"/home/alice/Downloads/AirDrop","display_name":"KDrop Linux"}
{"event":"radio.confirmation_required","request_id":"1","mode":"exclusive","radio_acquired":false}
{"command":"start","request_id":"2","destination":"/home/alice/Downloads/AirDrop","display_name":"KDrop Linux","confirm_exclusive":true}
{"event":"radio.started","request_id":"2","radio_owned":true,"receiver_active":true,"receive_progress":false}
{"event":"transfer.incoming","transfer_id":"1152921504606846977","acceptance_required":true,"authorization_timeout_seconds":15}
{"command":"accept","request_id":"3","transfer_id":"1152921504606846977"}
```

## Receive behavior and API limits

KDrop uses `Receiver::Config` and `Receiver::Options` from the pinned source,
with per-session limits of 8 GiB compressed input, 8 GiB expanded data, 4096
archive entries and 8 receiver connections. Owly's extraction rules reject
absolute/traversal paths, unsafe components, duplicate or unoffered entries,
hard links, symlinks and special files; they also enforce membership in the
offer and the configured byte and entry limits. Extraction uses a private
staging directory beneath the destination, creates files with `create_new`,
and atomically renames top-level entries without overwriting existing names
on Linux.

One upstream limitation remains at the API boundary: if finalization moves an
earlier top-level item successfully and a later move fails, the pinned
`Staging::finish` API does not roll back the already moved item, and the
receiver's failure event does not return those paths. KDrop cannot safely
implement rollback from the public event contract. Such a failure can leave a
partial completed item in the destination; this is not reported as full
success. Incomplete uploads still remain in staging and are removed when the
staging object is dropped.

## Local checks

Run the backend's isolated unit suite with:

```sh
cargo test --locked --manifest-path backend/kdrop-backend/Cargo.toml
```

No physical radio test is implied by these checks. A hardware test requires a
separate explicit user authorization.
