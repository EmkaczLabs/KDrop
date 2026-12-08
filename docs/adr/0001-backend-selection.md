# ADR 0001: Backend integration boundary

- Status: provisional, pending a proof-of-concept and KDE notification/authorization validation
- Date: 2026-12-08

## Context

KDrop needs radio diagnostics, lifecycle control, device discovery, interactive receive approval, outgoing sends, progress and cancellation. The workstation has Owly 0.5.0 installed and has already passed a physical iPhone receive check, but the currently running owlyd.service is user-owned state and must not be disrupted during development.

Owly 0.5.0 provides doctor --json, a D-Bus-backed radio up lease, human-readable browse, send, and a terminal-driven receiver (receive --accept auto-accepts all requests). Its owly-airdrop Rust crate exposes structured discovery/request/withdrawn/received/failed events and accept/decline request handles. The CLI does not expose those events or request handles as a stable external IPC API.

Omdrop's MIT-licensed omdrop-core provides a more complete receiver/sender, status --json, peers --json, progress output, and backend hooks for Owly. It is designed to replace the Omarchy plugin's Python/Bash implementation, but it does not publish a stable external event/control socket. Its receiver approval path issues notification actions through the notification service and currently contains Omarchy-specific integration assumptions.

NekoDrop is a GPL-2.0 Windows application and its wireless driver work is platform-specific. It is a UX and feature reference only; no code will be reused.

## Decision

Do not treat any CLI's terminal output as a stable structured event API. Prototype an adapter using Owly's public Rust library APIs (radio lease plus owly-airdrop receiver/sender events) behind a narrow, version-pinned backend process boundary. Keep an Omdrop-core adapter as a fallback candidate if its standalone distribution and non-Omarchy notification integration are demonstrated. Use owly doctor --json for diagnostics, since it is an explicit structured interface.

Before the adapter is considered production-ready, prove interactive accept/decline, sender cancellation, upload progress, multi-file integrity, radio ownership cleanup and crash recovery without interfering with an existing Owly lease. If the crate API cannot be safely wrapped and versioned, contribute a minimal stable IPC contract upstream rather than inventing CLI flags.

## Consequences

- The current application scaffold claims no production transfer capability.
- The C++ UI talks only to a backend abstraction; protocol and radio ownership remain outside QML.
- Owly's radio up must be user initiated and ownership tracked. KDrop must never stop an unowned session.
- Intel AX210 exclusive mode means Wi-Fi is interrupted for an application-owned session. No concurrent Wi-Fi or throughput claim is made.
- MIT redistribution is compatible with KDrop's MIT license, subject to retaining notices. GPL NekoDrop code is not incorporated.
