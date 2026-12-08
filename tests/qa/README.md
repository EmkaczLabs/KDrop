# QA coverage

CTest currently registers seven targets: `backend-test`, `platform-ipc-test`, `notification-sanitizer-test`, `autostart-test`, `received-file-opener-test`, `owly-controller-test`, and `rust-backend-test`.

Covered: diagnostics JSON; single-instance IPC framing and URL validation at the class boundary, including malformed JSON, trailing and oversized frames; notification control/bidi sanitization; settings persistence and Unix permissions/symlink handling; Phase 2 preference validation/reset, display-name environment propagation, and fake-clock visibility expiry/indefinite mode; history persistence, reload recovery, bounds, removal/clear behavior and controller open-request gating; representative OwlyController transitions; Rust parser, selected-path checks, identity directory protections and transfer-ID handling.

Not covered: interactive QML dialogs; full `--send`/Dolphin behavior; notification action-to-live-offer delivery through the actual KDE notification server; real radio discovery/transfer interoperability; complete receiver transport limits and partial-cleanup behavior; external-owner preservation and graceful shutdown while Owly holds a live lease. Received-file containment is covered at the shared predicate boundary; rename/swap between validation and desktop open remains untested.

Latest local verification: Debug and Release CTest passed 7/7, `kdrop_qmllint` completed, and Rust tests passed 11 unit plus 5 archive fixture tests. The package check passed 7/7; its extracted helper handshake and four-second offscreen `--mock` launch passed with no output. See [`docs/qa/independent-review.md`](../../docs/qa/independent-review.md) for evidence and remaining acceptance gaps.
