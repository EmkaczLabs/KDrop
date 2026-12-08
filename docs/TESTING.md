# Testing

Automated tests must run without wireless hardware and remain separate from physical interoperability tests. The hardware checklist is in [HARDWARE.md](HARDWARE.md).

Configure and build with `BUILD_TESTING=ON`, then run `ctest --output-on-failure` from the build directory. Current CTest targets are:

- `backend-test`: Owly diagnostics JSON parsing and failure cases.
- `platform-ipc-test`: same-user local IPC framing and URL validation at the `SingleInstance` class boundary.
- `notification-sanitizer-test`: control, bidi and length handling for notification text.
- `owly-controller-test`: settings persistence/privacy, visibility choices, history persistence/bounds/open-request gating, controller state/event handling, and helper-exit cleanup.
- `rust-backend-test`: backend parser, path selection, identity-directory protections, exact transfer-ID serialization, and helper unit cases.

The QML cache is compiled by the normal build. The current suite does not automate QML visibility countdown expiry or full interactive dialogs. It also does not prove main-window file-opening containment, notification action delivery, full `--send`/Dolphin behavior, hostile archive extraction behavior, active-lease shutdown, or Apple-device interoperability. Refer to [the independent QA review](qa/independent-review.md) for current acceptance gaps. Physical radio tests require explicit authorization; do not use them in routine CI.

The `OwlyController` tests also exercise `--mock` isolation: simulated startup and discovery must not enqueue helper commands, and simulated transfers must not touch the files referenced by their paths.
