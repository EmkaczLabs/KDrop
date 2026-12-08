# Phase 3 acceptance matrix

Updated: 2026-12-08  
Source revision: `main` (Phase 3 continuation after `065e417`).

This matrix separates physical hardware and Plasma desktop observations from automated checks. Mock mode and CI do not establish AirDrop interoperability.

## Baseline reported previously

The user previously reported that `owly` CLI transferred two PNG files and an earlier installed KDrop build received multiple photos from an iPhone, alongside inconsistent iPhone discovery, no outgoing discovery, incoming discovery failing after restarting KDrop, broken Settings navigation, and non-working KDE notifications.

## Automated evidence

| Requirement | Evidence | Status |
| --- | --- | --- |
| Settings navigation, Escape/back and duplicate-page handling | QML navigation fixes (`SingleColumn`), `qml-navigation-test`, `kdrop_qmllint` | Automated pass |
| Tray action routes to Settings and retryable radio cleanup | `DesktopIntegration`, `SystemTray`, `notification-delivery-test` | Automated pass |
| Backend readiness, receiver/discovery lifecycle and diagnostics | Rust unit tests (`cargo test --locked`: 20 unit + 5 archive security) | Automated pass |
| Incoming offer handling without automatic acceptance | `OwlyController` and `IncomingOfferActionRouter` tests | Automated pass |
| KDE notification event definitions and delivery wiring | `com.github.EmkaczLabs.KDrop.notifyrc` and isolated D-Bus `notification-delivery-test` | Automated pass |
| Outgoing file path safety | Per-transfer private snapshot implementation and Rust regression tests | Automated pass |
| CMake build, QML lint, CTest and package build | 9/9 CTest targets and `makepkg` `check()` pass | Automated pass |

## Physical and Plasma Wayland results (2026-12-08)

Test environment: CachyOS / Arch Linux, KDE Plasma 6 (Wayland), Intel AX210 (`8086:2725`, `iwlwifi`), Owly `0.5.0`, UFW active with rule `[12] 8771/tcp on awdl0 ALLOW IN fe80::/10`.

| Check | Result | Evidence |
| --- | --- | --- |
| Installed package & notification config | Verified physically | `kdrop-git 0.1.0.r22.g546fff2-1` installed `/usr/bin/kdrop`, `/usr/lib/libexec/kdrop-backend`, `/usr/share/knotifications6/com.github.EmkaczLabs.KDrop.notifyrc`, and `/usr/share/kio/servicemenus/kdrop-send.desktop` |
| UFW firewall rule | Verified physically | Existing narrow rule `[12] 8771/tcp on awdl0 ALLOW IN fe80::/10` confirmed present; firewall unmodified |
| Settings navigation (Back, `Esc`, full-width layout, tray Settings) | Verified physically | Fixed `Kirigami.ColumnView.SingleColumn` in `qml/Main.qml`; user confirmed Settings works properly |
| Close-to-tray & StatusNotifierItem registration | Verified physically | Closing window kept `kdrop` running with `StatusNotifierItem` `Active` on D-Bus (Plasma places new `ApplicationStatus` icons in the `^` overflow drawer by default) |
| Dolphin `--send` integration | Verified physically | `kdrop --send <file>` exited `0`, forwarded to the running primary instance, and staged the file without acquiring the radio |
| Radio lease acquisition, cleanup & Wi-Fi restoration | Verified physically | `Start AirDrop` brought `awdl0` up on channel 6; `Stop AirDrop` and `SIGTERM` cleanly released the lease, removed `awdl0`, and restored normal Wi-Fi |
| Incoming discovery & transfers (iPhone -> KDrop) | Unsupported upstream / Failed | Reproduced in both KDrop and `owly 0.5.0` CLI (`owly receive` + `owly browse`): iPhone did not connect to `8771` |
| Outgoing discovery & transfers (KDrop -> iPhone) | Unsupported upstream / Failed | Reproduced in `owly 0.5.0` CLI before and after `sudo systemctl restart owlyd`: `owlyd` saw iPhone peer (`rssi=-39` to `-45`) and mDNS (`b09cfcfdb3e4`, `423d21dc2cda`), but `owly browse` failed with `/Discover failed: timed out`, TCP connect to port `8770` timed out, and `ping -6` over `awdl0` had 100% packet loss (0/5, 0/3). Upstream `owly` `hardware/cards.toml` marks `8086:2725` as `Exclusive untested`. |
| Live Plasma notification popup & Accept/Decline actions | Pending / Blocked | Blocked by inability to establish an incoming AirDrop offer over AWDL; automated isolated D-Bus `notification-delivery-test` passes |
| Discovery after session/app restart | Pending / Blocked | Blocked by the same upstream AWDL unicast data-plane failure on channel 6 |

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
