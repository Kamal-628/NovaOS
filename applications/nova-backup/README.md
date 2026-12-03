# Nova Backup (`nova-backup`)

Time Machine-inspired personal-data backup and restore system for Nova OS.

## Architecture

1. **Rust Backup Engine (`system/nova-backup` / `nova-backupd`)**
   - Full & incremental content-addressed backups with atomic `.staging-<id>` commits and interrupted backup detection/recovery.
   - Streaming `SHA-256` hashing and `OpenSSL libcrypto` `AES-256-GCM` AEAD chunked encryption (`PBKDF2-HMAC-SHA256` 600,000 iterations, CSPRNG nonces/salts, per-chunk AAD binding, and authenticated `manifest.enc`).
   - Safe symlink scope containment, destination discovery (`lsblk`, `findmnt`, `gio mount -l`), retention safety (never deletes the sole valid backup), and conflict-aware restore verification.
2. **Qt6/D-Bus Service (`org.novaos.Backup1` at `/org/novaos/Backup`)**
   - Backed by `nova-backup-daemon` and `BackupService` with OS `flock(2)` private runtime locking (`PrivateRuntimeLock`), bounded IPC, `PolkitHelper` gating for privileged targets/schedules, `NovaNotificationClient` alerts, and zero secret logging.
3. **Unprivileged QML UI (`nova-backup`)**
   - Communicates exclusively over session D-Bus via async calls.
