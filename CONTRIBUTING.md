# Contributing

KDrop is early development software. Small, reviewable contributions are welcome.

## Before opening a pull request

- Read AGENTS.md and docs/ARCHITECTURE.md.
- Keep hardware and transfer operations behind the backend boundary.
- Do not claim unverified hardware support or progress.
- Keep user-visible strings translatable and preserve Unicode filenames.
- Run a clean CMake build and CTest suite, and include the actual results.
- Never include credentials, private configuration, personal files or identifiable hardware addresses.

Physical radio tests require explicit authorization and must not interrupt another Owly session. Report the exact device and backend versions, test steps, file hashes where relevant, and any Wi-Fi interruption.
