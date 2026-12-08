# Phase 3 acceptance matrix

Updated: 2026-12-08  
Source revision: `main` (Phase 3 continuation & hardware acceptance).

This matrix separates physical hardware and Plasma desktop observations from automated checks. Mock mode and CI do not establish AirDrop interoperability.

## Automated evidence

| Requirement | Evidence | Status |
| --- | --- | --- |
| Settings navigation, Escape/back and duplicate-page handling | QML navigation fixes (`SingleColumn`), `qml-navigation-test`, `kdrop_qmllint` | Automated pass |
| File dialog URL decoding (`localPathFromUrl`) | `qml-navigation-test` (`test_localPathFromUrlDecodesFileUrls`) | Automated pass |
| Tray action routes to Settings and retryable radio cleanup | `DesktopIntegration`, `SystemTray`, `notification-delivery-test` | Automated pass |
| Backend readiness, receiver/discovery lifecycle and diagnostics | Rust unit tests (`cargo test --locked`: 20 unit + 5 archive security) | Automated pass |
| Incoming offer handling without automatic acceptance | `OwlyController` and `IncomingOfferActionRouter` tests | Automated pass |
| KDE notification event definitions and delivery wiring | `com.github.EmkaczLabs.KDrop.notifyrc` and isolated D-Bus `notification-delivery-test` | Automated pass |
| Outgoing file path safety | Per-transfer private snapshot implementation and Rust regression tests | Automated pass |
| CMake build, QML lint, CTest and package build | 9/9 CTest targets and `makepkg` `check()` pass | Automated pass |

## Physical and Plasma Wayland results (2026-12-08)

Test environment: CachyOS / Arch Linux, KDE Plasma 6 (Wayland), Intel AX210 (`8086:2725`, `iwlwifi`, exclusive mode channel 6), Owly `0.5.0`, UFW active with rule `[12] 8771/tcp on awdl0 ALLOW IN fe80::/10`.

Note: Prior to rebooting the iPhone, AWDL unicast IPv6/TCP on channel 6 timed out in both KDrop and `owly 0.5.0` CLI (`owly browse` `/Discover failed: timed out`, `ping -6` 100% loss), even after restarting `owlyd`. Rebooting the iPhone restored AWDL unicast connectivity.

| Check | Result | Evidence |
| --- | --- | --- |
| Installed package & notification config | Verified physically | `kdrop-git 0.1.0.r23.gdbf84b4-1` installed `/usr/bin/kdrop`, `/usr/lib/libexec/kdrop-backend`, `/usr/share/knotifications6/com.github.EmkaczLabs.KDrop.notifyrc`, and `/usr/share/kio/servicemenus/kdrop-send.desktop` |
| UFW firewall rule | Verified physically | Existing narrow rule `[12] 8771/tcp on awdl0 ALLOW IN fe80::/10` confirmed present; firewall unmodified |
| Incoming discovery & transfers (iPhone -> KDrop) | Verified physically | After iPhone reboot with Everyone for 10 Minutes active, iPhone discovered KDrop and incoming file receipt succeeded |
| Native KDE notifications | Verified physically | User confirmed KDE notifications appeared and worked during incoming transfers |
| Outgoing iPhone discovery & transfer (Dolphin `Send with KDrop`) | Verified physically | KDrop discovered iPhone (`emkacz`), Dolphin `Send with KDrop` staged the file, and outgoing transfer succeeded |
| Outgoing in-app `Choose files` picker | Fixed; pending physical retest | `fileDialog.onAccepted` in `qml/Main.qml` called non-existent `url.toLocalFile()`; fixed to use `root.localPathFromUrl(url)` and covered by `qml-navigation-test` |
| Settings navigation (Back, `Esc`, full-width layout, tray Settings) | Verified physically | Fixed `Kirigami.ColumnView.SingleColumn` in `qml/Main.qml`; user confirmed Settings works properly |
| Close-to-tray & StatusNotifierItem registration | Verified physically | Closing window kept `kdrop` running with `StatusNotifierItem` `Active` on D-Bus (Plasma places new `ApplicationStatus` icons in the `^` overflow drawer by default) |
| Radio lease acquisition, cleanup & Wi-Fi restoration | Verified physically | `Start AirDrop` brought `awdl0` up on channel 6; `Stop AirDrop` and `SIGTERM` cleanly released the lease, removed `awdl0`, and restored normal Wi-Fi |
| Behavior after iPhone 10-minute timer expires | Expected upstream limit | When iOS reverts "Everyone for 10 Minutes" to "Contacts Only", iPhone stops responding/discovering (Contacts Only is unsupported by Owly 0.5.0) |
| Discovery after session/app restart & consecutive multi-file runs | Pending explicit retest | Not separately re-verified after iPhone reboot |

## Reproduction checks

```sh
cargo fmt --manifest-path backend/kdrop-backend/Cargo.toml -- --check
cargo test --locked --manifest-path backend/kdrop-backend/Cargo.toml
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON
cmake --build build -j4
cmake --build build --target kdrop_qmllint -j4
ctest --test-dir build --output-on-failure
```

See [`HARDWARE.md`](../HARDWARE.md) for the operator checklist and [`independent-review.md`](independent-review.md) for security review details.
