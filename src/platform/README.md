# Desktop integration API contract

These classes are wired into the main executable and link KDE Frameworks 6 StatusNotifierItem and Notifications, Qt Widgets and Qt Network.

## System tray

`SystemTray` owns a `KStatusNotifierItem` with the stable id `com.github.EmkaczLabs.KDrop`. Its menu exposes Open, enable/disable, visibility duration, Send files, receive folder, Settings and Quit. Each action emits an intent; `main.cpp` wires those intents to the controller or UI. Tray enable requests present the main window before calling `startRadio()`, so the UI can show any additional radio-mode consent. The tray itself never takes over a radio session.

The tray reflects receiving, starting, discovery, outgoing transfer, pending offer and error states through its icon, status and tooltip. `available()` uses Qt's platform tray availability check because KF6 `KStatusNotifierItem` does not expose a host-registration query. The close-to-tray filter hides the window only when the persisted preference is enabled and a tray is available; otherwise closing the window exits the app. `--background` also hides only when both conditions are met and never starts the radio.

## Notifications

`Notifications::showIncomingOffer()` requires a non-empty backend request id and displays sender plus bounded file names/sizes. Accept/Decline actions emit request IDs once; the associated offer is removed before the signal is sent. The caller must pass live IDs and route them to the backend's one-shot authorization operation. Call `dismissIncomingOffer()` when the backend withdraws or expires that request. Disabling notifications dismisses pending offers and suppresses future notifications. This presentation helper never accepts or declines on its own.

Completion notifications emit open-file and open-destination intents only after a user action. The application validates received paths as regular, non-symlink files canonically beneath the current receive directory before opening them. No path or URL is opened automatically. URL-only incoming offers show a neutral “Shared link” label.

## Single instance

`SingleInstance::startOrForward()` starts the primary local server or forwards a bounded `show` / local-file URL command to the active same-user process. The endpoint is in a private per-user runtime directory and uses `UserAccessOption`; it does not evaluate shell text. It rejects malformed JSON, non-local URLs, overlong commands and more than 128 files. A stale server socket is not forcibly removed; failure is surfaced rather than risking removal of a live owner's endpoint.

## Desktop entries

The executable accepts `kdrop --send FILE...`, validates local regular files and stages them for the user to select a nearby recipient. Tray file selection uses a native file dialog and stages the selection in the same UI flow. Neither entrypoint sends automatically. `--background` is an explicit startup hint and never activates the radio.

Autostart is disabled by default. When enabled in settings, `Autostart::setEnabled()` writes the user's `autostart/kdrop.desktop` entry atomically with `QSaveFile`, using an absolute executable path and no shell. It only replaces or removes entries carrying KDrop's ownership marker. If writing fails, the application restores the preference to disabled and surfaces the error in the tray tooltip.

Before loading QML, `main.cpp` loads translations from the `:/i18n/kdrop_<locale>.qm` or `:/i18n/kdrop_<language>.qm` resource path, then falls back to `locale/<language>/LC_MESSAGES/kdrop.qm` under the generic data locations. Missing translations fall back to source strings.

The singleton also holds a `QLockFile` beneath the per-user runtime directory (falling back to the app config directory only if no runtime directory is available). The lock arbitrates process ownership; the local socket is only the message transport. Commands are newline-delimited JSON, bounded to 1 MiB, and must fit in one command per connection.
