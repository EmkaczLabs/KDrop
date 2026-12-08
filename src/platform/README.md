# Desktop integration API contract

These classes are wired into the main executable and link KDE Frameworks 6 StatusNotifierItem and Notifications, Qt Widgets and Qt Network.

## System tray

`SystemTray` owns a `KStatusNotifierItem` with the stable id `com.github.EmkaczLabs.KDrop`. It emits open and quit requests. `setReceiving()` updates the tooltip; `setPendingOffer()` requests attention. It never starts or stops the radio. A full tray action menu and all requested icon states remain future work.

## Notifications

`Notifications::showIncomingOffer()` requires a non-empty backend request id and displays sender plus bounded file names/sizes. Accept/Decline actions emit request IDs to the backend adapter. The caller must pass IDs which are live, and route them to the backend's one-shot authorization operation. Call `dismissIncomingOffer()` when the backend withdraws or expires that request. This presentation helper never accepts or declines on its own.

Completion notifications emit open-file and open-destination intents only after a user action. The application validates received paths as regular, non-symlink files canonically beneath the current receive directory before opening them. No path or URL is opened automatically. URL-only incoming offers show a neutral “Shared link” label.

## Single instance

`SingleInstance::startOrForward()` starts the primary local server or forwards a bounded `show` / local-file URL command to the active same-user process. The endpoint is in a private per-user runtime directory and uses `UserAccessOption`; it does not evaluate shell text. It rejects malformed JSON, non-local URLs, overlong commands and more than 128 files. A stale server socket is not forcibly removed; failure is surfaced rather than risking removal of a live owner's endpoint.

## Desktop entries

The executable accepts `kdrop --send FILE...`, validates local regular files and stages them for the user to select a nearby recipient. The Dolphin service-menu entry is installed under KDE's KIO service-menu data directory. `kdrop-autostart.desktop` remains an opt-in template and is not installed; `--background` is not implemented.

The singleton also holds a `QLockFile` beneath the per-user runtime directory (falling back to the app config directory only if no runtime directory is available). The lock arbitrates process ownership; the local socket is only the message transport. Commands are newline-delimited JSON, bounded to 1 MiB, and must fit in one command per connection.
