# Testing

Automated tests must run without wireless hardware and remain separate from physical interoperability tests. The hardware checklist is in [HARDWARE.md](HARDWARE.md).

Configure and build with `BUILD_TESTING=ON`, then run `ctest --output-on-failure` from the build directory. Current CTest targets are:

- `backend-test`: Owly diagnostics JSON parsing and failure cases.
- `platform-ipc-test`: same-user local IPC framing and URL validation at the `SingleInstance` class boundary, including malformed JSON, trailing bytes, and oversized-frame rejection.
- `notification-sanitizer-test`: control, bidi and length handling for notification text, plus the testable incoming action router's one-shot, stale, dismissed and disabled paths. KDE notification-server rendering and action delivery still require desktop verification.
- `autostart-test`: atomic managed-entry creation/removal, private file permissions, preservation of an unmanaged user entry, symlink refusal, and bounded existing-entry reads.
- `received-file-opener-test`: canonical receive-directory containment for regular files, including nested paths, outside/missing paths, symlink files, and invalid destinations.
- `owly-controller-test`: settings persistence/privacy and Phase 2 preference validation/reset, fake-clock visibility countdown/expiry, history persistence/bounds/open-request gating, controller state/event handling, and helper-exit cleanup.
- `rust-backend-test`: backend parser, path selection, identity-directory protections, exact transfer-ID serialization, helper unit cases, and real gzip/CPIO fixtures fed through the pinned Owly extraction and staging APIs.

The QML cache is compiled by the normal build. The current suite does not automate full interactive dialogs. It does not prove notification action delivery through the KDE server, full `--send`/Dolphin behavior, the complete compressed receiver transport limits, active-lease shutdown, or Apple-device interoperability. The receive-file containment predicate is tested, while a same-user rename/swap between validation and desktop open remains untested. Refer to [the independent QA review](qa/independent-review.md) for current acceptance gaps. Physical radio tests require explicit authorization; do not use them in routine CI.

The `OwlyController` tests also exercise `--mock` isolation: simulated startup and discovery must not enqueue helper commands, and simulated transfers must not touch the files referenced by their paths.
