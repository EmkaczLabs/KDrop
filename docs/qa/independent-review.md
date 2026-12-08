# Independent QA and security review

Review date: 2026-12-08  
Reviewed revision: `e8a8459` plus the current integrated uncommitted changes.  
Scope: persistent settings/history, history file-opening, visibility timer, helper/controller lifecycle, IPC, notifications, `--mock` session behavior, QML runtime and current tests. No physical radio operation or package installation was performed.

## Findings

### Capability boundary: Contacts Only is not claimed

**Evidence:** The UI states that the implementation advertises Everyone visibility and does not provide Contacts Only (`qml/Main.qml:565-570`). Owly helper registers an AirDrop service using its fixed `AIRDROP_FLAGS` (`backend/kdrop-backend/src/main.rs:246-257`); there is no settings property or control for Contacts Only.

**Impact:** This follows the brief's instruction not to claim Contacts Only without backend support and verified interoperability. UI disclosure is correct; no acceptance failure is assigned for the unsupported capability.

**Reproduction:** Inspect the visibility settings and session information; only Everyone behavior is offered and the UI discloses that Contacts Only is unsupported.

### [P2 / security verification gap] Received-file containment still lacks boundary tests

**Evidence:** History requests are restricted to incoming, completed entries and valid path indices (`src/backend/owlycontroller.cpp:475-492`). The application then requires a regular non-symlink file with canonical path beneath the canonical receive directory before opening (`src/main.cpp:209-234`). Controller tests cover incomplete records and index validation (`tests/backend/owlycontroller_test.cpp:153-211`), but do not exercise the main containment callback or filesystem changes between validation and `QDesktopServices::openUrl`. Visibility countdown uses `CLOCK_BOOTTIME` on Linux and a private injected-clock seam (`src/backend/owlycontroller.cpp:1539-1605`, `src/backend/owlycontroller.h:131-139`); fake-clock expiry and indefinite-visibility tests now pass (`tests/backend/owlycontroller_test.cpp:100-148`).

**Impact:** Source-level path guards are present, but containment at the UI boundary could regress without CI detection. There remains a same-user TOCTOU window between canonical-path checks and the desktop open request; no exploit was demonstrated. Visibility expiry is controller-tested and no longer a listed gap.

**Reproduction:** There is no automated path-boundary test for files inside/outside the destination, symlink entries, or rename/swap after validation. Add an injected opener/containment predicate test; no radio is needed.

## Persistence, bounds and handling reviewed

- `QSettings` path is checked for current-user ownership, immediate directory symlink, file symlink and regular-file type. On Unix the app settings directory is changed to mode `0700`, the settings file to `0600`; settings are synced and checked after writes (`src/backend/owlycontroller.cpp:177-239`). Tests verify those modes and that a symlinked settings file is not followed (`tests/backend/owlycontroller_test.cpp:58-107`).
- Destination and visibility duration persist across controller instances; allowed visibility values are exactly 0, 600, and 1800 seconds, with a 600-second default (`owlycontroller.cpp:43-46,348-437`). Tests cover persistence and rejection of an unsupported duration (`tests/backend/owlycontroller_test.cpp:40-56`).
- History is limited to 100 records and 512 KiB serialized, with per-entry caps on file count and text/path fields. Reloaded in-progress records become interrupted; persistence, bounding, status recovery, removal/clear semantics, and large/invalid metadata have focused tests (`owlycontroller.cpp:28-38,100-169,371-402,599-616`; `tests/backend/owlycontroller_test.cpp:121-150,213-315,317-364`). The bound is applied after QSettings has parsed the stored value; a locally tampered oversized config can therefore still cause extra parse/memory work, but the settings file is restricted to the current user.
- Opening a history record emits a path only for incoming completed transfers. The app canonicalizes the path and destination and refuses non-files, symlinks, and paths outside the destination (`requestOpenReceivedFile()` and `main.cpp` above). Removing/clearing history does not delete the file, covered by tests.
- Visibility countdown uses a `CLOCK_BOOTTIME`-backed controller clock on Linux and stops the helper session when the deadline expires. Changing duration during an active session restarts the countdown. Fake-clock tests verify countdown decrement, duration reset, automatic stop, and indefinite mode (`tests/backend/owlycontroller_test.cpp:100-148`). The real helper shutdown and suspend behavior remain unverified without a physical session.
- Notification text is bounded and neutralizes control and bidi formatting characters; sanitizer tests pass. Source guards enforce one-shot and stale-offer action checks (`src/platform/notifications.cpp:116-136`), but accept/decline action delivery cannot be isolated with the installed KF6 public API: `KNotification::actions()` is private and the created action objects are not QObject children. No notification callback seam exists, so desktop server action delivery remains untested.
- Phase 2 preferences persist notification, minimize-to-tray, autostart, display name and history retention alongside destination/visibility (`src/backend/owlycontroller.cpp:410-444,483-595`). `phaseTwoPreferencesPersistValidateAndReset` passes persistence, Unicode display name/environment, validation, and defaults (`tests/backend/owlycontroller_test.cpp:58-98`). New IPC rejection tests for malformed JSON, trailing bytes, and oversized frames pass (`tests/platform/singleinstance_test.cpp`); app-level path containment still lacks an injectable test seam. Matrix and remaining evidence are tracked in [`phase2-matrix.md`](phase2-matrix.md).
- Autostart creates its per-user desktop entry atomically, rejects symlinked/unowned config paths, and removes only entries carrying KDrop's ownership marker (`src/platform/autostart.cpp`). `autostart-test` checks managed creation/removal, private file permissions, unmanaged-entry preservation, and symlink refusal for both the entry and parent directory.
- The earlier hidden-window forwarded-send and 300 ms shutdown findings remain fixed in current source: forwarded paths activate the primary window (`main.cpp:132-156`), and the controller allows three seconds for helper shutdown (`owlycontroller.cpp:16,335-345`). Setup failures after lease acquisition explicitly release KDrop's lease; identity storage is protected against symlinks and has private permissions (`backend/kdrop-backend/src/main.rs:220-267,728-755`).

