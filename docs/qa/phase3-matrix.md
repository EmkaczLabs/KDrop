# Phase 3 acceptance matrix

Updated: 2026-12-08  
Source revision: `19a5f1a` (`Harden outgoing file snapshots`).

This matrix separates user-reported physical results from automated checks performed by the project. Mock mode and CI do not establish AirDrop interoperability. No radio operation was performed during this review.

## Baseline reported by the user

The user reported that the installed production application launched, an iPhone discovered KDrop at least once, and multiple real photos transferred from the iPhone into KDrop. The user also reported inconsistent iPhone discovery of KDrop, no iPhone discovery for outgoing sends, incoming discovery failing after restarting the app, broken Settings back navigation, and KDE notifications that appeared not to work. These are historical user reports; none was rerun on revision `19a5f1a`.

## Application and automated evidence

| Requirement | Evidence at `19a5f1a` | Status |
| --- | --- | --- |
| Settings navigation, Escape/back and duplicate-page handling | QML navigation fixes and regression tests; QML lint passes | Automated pass; interactive Plasma Wayland confirmation pending |
| Tray action routes to Settings | QML routing regression coverage | Automated pass; live tray interaction pending |
| Backend readiness, receiver/discovery lifecycle and sanitized diagnostics | Rust lifecycle and diagnostics implementation/tests; CI passes | Automated pass; radio lifecycle and repeated iPhone discovery pending |
| Incoming offer handling without automatic acceptance | Controller and notification action-router tests | Automated logic pass; real offer/actions pending |
| KDE notification event definitions and delivery wiring | Installed event definitions and isolated D-Bus delivery test | Automated transport test pass; live Plasma rendering/actions pending |
| Outgoing file path safety | Per-transfer private snapshot implementation and Rust regression tests | Automated pass; physical send to iPhone pending |
| CMake build, QML lint, CTest and package install smoke | GitHub CI run `48117868458` on `19a5f1a` | Pass |
| Static security analysis | GitHub CodeQL run `48117868383` on `19a5f1a` | Pass |

## Current machine snapshot

Read-only inspection on 2026-12-08 found Owly `0.5.0`, `owlyd` active, no running KDrop process, no `awdl0` interface while KDrop was stopped, a Plasma notification service owned by `plasmashell`, and an existing UFW rule allowing TCP 8771 on `awdl0` from IPv6 link-local sources. The installed package is still `kdrop-git 0.1.0.r15.ga751ec7-1`, older than the fixes in this matrix; it does not install a KNotification event file. A fresh package built from `cbe2110` includes `com.github.EmkaczLabs.KDrop.notifyrc`. This version/configuration mismatch means the live notification fix has not yet been exercised in the installed application. The app was not started and no radio was acquired during this inspection. This snapshot does not test whether AWDL appears, functions, or is released correctly during a live session.

## Physical acceptance still required

| Check | Result |
| --- | --- |
| Repeated iPhone discovery of KDrop | Pending user test |
| Three consecutive incoming transfers | Pending user test |
| Discovery after stopping/restarting the session | Pending user test |
| Discovery after fully quitting/relaunching KDrop | Pending user test |
| Incoming rejection and acceptance; never auto-accept | Pending user test |
| KDE incoming, completion and failure notification display/actions | Pending Plasma desktop test |
| iPhone discovery from KDrop and a completed outgoing transfer | Pending user test |
| Settings navigation in Plasma Wayland | Pending interactive desktop test |
| Dolphin integration | Pending desktop test |
| Visibility expiry | Controller fake-clock tests pass; live radio expiry pending |
| Radio lease release and normal Wi-Fi restoration | Pending user-coordinated physical test |

Before a physical run, coordinate with the user and warn if the test can interrupt normal Wi-Fi. Do not stop an unrelated radio session or change firewall rules. The existing UFW rule was observed only; it was not modified. Do not publish a stable release until the hardware acceptance items pass.

## Reproduction checks

```sh
cargo fmt --manifest-path backend/kdrop-backend/Cargo.toml -- --check
cargo test --locked --manifest-path backend/kdrop-backend/Cargo.toml
cmake --build /tmp/kdrop-phase3-build -j2
cmake --build /tmp/kdrop-phase3-build --target kdrop_qmllint -j2
ctest --test-dir /tmp/kdrop-phase3-build -E rust-backend-test --output-on-failure
```

See [`HARDWARE.md`](../HARDWARE.md) for the operator checklist and [`independent-review.md`](independent-review.md) for security review details and remaining limits.
