# Nova OS — Feature Matrix

> **Current Status Policy:** Nova OS is in **Phase 2 (Source Repository Foundation)**. Prototype code exists for the design system, shell, dock, launchpad, and initial System Settings app (`In development`, pending local `-devel` toolchain compilation); all unbuilt modules remain `Planned`. Status values follow the four official classifications: `Planned`, `In development`, `Implemented`, `Platform dependent`.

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
| 1 | Custom Nova desktop shell | `nova-shell`, `Nova.DesignSystem` | In development | Independent | Phase 2 | Prototype QML/C++20 shell created in `desktop/nova-shell`; Wayland layer-shell integration planned for Phase 3. |
| 2 | Global menu bar | `nova-shell`, `Nova.DesignSystem` | In development | Independent | Phase 2 | Prototype global menu bar in `nova-shell`; `org_kde_kwin_appmenu` + `DBusMenu` planned for Phase 3. |
| 3 | Animated Dock | `nova-dock` (`Nova.Dock`) | In development | Independent | Phase 2 | `DockModel` + `FloatingDock.qml` implemented; live window thumbnails & Stacks planned. |
| 4 | Launchpad | `nova-launchpad` (`Nova.Launchpad`) | In development | Independent | Phase 2 | `LauncherModel` + `LaunchpadOverlay.qml` implemented; XDG `.desktop` scanning planned. |
| 5 | Finder (Nova Files) | `nova-files` | Planned | Independent | Phase 4 | Miller columns, icon/list/gallery views, tags, VFS network mounts. |
| 6 | Quick Look | `nova-quicklook` | Planned | Independent | Phase 4 | Spacebar instant preview using `bwrap`-sandboxed format workers. |
| 7 | Mission Control | `nova-effect-missioncontrol` | Planned | Independent | Phase 3 | KWin C++ effect for window exposé and space management. |
| 8 | Stage Manager | `nova-effect-stagemanager` | Planned | Independent | Phase 3 | Active app window grouping + left-edge live thumbnail rail. |
| 9 | Virtual desktops | `kwin_wayland`, `nova-shell` | Planned | Independent | Phase 3 | Spaces creation, per-display spaces, smooth horizontal transitions. |
| 10 | Control Center | `nova-controlcenter` | Planned | Hardware Dependent | Phase 2 | Core UI is independent; Wi-Fi/BT/Brightness toggles depend on hardware/drivers. |
| 11 | System Settings | `nova-settings` | In development | Independent | Phase 4 | Initial working prototype with Appearance & Host System Info (`applications/nova-settings`). |
| 12 | Spotlight-style search | `nova-spotlight`, `nova-indexd` | Planned | Independent | Phase 2 / 5 | UI in Phase 2; Rust `tantivy` indexer in Phase 5. |
| 13 | Notification Center | `nova-notifications` | Planned | Independent | Phase 2 | `org.freedesktop.Notifications` host + grouped history + Focus filtering. |
| 14 | Widgets | `nova-notifications`, `nova-shell` | Planned | Independent | Phase 2 / 4 | Interactive QML widgets; weather/calendar feeds depend on external network/accounts. |
| 15 | Hot Corners | `nova-effect-hotcorners` | Planned | Independent | Phase 3 | KWin screen-edge bindings mapped to Mission Control, Lock, Desktop, Quick Note. |
| 16 | Trackpad gestures | `nova-gestures`, `libinput` | Planned (Platform dependent) | Hardware Dependent | Phase 3 | 3/4-finger swipe & pinch curves depend on physical multi-touch `libinput` trackpad hardware. |
| 17 | Multi-monitor management | `kwin_wayland`, `nova-settings` | Planned (Platform dependent) | Hardware Dependent | Phase 3 | Mixed-DPI fractional scaling and hot-plug rely on physical GPU DRM outputs & monitors. |
| 18 | Native application ecosystem | `NovaKit`, `nova-*` apps | Planned | Independent | Phase 4 | Shared C++20/Qt 6/QML foundation with Nova Glass design tokens. |
| 19 | Browser | `nova-browser` (`QtWebEngine`) | Planned | External Service / Protocol | Phase 4 | Local shell independent; web standards & security fixes track upstream `qt6-qtwebengine`. |
| 20 | Mail and Calendar | `nova-mail`, `nova-calendar` | Planned | External Service / Protocol | Phase 4 | Requires external IMAP/SMTP/JMAP & CalDAV/CardDAV servers for live sync. |
| 21 | Notes and Photos | `nova-notes`, `nova-photos` | Planned | Independent | Phase 4 | Local SQLite/Markdown & non-destructive GPU photo editing; cloud sync optional. |
| 22 | Audio and video applications | `nova-music`, `nova-video` | Planned (Platform dependent) | Hardware Dependent | Phase 4 | Built on PipeWire/GStreamer/QtMultimedia; hardware decode & restricted codecs depend on GPU/licensing. |
| 23 | Password manager | `nova-vault`, `nova-vaultd` | Planned | Independent | Phase 4 / 5 | Rust Argon2id + XChaCha20-Poly1305 vault; optional TPM2 sealing is hardware dependent. |
| 24 | Full-disk encryption | `cryptsetup` (LUKS2), `nova-installer` | Planned (Platform dependent) | Hardware Dependent | Phase 6 / 8 | LUKS2 software FDE is independent; TPM2 auto-unlock & Secure Boot depend on firmware/TPM2 hardware. |
| 25 | Application sandboxing | `nova-sandboxd`, `xdg-desktop-portal-nova` | Planned | Independent | Phase 6 | Flatpak + Bubblewrap + SELinux + custom XDG Desktop Portals. |
| 26 | Firewall and security dashboard | `nova-security`, `firewalld` | Planned | Independent | Phase 6 | Unified GUI over `firewalld`, SELinux status, FDE status, and portal permissions. |
| 27 | Backup and recovery | `nova-backup`, `nova-backupd` | Planned | Independent | Phase 5 | Local Btrfs snapshots independent; external USB/network targets require attached media/servers. |
| 28 | AI desktop assistant | `nova-assistant`, `nova-aid` | Planned (Platform dependent) | External Service / Protocol | Phase 6 | Broker UI/daemon independent; inference depends on local GPU/RAM models or user-provided remote APIs. |
| 29 | Cross-device synchronization | `nova-syncd` (`NovaDrop`) | Planned (Platform dependent) | External Service / Protocol | Phase 5 | Requires paired peer devices on LAN (`NovaDrop`) or user-configured sync servers. |
| 30 | Application marketplace | `nova-store`, `libdnf5`, `libflatpak` | Planned | External Service / Protocol | Phase 4 / 7 | Client UI independent; catalog requires hosted NovaHub/RPM repository infrastructure. |
| 31 | Automatic updates and rollback | `nova-updated`, `dnf5`, `Btrfs` | Planned | Independent | Phase 5 / 7 | Offline `dnf5` + pre/post Btrfs snapshots + BLS rollback entries. |
| 32 | Graphical installer | `nova-installer` | Planned | Hardware Dependent | Phase 8 | Qt 6/QML installer; tested in QEMU/OVMF and validated across physical UEFI/NVMe/AHCI hardware. |
| 33 | Bootable live ISO | Kickstart, Lorax | Planned | Independent | Phase 8 | Reproducible `x86_64` UEFI/BIOS ISO built via `livemedia-creator` & verified in QEMU. |
| 34 | Public software repositories | `mock`, `createrepo_c`, CDN | Planned | External Service / Protocol | Phase 7 / 9 | Requires hosted DNF/Flatpak mirror servers, GPG signing pipeline, and bandwidth. |
