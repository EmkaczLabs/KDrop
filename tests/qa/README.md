# QA coverage

CTest currently registers five targets: `backend-test`, `platform-ipc-test`, `notification-sanitizer-test`, `owly-controller-test`, and `rust-backend-test`.

Covered: diagnostics JSON; single-instance IPC framing and URL validation at the class boundary; notification control/bidi sanitization; settings persistence and Unix permissions/symlink handling; visibility preference validation; history persistence, reload recovery, bounds, removal/clear behavior and controller open-request gating; representative OwlyController transitions; Rust parser, selected-path checks, identity directory protections and transfer-ID handling.

Not covered: QML visibility countdown expiry and interactive dialogs; main.cpp canonical containment at the actual desktop opener; full `--send`/Dolphin behavior; notification action-to-live-offer delivery; real radio discovery/transfer interoperability; hostile archive traversal/collision/symlink and partial-cleanup behavior; graceful shutdown while Owly holds a live lease.

Latest local verification: CMake build passed and CTest passed 5/5. A five-second offscreen `--mock` launch stayed alive without QML warnings. The build generated the QML cache; standalone `qmllint` was not successful in this environment. See [`docs/qa/independent-review.md`](../../docs/qa/independent-review.md) for detailed evidence and remaining acceptance gaps.
