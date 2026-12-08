# Phase 2 acceptance and QA matrix

Status reflects the current integrated working tree. No physical radio tests are included.

| Acceptance area | Current implementation evidence | QA evidence/status |
|---|---|---|
| Visibility: off, 10 min, 30 min, until disabled | Controller owns deadline/countdown with `CLOCK_BOOTTIME`; UI selector and countdown in `qml/Main.qml`; controller clock seam `setClockForTesting()` in `src/backend/owlycontroller.h`. | `visibilityCountdownUsesFakeBootClockAndStopsAtExpiry` and `untilDisabledVisibilityDoesNotExpireOnFakeClockJump` pass in `owly-controller-test`. No physical radio operation. |
| External radio ownership / repeated lifecycle | Rust start refuses if KDrop already has a lease. Receiver/discovery tasks use generations. | Review-only for cross-process ownership and real lease lifecycle: there is no isolated Owly `RadioProxy`/D-Bus seam, and no radio execution was authorized. Mock lifecycle tests pass; they do not prove external-owner preservation. |
| Persistent preferences and retention | `QSettings` reads/writes destination, visibility, notification, tray, autostart, display name and history retention; existing security guards apply. | `phaseTwoPreferencesPersistValidateAndReset` passes, including Unicode display name, helper environment, invalid values, persistence and reset defaults. |
| Autostart | Per-user entry uses `QSaveFile`, `--background`, and an ownership marker; disable only removes the app-managed entry. | `autostart-test` passes managed entry creation/removal, private file permissions, unmanaged-entry preservation, and symlink refusal. |
| Display name contract | Controller supplies `KDROP_DEVICE_NAME`; helper validates and applies name to receiver and sender config. | The settings/environment contract is unit-tested. Remote discovery/display behavior remains unverified without a peer device. |
| Notifications | `Notifications::setEnabled()` gates notices; incoming actions retain request IDs; pending offers are dismissed on response/expiry. | Source includes one-shot and stale-offer guards. Accept/decline action delivery has no isolated test: installed KF6 exposes `KNotification::actions()` privately and action objects are not QObject children; no callback seam exists. Desktop notification server behavior remains unverified. |
| IPC / desktop send | `SingleInstance` frames and bounds same-user local file requests; main validates and activates UI. | `platform-ipc-test` passes existing and new malformed JSON, trailing-frame, and oversized-frame rejection cases. The full `--send` forwarding flow is not exercised by this target. |
| History open containment | Controller only emits open intents for completed incoming records; main checks canonical path under the receive directory. | Add testable containment helper coverage for in/outside paths, symlink, missing/replaced file; do not launch desktop opener. |
| Malicious receive archives | Backend config applies compressed/uncompressed size, entry-count and connection limits; Owly receiver performs extraction. | No KDrop archive-extraction fixture test currently exists. Actual extraction boundary needs an injectable helper/archive seam; cross-checking upstream behavior/configuration does not verify end-to-end cleanup. |
| Mock isolation | Mock controller paths use in-memory state/QTimers and bypass helper/persistence. | Existing tests cover no child process/commands, no preference mutation and no transfer file creation. Add regression tests if new branches are introduced. |

## Test ownership and constraints

QA additions belong under `tests/`; report and acceptance mapping belong in this directory. Tests use temporary directories, fake clocks, injected callbacks and local IPC only. They must not acquire, stop or reconfigure wireless hardware, install packages, invoke the live desktop opener, or alter user settings.
