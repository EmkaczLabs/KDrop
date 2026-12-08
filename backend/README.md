# KDrop Owly backend helper

This standalone Rust helper uses Owly's public library APIs. It does not wrap terminal text and does not start automatically. The C++/Qt application starts this child process and exchanges versioned JSON Lines messages over stdin/stdout. See [the adapter contract](../docs/backend-contract.md).

## Build and run

Requirements: Rust 1.88+, Cargo, system D-Bus development/runtime support, Owly 0.5.0 / `owlyd.service`, and the project's native Qt/KDE dependencies for the GUI.

    cargo build --manifest-path backend/kdrop-backend/Cargo.toml --release
    cargo test --manifest-path backend/kdrop-backend/Cargo.toml

To inspect the protocol without touching wireless hardware, pipe only local `status` or validation commands into the helper:

    printf '{"command":"status","request_id":"smoke"}\\n' | backend/kdrop-backend/target/release/kdrop-backend

The process sends a `backend.ready` event first. It sends `radio.acquire` only after a `start` command. A probe command is read-only. Exclusive and unknown Owly modes require a second `start` command with `confirm_exclusive: true`. `stop` releases only the lease held by this helper. If another process already owns the radio, Owly rejects the new lease; KDrop never kills or adopts that session.

## Upstream pin and license

Owly is consumed at commit `9d4b0fe23ba0625922eb500115093a0d738da749` (tag/version 0.5.0). The upstream workspace declares MIT. The separate Omdrop core audited for comparison is also MIT; it is not a dependency. NekoDrop is GPL-2.0 and Windows-specific; no code is reused.

The helper crate is MIT-licensed. Its dependencies and source notices remain separate from KDrop's Qt/C++ target.
