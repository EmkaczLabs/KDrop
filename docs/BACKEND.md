# Backend integration

## Audit snapshot

The installed Owly is 0.5.0 (MIT). owly doctor --json returns hardware status, driver/device IDs, radio mode, channel availability, issues and missing requirements. On the verified development machine it reports an Intel AX210 (iwlwifi, exclusive, channel 6) and warns that 5 GHz channels are unavailable for initiation and channel 6 has limited AirDrop airtime.

owly radio up acquires an owlyd lease until interrupted. owly radio peers reads current AWDL peers. owly browse prints receivers to stdout. owly send sends files and prints progress to stderr. owly receive displays a terminal prompt; --accept accepts every offer and is unsafe as a desktop default. There is no stable CLI contract for interactive transfer events, progress, or per-request accept/decline.

Omdrop omdrop-core 0.1.20 is MIT-licensed, supports the Owly backend hook contract, and offers status --json, peers --json, and sender progress output. It does not expose a documented public IPC service for incoming request details and per-transfer control; its upstream receiver integrates notifications directly.

NekoDrop is GPL-2.0 and Windows-specific; it is not included or linked.

## Planned adapter

See ADR 0001. The UI will be isolated from a version-pinned backend adapter. The current scaffold does not yet implement this boundary.

## Local baseline

The development machine's diagnostic reports device 8086:2725, driver iwlwifi, exclusive mode on channel 6. A prior user-recorded test established a native iPhone receive through Owly. That is an upstream baseline only; KDrop has not been hardware-tested.
