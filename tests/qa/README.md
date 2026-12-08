# QA coverage

CTest currently registers five targets: `backend-test`, `platform-ipc-test`, `notification-sanitizer-test`, `owly-controller-test`, and `rust-backend-test`.

Covered: diagnostics JSON; single-instance IPC framing and URL validation at the class boundary, including malformed JSON, trailing and oversized frames; notification control/bidi sanitization; settings persistence and Unix permissions/symlink handling; Phase 2 preference validation/reset, display-name environment propagation, and fake-clock visibility expiry/indefinite mode; history persistence, reload recovery, bounds, removal/clear behavior and controller open-request gating; representative OwlyController transitions; Rust parser, selected-path checks, identity directory protections and transfer-ID handling.

Not covered: interactive QML dialogs; main.cpp canonical containment at the actual desktop opener; full `--send`/Dolphin behavior; notification action-to-live-offer delivery (KF6 has no public action-list accessor and the platform class has no injection seam); real radio discovery/transfer interoperability; hostile archive traversal/collision/symlink and partial-cleanup behavior; external-owner preservation and graceful shutdown while Owly holds a live lease.

Latest local verification: CMake build passed and CTest passed 5/5; Rust helper tests passed 11/11. A five-second offscreen `--mock` launch stayed alive without QML warnings. The build generated the QML cache; standalone `qmllint` was not successful in this environment. See [`docs/qa/independent-review.md`](../../docs/qa/independent-review.md) for detailed evidence and remaining acceptance gaps.
