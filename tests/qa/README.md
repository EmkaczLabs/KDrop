# QA coverage

CTest currently registers seven targets: `backend-test`, `platform-ipc-test`, `notification-sanitizer-test`, `autostart-test`, `received-file-opener-test`, `owly-controller-test`, and `rust-backend-test`.

Covered: diagnostics JSON; single-instance IPC framing and URL validation at the class boundary, including malformed JSON, trailing and oversized frames; notification control/bidi sanitization; settings persistence and Unix permissions/symlink handling; Phase 2 preference validation/reset, display-name environment propagation, and fake-clock visibility expiry/indefinite mode; history persistence, reload recovery, bounds, removal/clear behavior and controller open-request gating; representative OwlyController transitions; Rust parser, selected-path checks, identity directory protections and transfer-ID handling.

Not covered: interactive QML dialogs; full `--send`/Dolphin behavior; notification action-to-live-offer delivery through the actual KDE notification server; real radio discovery/transfer interoperability; complete receiver transport limits and partial-cleanup behavior; external-owner preservation and graceful shutdown while Owly holds a live lease. Received-file containment is covered at the shared predicate boundary; rename/swap between validation and desktop open remains untested.

Latest local verification: the focused received-file containment target passes. Full Debug/Release CTest passed 6/6 before that target was added; Rust helper tests passed 11 unit and 5 archive fixture tests. A five-second offscreen `--mock` launch stayed alive without QML warnings. See [`docs/qa/independent-review.md`](../../docs/qa/independent-review.md) for detailed evidence and remaining acceptance gaps.
