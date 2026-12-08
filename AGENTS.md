# KDrop contributor instructions

- Keep production AirDrop operations behind a backend interface; UI code must not parse terminal output.
- Do not claim a capability unless the selected Owly version exposes it and KDrop verifies it.
- Never take over, stop or reconfigure a radio session owned by another process without explicit user action.
- Keep mock behavior deterministic and clearly labeled.
- Keep all user-visible strings translatable and use Unicode-safe filesystem handling.
- Run focused checks after code changes and record actual results. Physical radio tests require explicit user authorization.
- Do not commit credentials, private configuration, personal files or hardware addresses.
