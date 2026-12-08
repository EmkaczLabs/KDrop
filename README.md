# KDrop

KDrop is a native KDE Plasma application for exchanging files with Apple devices through the AirDrop protocol, powered by [Owly](https://github.com/t4t5/owly).

> **Early development — not ready for file transfers.** This repository currently contains a native Kirigami window and read-only Owly diagnostics. Receive, send, radio lifecycle, tray integration and history are not implemented. Do not rely on KDrop to receive files.

KDrop is an independent open-source project. It is not affiliated with Apple or KDE, and is not certified or endorsed by either.

## What KDrop aims to do

- Provide an installable Qt 6 and Kirigami application for KDE Plasma 6.
- Use Owly for Linux AWDL radio support and a maintainable AirDrop protocol backend.
- Require explicit approval for every incoming transfer.
- Provide outgoing transfers, truthful progress, a configurable destination and local history.
- Offer deterministic mock behavior for development without radio hardware.

This differs from LocalSend: KDrop aims to appear in Apple's native AirDrop interface and speak Apple's AirDrop protocol over AWDL. LocalSend requires its application on both devices and uses its own protocol. KDrop does not implement LocalSend.

## Platforms and hardware

The target is Linux with KDE Plasma 6, Qt 6, KDE Frameworks 6, Kirigami and Owly. Arch Linux is the initial packaging target. Hardware support is determined by the Owly radio backend and the wireless chipset, driver, regulatory domain and channel. Concurrent Wi-Fi support is backend- and hardware-dependent and is not claimed here.

The development machine's Intel AX210 works with Owly in exclusive mode on channel 6; that mode interrupts ordinary Wi-Fi while its radio lease is held. A prior iPhone receive test used Owly directly. Neither result verifies KDrop interoperability. See [hardware notes](docs/HARDWARE.md).

## Build

Install CMake 3.24+, a C++20 compiler, Qt 6.6+, ECM 6, KDE Frameworks 6 and Kirigami 6, then run:

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

Build requirements and limitations are in [docs/BUILDING.md](docs/BUILDING.md). There is no supported installation package yet; see [docs/INSTALLATION.md](docs/INSTALLATION.md).

## Mock mode

    ./build/kdrop --mock

Mock mode currently supplies deterministic diagnostic data only. It does not simulate completed discovery or file transfers.

## Security

KDrop is not yet a functional receiver. Never use early development builds for sensitive transfers. When implemented, incoming offers will require user approval and files will not be opened automatically. Read [Security Policy](SECURITY.md) and [security notes](docs/SECURITY.md).

## Development and contribution

Read [CONTRIBUTING.md](CONTRIBUTING.md), [architecture](docs/ARCHITECTURE.md), and the [backend audit](docs/BACKEND.md). The backend decision is provisional in [ADR 0001](docs/adr/0001-backend-selection.md). Report bugs and feature requests through the GitHub issue templates. Hardware reports should identify the backend version and clearly separate physical results from mock output.

## Screenshots

No application screenshots are published yet. Current visuals are not represented as implemented features.

## Upstream acknowledgments

KDrop builds on the work of [Owly](https://github.com/t4t5/owly) and evaluates [Omdrop](https://github.com/netmojo-systems/omdrop-plugin) as a backend reference. [NekoDrop](https://github.com/zheznanohana/nekodrop) is studied only as a Windows user-experience reference. See the backend ADR for licensing and integration details.
