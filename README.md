# KDrop

KDrop is a native KDE Plasma application for exchanging files with Apple devices through the AirDrop protocol, powered by [Owly](https://github.com/t4t5/owly).

> Early development: KDrop is not yet a complete or supported file transfer application. See [the implementation status](docs/ARCHITECTURE.md).

KDrop is an independent open-source project. It is not affiliated with Apple or KDE, and is not certified or endorsed by either.

## Project goals

- Native Qt 6 and KDE Plasma 6 experience.
- Owly-backed discovery and transfer, with truthful reporting of backend capabilities.
- Safe incoming transfer authorization and configurable destinations.
- A deterministic mock backend for development.

Concurrent Wi-Fi operation depends on the wireless hardware, driver, regulatory domain and Owly's radio mode. KDrop will not claim support without verification.

## Development

The initial scaffold uses CMake, C++20, Qt 6 and Kirigami. Build instructions and supported dependency versions will be documented as implementation lands.

## License

MIT; see [LICENSE](LICENSE).
