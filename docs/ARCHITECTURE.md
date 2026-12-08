# Architecture

## Current implementation

The Qt/Kirigami executable hosts the QML presentation, a read-only Owly diagnostics adapter, an `OwlyController`, and isolated KDE platform services. `OwlyController` owns a `QProcess` for the pinned Rust helper. The helper uses Owly's public D-Bus and AirDrop library APIs; stdin/stdout carry versioned JSON Lines messages. Standard output is reserved for protocol events and logs go to standard error. See [the adapter contract](backend-contract.md) and [ADR 0001](adr/0001-backend-selection.md).

The presentation can start and stop a session after a user action, requires a second confirmation for exclusive or unknown radio mode, browses peers, sends chosen files, and displays incoming offers for explicit approval. It requests a read-only probe on startup but never acquires the radio automatically. The receive folder and visibility duration persist. Timed visibility counts down in the UI and stops the application-owned session at expiry. Transfer history persists locally, is limited to 100 records/512 KiB, and can be cleared or removed without deleting files.

KDE integration includes a KStatusNotifierItem, KNotifications, bounded same-user local-socket activation and file-selection forwarding. The installed Dolphin menu invokes `--send`, which stages validated files for explicit peer selection; it does not start radio or send automatically. Autostart is not enabled.

## Limitations

No physical KDrop interoperability has been verified. Owly Everyone mode is the only supported receiver visibility mode, has no receive progress, and does not provide BLE receiver wake. Outgoing progress reports compressed archive bytes. Device-name/notification/tray preferences, optional autostart, a complete tray menu, drag-and-drop, and Contacts Only remain incomplete. Mock mode runs the controller against deterministic simulated events for startup confirmation, discovery, incoming authorization, outgoing progress, cancellation, and history. It cannot launch the helper, access the radio or network, or read/write transfer files. Simulated events and history carry an explicit marker.
