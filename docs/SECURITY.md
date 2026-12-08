# Security notes

## Process and privilege boundaries

The Qt application starts the bundled `kdrop-backend` helper with a direct
`QProcess` argument vector and exchanges bounded JSON-lines messages. It does
not invoke a shell or parse terminal output. The helper connects to the system
D-Bus Owly API and uses only the lease it acquired for the current session.
It does not use detached/root-only acquisition, alter another owner's lease,
or take control of a radio during startup, diagnostics, or mock mode. The
helper releases its lease on explicit stop and on setup failures after
acquisition. Owly releases a lease when the D-Bus owner disappears.

The receiver uses the public archive extraction rules from pinned Owly
0.5.0. These reject traversal and absolute paths, invalid path components,
symlinks, hard links and special files. Uploads are staged under the selected
destination, limited to 8 GiB compressed and expanded, 4096 entries and eight
connections, and committed without overwriting existing names on Linux.
Incoming file requests require a user accept action and expire after Owly's
15-second request timeout. URLs are never opened automatically.

The helper opens each selected outgoing path with `O_NOFOLLOW` and
`O_NONBLOCK`, then verifies the opened descriptor is a regular file. It copies
the descriptor's bytes to a per-transfer temporary directory with `0700`
permissions and `0600` files, preserving the original UTF-8 basename. This
pins the source object against a later rename or symlink replacement before
Owly's path-based sender opens the snapshot. KDrop aborts when size, inode, or
modification/change timestamps differ across the snapshot, and enforces the
upstream per-file archive limit plus an 8 GiB total limit. The snapshot is
removed when the transfer ends or is cancelled. The file picker supplies paths
rather than descriptors, so a path can already refer to a replacement by the
time the helper's snapshot worker opens it. Cancellation is checked between
64 KiB reads and removes any partial snapshot. Also, no filesystem snapshot mechanism can
make a concurrently written file byte-atomic; metadata checks detect ordinary
changes during copying but cannot guarantee consistency against every
same-user writer.

## Settings and metadata

On Unix, the controller verifies the QSettings directory and file are
same-owner, rejects symlinks and tightens permissions to `0700` and `0600`
before reads and after writes. Settings errors are surfaced while keeping the
current in-memory values. Transfer history is bounded by the selected
retention (1–100) and by a 512 KiB serialized size cap; each device name,
filename, path, error string and file count is bounded before persistence.
Mock mode neither reads nor writes settings and marks simulated history.

The receiver's TLS identity is stored under the user's XDG data directory in
a same-owner, non-symlink directory tightened to `0700` on Unix. The
identity-directory setup rejects an unsafe owner or non-directory target.

## Remaining upstream limitation

Owly 0.5.0's public receiver event does not provide enough information to
remove top-level items already moved if a later item fails during finalization.
The staging implementation deletes uncommitted content but cannot roll back
those earlier moves. A failure at that exact point may leave a partial item in
the receive destination. KDrop cannot safely repair this without an upstream
API change or maintaining a fork.

## Verification scope

Rust helper unit tests and Qt controller tests use local files, injected clocks
or mocks. They do not probe, acquire, start, stop, or reconfigure wireless
hardware. Radio behavior and cross-device interoperability remain unverified
until explicitly authorized hardware testing.
