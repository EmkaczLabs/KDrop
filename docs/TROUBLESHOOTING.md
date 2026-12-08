# Troubleshooting

## KDrop reports that the backend is missing

Install the `kdrop-git` package or rebuild from the repository so the Rust helper is installed beside the application. Check the process output for backend errors, then run `owly doctor --json` separately to inspect the read-only adapter report. A probe does not start or stop the radio.

## Owly reports unsupported hardware or an unavailable adapter

Confirm that the adapter is supported by the installed Owly release and that the kernel driver is loaded. KDrop does not install drivers, change regulatory settings, or modify the firewall. The report may describe channel restrictions imposed by the current regulatory domain.

## Starting AirDrop may disconnect normal Wi-Fi

The AX210 baseline uses Owly's exclusive radio mode on channel 6. KDrop requires explicit confirmation before starting in exclusive or unknown mode. Stop the KDrop-owned session to release its lease and restore normal Wi-Fi. KDrop must not stop an AWDL session owned by another process.

## No Apple devices appear

Confirm that KDrop is active, choose **Find devices**, and allow discovery to finish. Discovery depends on AWDL availability, the adapter and driver, channel/regulatory constraints, and peer visibility. Contacts Only visibility is not available in the current Owly integration; KDrop does not filter peers as authenticated contacts.

If the firewall blocks the documented AWDL transfer path, review the existing UFW rules and interface names with your system administrator. KDrop does not disable UFW or install broad firewall rules. Do not copy a rule from another machine without checking its interface, address scope and current firewall policy.

## An incoming offer was declined or expired

Incoming transfers require an explicit Accept action. The sender may withdraw the offer, or Owly may expire its authorization request before you respond. After the request ends, KDrop ignores stale notification actions.

## A received file cannot be opened from history

KDrop only opens completed incoming files that remain regular files inside the configured receive directory. Symlinks, missing files, paths outside that directory, and stale history paths are rejected. Use the receive folder action to inspect the saved file manually.

## Dolphin does not show “Send with KDrop”

Verify that the `kio` service-menu file is installed at `/usr/share/kio/servicemenus/kdrop-send.desktop`, then restart Dolphin or log out and back in so it reloads service menus. The action stages selected files in KDrop; it never starts the radio or sends automatically.

## Mock mode

Run `kdrop --mock` to exercise simulated discovery and transfer states without using the wireless adapter or transferring file contents. Every peer, offer, transfer and history item in mock mode is labeled as simulated. Mock success is not evidence of physical AirDrop interoperability.

## Collecting diagnostics

Use the read-only diagnostics in KDrop or run `owly doctor --json` in a terminal. Review output before sharing it because it can contain local adapter details. Do not include private configuration, local usernames, device identifiers or received-file names in public bug reports.
