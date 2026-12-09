# Testing

Automated tests must run without wireless hardware and remain separate from physical interoperability tests. The hardware checklist is in [HARDWARE.md](HARDWARE.md).

Configure and build with `BUILD_TESTING=ON`, then run `ctest --output-on-failure` from the build directory. Current CTest targets are:

- `backend-test`: Owly diagnostics JSON parsing and failure cases.
- `platform-ipc-test`: same-user local IPC framing and URL validation at the `SingleInstance` class boundary, including malformed JSON, trailing bytes, and oversized-frame rejection.
- `notification-sanitizer-test`: control, bidi and length handling for notification text, plus the incoming action router's one-shot, stale, dismissed and disabled paths.
- `notification-delivery-test`: KNotifications uses the packaged event definitions to send incoming offer, completion and failure popups to an isolated D-Bus service. The service invokes Accept, Decline and Open actions and checks that disabled and stale offers cannot authorize transfers.
- `autostart-test`: atomic managed-entry creation/removal, private file permissions, preservation of an unmanaged user entry, symlink refusal, and bounded existing-entry reads.
- `received-file-opener-test`: canonical receive-directory containment for regular files, including nested paths, outside/missing paths, symlink files, and invalid destinations.
- `owly-controller-test`: settings persistence/privacy and Phase 2 preference validation/reset, fake-clock visibility countdown/expiry, history persistence/bounds/open-request gating, controller state/event handling, and helper-exit cleanup.
- `rust-backend-test`: backend parser, secure outgoing-file snapshots (rename replacement, Unicode names, symlinks, special files, hardlinks, limits and cleanup), identity-directory protections, exact transfer-ID serialization, helper unit cases, and real gzip/CPIO fixtures fed through the pinned Owly extraction and staging APIs.
- `i18n-catalog-test`: validates `po/kdrop.pot`, `po/en.po`, and `po/pl.po` for key parity, zero fuzzy/untranslated/obsolete entries, English `msgstr == msgid` identity, and placeholder multiset parity (`%1..%99`, `%L1..%L99`, `%n`). Always update catalogs with `msgmerge --no-fuzzy-matching`.
- `runtime-warnings-test`: launches `kdrop --mock` under `dbus-run-session` (`QT_QPA_PLATFORM=offscreen`) in both `C` and `pl_PL.UTF-8` locales and fails on `QString::arg: Argument missing`, `Created graphical object was not placed in the graphics scene`, `ReferenceError`, or `TypeError`.

The QML cache is compiled by the normal build. The current suite does not automate full interactive dialogs. Popup rendering and action activation in Plasma itself still require desktop acceptance, including when KDrop is hidden. Full `--send`/Dolphin behavior, the complete compressed receiver transport limits, active-lease shutdown, and Apple-device interoperability also require acceptance. The receive-file containment predicate is tested, while a same-user rename/swap between validation and desktop open remains untested. Refer to the [Phase 3 acceptance matrix](qa/phase3-matrix.md) and [independent QA review](qa/independent-review.md) for current evidence and gaps. Physical radio tests require explicit authorization; do not use them in routine CI.

The `OwlyController` tests also exercise `--mock` isolation: simulated startup and discovery must not enqueue helper commands, and simulated transfers must not touch the files referenced by their paths.
