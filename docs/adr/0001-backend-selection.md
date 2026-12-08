# ADR 0001: Backend integration boundary

- Status: implemented for Phase 2; physical interoperability and crash/lease acceptance remain pending
- Date: 2026-12-08

## Context

KDrop needs radio diagnostics, lifecycle control, device discovery, interactive receive approval, outgoing sends, progress and cancellation. The workstation has Owly 0.5.0 installed and has already passed a physical iPhone receive check, but the currently running owlyd.service is user-owned state and must not be disrupted during development.

Owly 0.5.0 provides doctor --json, a D-Bus-backed radio up lease, human-readable browse, send, and a terminal-driven receiver (receive --accept auto-accepts all requests). Its owly-airdrop Rust crate exposes structured discovery/request/withdrawn/received/failed events and accept/decline request handles. The CLI does not expose those events or request handles as a stable external IPC API.

Omdrop's MIT-licensed omdrop-core provides a more complete receiver/sender, status --json, peers --json, progress output, and backend hooks for Owly. It is designed to replace the Omarchy plugin's Python/Bash implementation, but it does not publish a stable external event/control socket. Its receiver approval path issues notification actions through the notification service and currently contains Omarchy-specific integration assumptions.

NekoDrop is a GPL-2.0 Windows application and its wireless driver work is platform-specific. It is a UX and feature reference only; no code will be reused.

## Decision

Do not treat any CLI's terminal output as a stable structured event API. Use Owly's public Rust library APIs (radio lease plus owly-airdrop receiver/sender events) behind the version-pinned JSON-lines backend process boundary in `docs/BACKEND.md`. Omdrop remains a source-audited reference; KDrop does not link or redistribute it. Use Owly's structured diagnostics API and expose capability limits instead of inferring support from the UI.

The implementation has automated local IPC, controller and helper checks, but the acceptance items listed in `docs/HARDWARE.md` remain unverified on physical Apple devices and wireless hardware. Do not mark the application stable until authorized hardware acceptance proves native discovery, send/receive integrity, lease cleanup and Wi-Fi restoration. If the crate API cannot be safely wrapped and versioned, contribute a minimal stable IPC contract upstream rather than inventing CLI flags.

## Consequences

- Production transfer operations are implemented behind an Owly adapter; hardware interoperability is not yet verified.
- The C++ UI talks only to a backend abstraction; protocol and radio ownership remain outside QML.
- Owly's radio up must be user initiated and ownership tracked. KDrop must never stop an unowned session.
- Intel AX210 exclusive mode means Wi-Fi is interrupted for an application-owned session. No concurrent Wi-Fi or throughput claim is made.
- MIT redistribution is compatible with KDrop's MIT license, subject to retaining notices. GPL NekoDrop code is not incorporated.
