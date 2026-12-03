# Nova Update & Recovery (`nova-updater`)

Safety-first software update inspection, package signature trust, Btrfs snapshot layout detection, and recovery planning for Nova OS.

## Architecture

1. **Rust Backend (`system/nova-updater` / `nova-updaterd`)**
   - Queries `dnf5` structured `--json` interfaces (`repo info`, `check-upgrade`, `advisory list`, `history list`) and `rpm`/`rpmkeys` OpenPGP trust databases cleanly without modifying repository configuration or keys.
   - Inspects `findmnt`, `/proc/cmdline`, `btrfs` subvolume layouts, `snapper` presence, bootloader entries, and enforces safe snapshot retention rules (protecting active booted root, pinned snapshots, user data `@home`, and the sole working snapshot).
2. **Qt6/D-Bus Service (`org.novaos.Updater1` at `/org/novaos/Updater`)**
   - Backed by `nova-updater-daemon` and `UpdaterService` with OS `flock(2)` private runtime locking (`PrivateRuntimeLock`), bounded worker IPC, live `org.rpm.dnf.v0` detection, and Polkit authorization via `nova::appkit::PolkitHelper`.
   - Never disables GPG checks, never auto-trusts unknown keys, and never writes bootloader/partition changes in this milestone.
3. **Unprivileged GUI (`nova-updater`)**
   - Communicates exclusively over session D-Bus via async `QDBusInterface::asyncCall` with disconnect/reconnect recovery.
