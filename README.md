# KDrop

KDrop is a native KDE Plasma application for exchanging files with Apple devices through the AirDrop protocol, powered by [Owly](https://github.com/t4t5/owly).

> **Development status:** Phase 3 verified real incoming and outgoing AirDrop transfers, KDE notifications, Dolphin integration, and radio cleanup with an iPhone on Intel AX210 (`owly 0.5.0`, exclusive mode channel 6). Phase 4 redesigned the native KDE Plasma 6 UI and dedicated `--send` window. Test only with devices and files you control, and review the exclusive-mode warning before starting a session.

KDrop is an independent open-source project. It is not affiliated with Apple or KDE, and is not certified or endorsed by either.

## What KDrop aims to do

- Provide an installable Qt 6 and Kirigami application for KDE Plasma 6.
- Use Owly for Linux AWDL radio support and a maintainable AirDrop protocol backend.
- Require explicit approval for every incoming transfer.
- Provide outgoing transfers, truthful progress, a configurable destination and local history.
- Offer deterministic mock behavior for development without radio hardware.

## Current functionality

The app can display Owly's read-only hardware report, request a user-confirmed radio session, discover nearby AirDrop peers, send selected files, and present incoming offers for explicit approval. The `--send` entry point stages selected files until the user chooses a peer. It provides a system-tray menu, one-instance activation, KDE notifications with incoming-offer actions, and a Dolphin “Send with KDrop” action. Receive folder, visibility duration, device name, notification, tray, autostart and history-retention preferences are configurable. Mock mode provides deterministic simulated devices, offers, and transfer states; it never acquires the radio or sends or receives file contents. BLE-assisted receiver wake, Contacts Only authorization, and receive progress are unsupported by the pinned Owly API. Send progress counts compressed archive bytes as reported by Owly.

This differs from LocalSend: KDrop aims to appear in Apple's native AirDrop interface and speak Apple's AirDrop protocol over AWDL. LocalSend requires its application on both devices and uses its own protocol. KDrop does not implement LocalSend.

## Platforms and hardware

The target is Linux with KDE Plasma 6, Qt 6, KDE Frameworks 6, Kirigami and Owly. Arch Linux is the initial packaging target. Hardware support is determined by the Owly radio backend and the wireless chipset, driver, regulatory domain and channel. Concurrent Wi-Fi support is backend- and hardware-dependent and is not claimed here.

The development machine's Intel AX210 works with Owly in exclusive mode on channel 6; that mode interrupts ordinary Wi-Fi while its radio lease is held. A prior iPhone receive test used Owly directly. Neither result verifies KDrop interoperability. See [hardware notes](docs/HARDWARE.md).

## Build

Install CMake 3.24+, a C++20 compiler, Rust 1.88+ with Cargo, Qt 6.6+, ECM 6, KDE Frameworks 6 and Kirigami 6, then run:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

Build requirements and limitations are in [docs/BUILDING.md](docs/BUILDING.md). See [docs/INSTALLATION.md](docs/INSTALLATION.md) for the development Arch package.

## Mock mode

    ./build/kdrop --mock

Mock mode simulates startup confirmation, discovery, incoming authorization, outgoing transfer progress, cancellation, and history. All simulated activity is labeled; no physical radio, network, or transfer file access occurs.

## Security

KDrop has not completed physical interoperability testing and should not be used for sensitive transfers. Incoming offers require user approval, received files are not opened automatically, and desktop open actions validate the selected path against the configured receive directory. Read [Security Policy](SECURITY.md) and [security notes](docs/SECURITY.md).

## Development and contribution

Read [CONTRIBUTING.md](CONTRIBUTING.md), [architecture](docs/ARCHITECTURE.md), and the [backend audit](docs/BACKEND.md). The backend decision is provisional in [ADR 0001](docs/adr/0001-backend-selection.md). Report bugs and feature requests through the GitHub issue templates. Hardware reports should identify the backend version and clearly separate physical results from mock output.

## Screenshots

These are captures of the running application in deterministic mock mode. They show the current KDE light and dark appearance, not radio discovery or physical transfers.

| AirDrop window (mock mode) | Dedicated Dolphin send window (mock mode) |
|---|---|
| ![KDrop AirDrop window in labeled mock mode](docs/screenshots/kdrop-mock-light.png) | ![KDrop dedicated send window in labeled mock mode](docs/screenshots/kdrop-mock-send.png) |

## Upstream acknowledgments

KDrop builds on the work of [Owly](https://github.com/t4t5/owly) and evaluates [Omdrop](https://github.com/netmojo-systems/omdrop-plugin) as a backend reference. [NekoDrop](https://github.com/zheznanohana/nekodrop) is studied only as a Windows user-experience reference. See the backend ADR for licensing and integration details.
