# C++ / Owly helper contract

The Qt application owns a `QProcess` running `kdrop-backend`. It sends one JSON object per line on stdin and reads one JSON event per line from stdout. Backend logs should go to stderr. Each command may carry `request_id`; its immediate response echoes that value. Asynchronous events carry operation or transfer IDs.

## Process handshake

The first message is:

    {"event":"backend.ready","protocol_version":1,"backend_version":"0.1.0","owly_version":"0.5.0","radio_owned":false}

Reject unsupported `protocol_version` values. Close stdin or stop the child when the app exits. EOF triggers cleanup; D-Bus connection loss also releases the helper-owned Owly lease.

## Commands

- `{"command":"probe","request_id":"p1"}` — read-only Owly hardware report (`radio.diagnostics`); does not acquire a lease.
- `{"command":"start","destination":"/absolute/path","request_id":"s1"}` — probes, then asks Owly to acquire a radio lease. If the reported mode is exclusive or unknown, the response is `radio.confirmation_required` and no lease is acquired. The UI must explain Wi-Fi impact and send the same command again with `confirm_exclusive:true` after user confirmation.
- `{"command":"start","confirm_exclusive":true,"destination":"/absolute/path"}` — explicit authorization to acquire in exclusive/unknown mode.
- `{"command":"stop"}` — closes the receiver, removes this helper's mDNS service, declines outstanding unhandled prompts, cancels outgoing jobs and releases only this helper's lease.
- `{"command":"status"}` — local helper state only.
- `{"command":"discover","duration_seconds":15}` — browse AirDrop mDNS for 1–120 seconds. Requires KDrop to be started.
- `{"command":"send","peer_id":"<device id>","files":["/absolute/file"]}` — send selected absolute regular files to a currently discovered peer.
- `{"command":"accept","transfer_id":"123"}` / `{"command":"decline","transfer_id":"123"}` — answer one pending incoming offer. The ID is the local Owly request ID, encoded as a decimal string so every `u64` value remains exact across JSON implementations.
- `{"command":"cancel","transfer_id":"<outgoing transfer UUID>"}` — cancel the outgoing sender task by dropping its future/socket.

Input lines over 1 MiB, malformed JSON, non-object JSON, relative paths, symlinks, directories, and special files are rejected. File paths are passed to Owly as `PathBuf` values; no shell is invoked. Directory sending is disabled until Owly can archive directory contents without path-replacement races: the pinned sender skips entries identified as symlinks during traversal, but later opens file paths by name rather than by a previously checked file handle.

## Event names

- `radio.diagnostics`, `radio.confirmation_required`, `radio.started`, `stopped`
- `discovery.started`, `device.found`, `device.lost`, `discovery.finished`
- `sender.discovered`, `transfer.incoming`, `transfer.response`, `transfer.withdrawn`
- `transfer.accepted`, `transfer.progress`, `transfer.completed`, `transfer.declined_or_timed_out`, `transfer.failed`, `transfer.cancelled`
- `error`

Incoming offer and lifecycle events encode every `transfer_id` as a decimal string, including local Owly request IDs and outgoing UUIDs. The same string is sent back in accept/decline/cancel commands. Incoming offer data reports sender name/model, offered file names, sizes when present, and URL offers. Display sender-controlled fields as untrusted text. Offers require explicit accept/decline and expire according to Owly's 15-second timeout. Received file paths are reported on completion; URLs are delivered to the UI but are never opened by the helper.

Outgoing progress values are the byte counts of the **compressed archive**, as exposed by Owly's sender API; they must not be presented as original-file byte counts. The receive API exposes no progress events, so the GUI should show an indeterminate receiving state until completion/failure. `Declined` and no response share an Owly outcome, so KDrop labels it `transfer.declined_or_timed_out`.

## Audited upstream contracts

The helper pins Owly commit `9d4b0fe23ba0625922eb500115093a0d738da749`:

- `owlyd::api::RadioProxy` exposes `probe`, `acquire` and `release`. `Acquire(0)` creates a connection-owned lease; its documentation says a lease ends when released, expired, or its bus owner disconnects. Polkit gates acquisition. There is no API to terminate another owner's lease.
- `owly_airdrop::driver::receiver::Receiver::bind`/`run` provides request handles with `accept`/`decline` plus `Withdrawn`, `Received`, `Urls`, and `Failed` events. `proto::receiver` serves Everyone mode only. It has no receive progress event.
- `owly_airdrop::driver::mdns::Mdns` provides a registration handle and browser with resolved `Found` and `Lost` events.
- `owly_airdrop::driver::sender::Sender::discover` and `send` provide accepted/progress/outcome events. The public direct sender API does not include BLE receiver wake or a dedicated cancel method. Cancellation by dropping the sender future closes its current socket; a blocking archive preparation already started may finish in the background without sending.

The `owly` CLI's `browse`, `send`, and interactive `receive` are not stable structured-event APIs. `doctor --json` is structured and read-only; Owly's D-Bus `Probe` yields the same diagnostic report. Omdrop core offers JSON status/peer commands and sending progress, but currently does not expose a documented public incoming-offer IPC service and its receiver approval notification path has Omarchy-specific integration. KDrop does not rely on Omarchy.

The development machine's previously verified Owly receive and active `owlyd.service` are not evidence of KDrop hardware behavior. The helper has not acquired a lease or been tested with a phone. Keep radio acceptance tests separate and authorized.
