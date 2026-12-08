# Hardware compatibility and acceptance

## Known baseline

The development machine uses an Intel AX210 (8086:2725, subsystem 8086:0020) with iwlwifi. The upstream Owly diagnostic identifies exclusive mode on channel 6. This interrupts normal Wi-Fi while an Owly-owned radio lease is active. The diagnostic reports 44 as no-ir and 149 as usable, but Owly selects channel 6 for Intel because tested Intel cards have not held an AWDL ad-hoc cell on 5 GHz.

A user-provided baseline confirms iPhone discovery and two received PNG files using Owly 0.5.0. This does not verify KDrop.

## KDrop acceptance checklist

- [ ] Hardware detection and diagnostic explanation
- [ ] User initiated radio startup and clear exclusive-mode warning
- [ ] Native iPhone discovery of KDrop
- [ ] Incoming offer details and KDE Accept/Decline actions
- [ ] Multiple-file receipt and SHA-256 integrity
- [ ] Native Apple device discovery for outgoing transfers
- [ ] Outgoing file transfer, progress and cancellation where supported
- [ ] Visibility expiry
- [ ] Dolphin send action
- [ ] Radio release and Wi-Fi restoration
- [ ] Backend crash recovery and app restart

No KDrop hardware results have been recorded. Radio tests require explicit user authorization and must not interrupt an existing Owly session.