## Mock-session isolation review

- Simulated controller start/confirmation/stop, discovery, incoming-offer authorization, outgoing progress/failure/cancellation, and completion use controller fields and `QTimer::singleShot` events only (`src/backend/owlycontroller.cpp:1029-1324`). `ensureProcess()` and `enqueueCommand()` return immediately in mock mode (`owlycontroller.cpp:684-719`); the mock constructor skips persistent state loading (`276-286`), setting changes are memory-only (`412-445`), and `persistHistory()` is a no-op (`511-524`). These operation paths contain no call into the Rust helper, mDNS, radio APIs, `QFile::open`, or transfer file readers/writers.
- The mock warning says device/offer/activity events are simulated and no files are sent or received (`qml/Main.qml:207-212`). Fake outgoing events display selected names via `QFileInfo::fileName()` but do not stat/read file contents, and simulated history rows cannot expose an Open action (`owlycontroller.cpp:1182-1209`; `qml/Main.qml:932-943`). Tray receiving state is suppressed in mock mode (`src/main.cpp:249-250`); incoming mock notifications label the sender as a mock device (`main.cpp:159-171`).
- The mock guarantee is scoped to simulated radio/transfer operations, not all process plumbing: normal single-instance lock/socket handling remains active, and CLI `--mock --send` still calls `validateSelectedFiles()` to check path existence, type, readability, canonical form and command-size limits (`src/main.cpp:26-52`). That is filesystem metadata access, not reading or sending selected file contents. A user-requested “Open receive folder” remains a real desktop open action.
- `mockModeDoesNotStartHelperOrPersistMockRecords` verifies no helper/commands and no setting/history mutation; mock radio/discovery/offer and outgoing progress/cancel/failure tests verify deterministic in-memory transitions and that a nonexistent selected path is not created (`tests/backend/owlycontroller_test.cpp:465-621`). No OS-level syscall tracing was done, so this conclusion combines direct source tracing with the observable unit tests.

## Verification

- `cmake --build /tmp/kdrop-build --parallel 2` passed after Phase 2 test additions; `ctest --test-dir /tmp/kdrop-build --output-on-failure` passed all five targets (12.27 s).
- `cargo test --locked --manifest-path backend/kdrop-backend/Cargo.toml` passed 11/11 helper tests after exact string IDs and generation guards.
- `QT_QPA_PLATFORM=offscreen timeout 5s /tmp/kdrop-build/kdrop --mock` stayed alive for five seconds with no QML/application warnings (expected timeout exit 124). It instantiated the main QML page but did not exercise interactive dialogs.
- `qmllint qml/Main.qml` previously exited 255 without diagnostics in this environment; a standalone lint pass is not claimed. Current build QML cache generation succeeds.
- Current integrated Debug and Release builds pass CTest 6/6; `kdrop_qmllint` completes successfully. The CMake configure emits environment-specific missing imported Kirigami QML plugin target warnings and generated-translation install-prep author warnings; application and QML lint targets still complete.
- No radio operations were run. CI does not test wireless discovery/interoperability, real transfer completion, active-lease shutdown, or adversarial archive extraction.

## Acceptance status

Persistent destination/visibility settings and bounded persistent transfer history are implemented and covered by controller tests. Mock start/discovery/transfer paths are isolated from the helper, wireless APIs and file contents; startup still has the explicitly described local IPC and CLI metadata checks. Remaining concrete gaps are end-to-end tests for history file-opening containment, notification action delivery, adversarial receive extraction/partial cleanup, external-owner and live lease lifecycle behavior, and wireless interoperability. Contacts Only remains explicitly unsupported and is not claimed. No capability is considered physically verified by this review.
