# Nova OS — Feature Matrix

> **Current Status Policy:** Nova OS is in active **Phase 2–4 development (`In development`)**. Core Wayland shell/compositor (`nova-shell`), `Nova.DesignSystem`, `Nova.AppKit`, `nova-settings` (15 real-backend panes), `nova-finder`, `nova-terminal`, and `nova-preview` compile and pass offscreen/PTY/Wayland tests; unbuilt apps/services remain `Planned`. Status values follow the four official classifications: `Planned`, `In development`, `Implemented`, `Platform dependent`.

## Classification Legend

- **Status:**
  - `Planned`: Specified in architecture; implementation has not started.
  - `In development`: Source code created and under active development/verification.
  - `Implemented`: Code compiled and verified against phase exit criteria (none yet).
  - `Platform dependent`: Behavior depends on physical hardware, firmware, or external services (noted alongside status).
- **Dependency Scope:**
  - `Independent`: Fully buildable and testable in software/VM CI.
  - `Hardware Dependent`: Requires physical laptop/desktop peripherals (TPM2, multi-touch trackpad, external displays, GPU).
  - `External Service / Protocol`: Requires remote servers, peer devices, CDN mirrors, or upstream ecosystems.

---

## Master Feature Matrix (All 34 Core Scope Items)

| # | Feature | Component(s) | Status | Dependency Scope | Target Phase | Notes & Platform Dependencies |
|---|---|---|---|---|---|---|
| 1 | Custom Nova desktop shell | `nova-shell`, `Nova.DesignSystem`, `NovaKWinBridge` | In development | Independent | Phase 2 / 3 | Embedded `QtWaylandCompositor` + `XdgShell` + `ServerSideDecoration` + crash recovery implemented; KWin layer-shell session pending `layer-shell-qt`/`kwin-wayland`. |
| 2 | Global menu bar | `nova-shell`, `AppMenuProtocol` | In development | Independent | Phase 2 / 3 | Window/Space menus, system indicators, and `org_kde_kwin_appmenu_manager` Wayland global implemented; full `DBusMenu` tree ingestion planned. |
| 3 | Animated Dock | `nova-dock` (`Nova.Dock`) | In development | Independent | Phase 2 | Proximity-aware magnification, SVG icons, active focus pill, live Wayland window counts, context menus, and keyboard nav implemented; live window thumbnails & Stacks planned. |
| 4 | Launchpad | `nova-launchpad` (`Nova.Launchpad`) | In development | Independent | Phase 2 | XDG `.desktop` scanning, category pills, search filtering, keyboard nav, and Wayland app launch implemented. |
| 5 | Finder (Nova Files) | `nova-finder` | In development | Independent | Phase 4 | Functional directory browser, mounted volumes (`QStorageInfo`/`gio`), create/rename/copy/move/trash/permanent-delete (confirmed), search, List/Grid/Column views, Properties, hidden files, Quick Look launch; `bwrap` SMB/SFTP VFS planned. |
| 6 | Quick Look (Nova Preview) | `nova-preview` | In development | Independent | Phase 4 | Standalone previewer for images (`QImage`/SVG), PDFs (`pdfinfo`/`pdftoppm`), text/code (`QMimeDatabase`), metadata, zoom, and page navigation; explicit unsupported notice for audio/video/archives/`bwrap` isolation planned. |
| 7 | Mission Control | `MissionControlView`, `WaylandWindowModel`, `KWinDBusClient` | In development | Independent | Phase 3 | Spaces strip, live window overview grid, move-to-space, and KWin `overview` D-Bus trigger implemented; live scaled surface shaders planned. |
| 8 | Stage Manager | `nova-effect-stagemanager` | Planned | Independent | Phase 3 | Active app window grouping + left-edge live thumbnail rail (requires `kwin-devel`). |
| 9 | Virtual desktops | `WaylandWindowModel`, `KWinDBusClient` | In development | Independent | Phase 3 | Multi-space creation/switching (`Ctrl+Left/Right`), per-space window filtering, and KWin `setCurrentDesktop` D-Bus sync implemented. |
| 10 | Control Center | `nova-controlcenter` | Planned | Hardware Dependent | Phase 2 | Core UI is independent; Wi-Fi/BT/Brightness toggles depend on hardware/drivers. |
| 11 | System Settings | `nova-settings`, `NetworkManagerBackend`, `BluetoothBackend`, `PolkitHelper`, `SystemBackend` | In development (Platform dependent) | Hardware Dependent | Phase 4 | 15 pages including interactive D-Bus Wi-Fi (`org.freedesktop.NetworkManager` + `SecretAgent` + Polkit checks: scan, WPA/WPA2/WPA3/hidden connect, IP/DNS details, saved auto-join/forget) and BlueZ (`org.bluez` `ObjectManager`/`Adapter1`/`Device1`/`Battery1`/`Agent1`: discovery, passkey confirm, pair/connect/disconnect/forget, multi-adapter). Live radio hardware depends on host NIC/BT hardware; 802.1X enterprise provisioning requires existing profile. |
| 12 | Spotlight-style search | `nova-spotlight`, `nova-indexd` | Planned | Independent | Phase 2 / 5 | UI in Phase 2; Rust `tantivy` indexer in Phase 5. |
| 13 | Notification Center | `nova-notifications` | Planned | Independent | Phase 2 | `org.freedesktop.Notifications` host + grouped history + Focus filtering. |
| 14 | Widgets | `nova-notifications`, `nova-shell` | Planned | Independent | Phase 2 / 4 | Interactive QML widgets; weather/calendar feeds depend on external network/accounts. |
| 15 | Hot Corners | `nova-effect-hotcorners` | Planned | Independent | Phase 3 | KWin screen-edge bindings mapped to Mission Control, Lock, Desktop, Quick Note. |
| 16 | Trackpad gestures | `nova-gestures`, `libinput` | Planned (Platform dependent) | Hardware Dependent | Phase 3 | 3/4-finger swipe & pinch curves depend on physical multi-touch `libinput` trackpad hardware. |
| 17 | Multi-monitor management | `DisplayModel`, `nova-settings`, `QWaylandXdgOutputManagerV1` | In development (Platform dependent) | Hardware Dependent | Phase 3 | Live `QGuiApplication::screens()` resolution/DPR tracking and Displays tab implemented; physical KWin per-output arrangement requires KWin/hardware. |
| 18 | Native application ecosystem | `NovaAppKit` (`Nova.AppKit`), `nova-finder`, `nova-terminal`, `nova-preview`, `nova-settings`, `nova-performance`, `nova-security`, `nova-updater`, `nova-backup` | In development | Independent | Phase 4 | Shared C++20/Qt 6/QML application shell (`NovaApplication`, `NovaPreferences` via `QSettings`, `NovaNotificationClient` D-Bus, `NovaAppKit::PolkitHelper`, compositor-aware single-frame `NovaAppWindow`, `NovaToolbar`, dialogs), single-window multi-tab real PTY `nova-terminal`, `nova-performance`, `nova-security`, `nova-updater`, and `nova-backup` (full/incremental encrypted backup & restore dashboard); `DBusMenu` global export planned. |
| 19 | Browser | `nova-browser` (`QtWebEngine`) | Planned | External Service / Protocol | Phase 4 | Local shell independent; web standards & security fixes track upstream `qt6-qtwebengine`. |
| 20 | Mail and Calendar | `nova-mail`, `nova-calendar` | Planned | External Service / Protocol | Phase 4 | Requires external IMAP/SMTP/JMAP & CalDAV/CardDAV servers for live sync. |
| 21 | Notes and Photos | `nova-notes`, `nova-photos` | Planned | Independent | Phase 4 | Local SQLite/Markdown & non-destructive GPU photo editing; cloud sync optional. |
| 22 | Audio and video applications | `nova-music`, `nova-video` | Planned (Platform dependent) | Hardware Dependent | Phase 4 | Built on PipeWire/GStreamer/QtMultimedia; hardware decode & restricted codecs depend on GPU/licensing. |
| 23 | Password manager | `nova-vault`, `nova-vaultd` | Planned | Independent | Phase 4 / 5 | Rust Argon2id + XChaCha20-Poly1305 vault; optional TPM2 sealing is hardware dependent. |
| 24 | Full-disk encryption | `cryptsetup` (LUKS2), `nova-installer` | Planned (Platform dependent) | Hardware Dependent | Phase 6 / 8 | LUKS2 software FDE is independent; TPM2 auto-unlock & Secure Boot depend on firmware/TPM2 hardware. |
| 25 | Application sandboxing | `nova-sandboxd`, `xdg-desktop-portal-nova` | Planned | Independent | Phase 6 | Flatpak + Bubblewrap + SELinux + custom XDG Desktop Portals. |
| 26 | Firewall and security dashboard | `nova-security`, `nova-securityd`, `firewalld` | In development (Platform dependent) | Independent | Phase 6 | Read-only security center over `org.novaos.Security1` (`nova-security-daemon` + Rust `nova-securityd`) reporting SELinux mode/policy/AVC audit status, live `org.fedoraproject.FirewallD1`/`firewall-cmd` zones/interfaces/services/ports, `lsblk` LUKS/dm-crypt disk encryption status (zero secret access), UEFI Secure Boot/TPM/`/proc/cmdline` indicators, `dnf5 -C check-upgrade` status, Flatpak/`bwrap`/XDG Desktop Portal sandboxing, Polkit readiness, and honest `Disabled`/`Unsupported`/`Unavailable`/`Permission denied` states. Live zone/rule edits and per-app portal revocation remain future work. |
| 27 | Backup and recovery | `nova-backup`, `nova-backup-daemon`, `nova-backupd` | In development (Platform dependent) | Independent | Phase 5 | Full & incremental content-addressed backups with OpenSSL `libcrypto` `AES-256-GCM` AEAD + `PBKDF2-HMAC-SHA256` encryption, `SHA-256` tamper/manifest verification, atomic staging & interrupted recovery, USB/Btrfs/Partition/GVFS/Local destination probing, retention safety (minimum 1 valid backup retained), conflict-aware point-in-time restore, `org.novaos.Backup1` D-Bus + Polkit gating, and `systemd --user` timer preview implemented. Active background host timer installation and `udisks2` hot-plug daemon triggers remain future integration work. |
| 28 | AI desktop assistant | `nova-assistant`, `nova-aid` | Planned (Platform dependent) | External Service / Protocol | Phase 6 | Broker UI/daemon independent; inference depends on local GPU/RAM models or user-provided remote APIs. |
| 29 | Cross-device synchronization | `nova-syncd` (`NovaDrop`) | Planned (Platform dependent) | External Service / Protocol | Phase 5 | Requires paired peer devices on LAN (`NovaDrop`) or user-configured sync servers. |
| 30 | Application marketplace | `nova-store`, `libdnf5`, `libflatpak` | Planned | External Service / Protocol | Phase 4 / 7 | Client UI independent; catalog requires hosted NovaHub/RPM repository infrastructure. |
| 31 | Automatic updates and rollback | `nova-updater`, `nova-updaterd`, `dnf5`, `Btrfs` | In development (Platform dependent) | Independent | Phase 5 / 7 | Read-only DNF5 `--json` update/advisory/history/GPG-trust inspection, `org.rpm.dnf.v0` detection, `rpmkeys -K` package verification, Btrfs subvolume layout/booted-root detection, safe retention planning, and Polkit-gated rollback plan validation (`org.novaos.Updater1`) implemented. Unattended offline upgrade commits, live snapshot creation/switching, and BLS rollback boot-entry edits remain planned for Phase 5/7. |
| 32 | Graphical installer | `nova-installer` | Planned | Hardware Dependent | Phase 8 | Qt 6/QML installer; tested in QEMU/OVMF and validated across physical UEFI/NVMe/AHCI hardware. |
| 33 | Bootable live ISO | Kickstart, Lorax | Planned | Independent | Phase 8 | Reproducible `x86_64` UEFI/BIOS ISO built via `livemedia-creator` & verified in QEMU. |
| 34 | Public software repositories | `mock`, `createrepo_c`, CDN | Planned | External Service / Protocol | Phase 7 / 9 | Requires hosted DNF/Flatpak mirror servers, GPG signing pipeline, and bandwidth. |
