# Hardware compatibility and acceptance

## Known baseline

The development machine uses an Intel AX210 (8086:2725, subsystem 8086:0020) with iwlwifi. The upstream Owly diagnostic identifies exclusive mode on channel 6. This interrupts normal Wi-Fi while an Owly-owned radio lease is active. The diagnostic reports 44 as no-ir and 149 as usable, but Owly selects channel 6 for Intel because tested Intel cards have not held an AWDL ad-hoc cell on 5 GHz.

A user-provided baseline confirms iPhone discovery and two received PNG files using Owly 0.5.0. This does not verify KDrop.

## Development machine acceptance procedure

This procedure is prepared for the development machine: CachyOS, KDE Plasma 6 on Wayland, Intel AX210 PCI ID `8086:2725`, Owly 0.5.0 and UFW. **It has not been run against KDrop.** Run it only after implementation and automated security checks pass, and only after the user explicitly authorizes control of the wireless adapter. Do not begin if another Owly/AWDL process owns a session.

1. Build the current package from the checked-out, verified commit:

       cd ~/Projects/KDrop/packaging
       makepkg -si

   Record `git rev-parse HEAD`, `kdrop --version` if available, `owly --version`, kernel version and adapter/driver details. Confirm the application is running as the regular desktop user, not root.
2. Before starting KDrop, inspect the existing network and firewall state without changing it. Check the current Wi-Fi connection and `sudo ufw status verbose`. Do not disable UFW or add a broad rule. Confirm no existing Owly session is active; if ownership is uncertain, stop and resolve it before proceeding.
3. Launch `kdrop` from the Plasma session. In diagnostics, confirm the expected AX210 and review Owly's radio mode. Verify the app is not yet visible and no session was acquired automatically.
4. Choose **Start AirDrop**. Confirm that KDrop asks before an exclusive or unknown mode. Cancel once to verify no radio transition occurs, then start again and explicitly approve the exclusive session only if its Wi-Fi impact is acceptable.
5. From a native iPhone or Mac AirDrop picker, find KDrop. Send one known local test file and then a small multi-file set. First decline an incoming offer; verify no files are created. Send again and accept through the in-app dialog, then repeat using the KDE notification action. Compare SHA-256 digests of the received files against the sender's originals.
6. With KDrop visible, test an incoming request timeout and sender cancellation. Start another receive, cancel it where the backend exposes cancellation, and verify partial files are handled safely. Check completed and failed transfer history and ensure opening a history item only opens a completed file inside the selected receive directory after an explicit click.
7. Test outgoing transfer of one file and multiple files to a native Apple device. Test cancellation if Owly exposes it. Verify recipient names, completion/failure messages and received-file hashes. Test Dolphin **Send with KDrop** for filenames containing spaces and Unicode; verify it stages the files without starting the radio or sending automatically.
8. Test timed visibility at a short duration if the UI offers one, including with the main window minimized. If practical, suspend/resume during a timed session and verify expiry on resume. Confirm expiry stops only KDrop's own session. Do not test this by changing the system clock.
9. Stop KDrop's session. Verify normal Wi-Fi connectivity returns. Restart KDrop and confirm visibility is off unless the user explicitly configured another startup behavior. Check that unrelated Owly sessions and firewall rules were not changed.
10. Save the app/backend versions, timestamps, screen captures, transfer sizes and SHA-256 results. Redact usernames, device identifiers, private paths and unrelated network details before publishing a report.

If the UI cannot perform a checklist action, record it as unverified or unsupported; do not substitute `--mock` results. Do not automatically open files or URLs received during this test.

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
