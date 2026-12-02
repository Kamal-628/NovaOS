# Nova OS — Master System Architecture

> **Project Status:** Phase 3 (`In development` — Desktop Shell, Design System, `nova-kwin-bridge`, embedded `Qt6::WaylandCompositor` + `XdgShell` + `XdgDecorationManagerV1` + `org_kde_kwin_appmenu`, Virtual Desktops, Mission Control, Tiling, and `nova-settings` are implemented in-tree; Phase 4+ apps, Rust D-Bus daemons, KWin C++ plugins, and ISO builds remain `Planned`).

## 1. Architectural Vision & Guiding Principles

Nova OS is a complete, publicly downloadable `x86_64` Linux distribution derived from **Fedora Linux**, designed to deliver a cohesive, spatial, macOS Tahoe-inspired desktop experience using **100% original source code, branding, iconography, typography, and system services**.

### Core Design Principles
1. **Strict Privilege Separation:** Desktop applications and `nova-shell` never run as `root`. System mutations, cryptography, disk formatting, firewall updates, and package transactions are isolated in Rust system daemons behind Polkit and D-Bus.
2. **Wayland-Native Compositing:** Zero legacy X11 desktop session. `kwin_wayland` manages DRM/KMS, input, fractional scaling, and XWayland fallback, while Nova KWin plugins and `nova-shell` provide the spatial UX.
3. **Cohesive Native Ecosystem:** Every core app shares `NovaKit` (C++20/23 + Qt 6 + QML), global menu integration, Quick Look support, and system design tokens (*Nova Glass* materials).
4. **Recoverable System State:** Offline `dnf5` transactions paired with pre/post Btrfs snapshots (`nova-updated`) allow deterministic rollback on boot failure or regression.
5. **Legal & IP Cleanliness:** Zero copied Apple code, private frameworks, trademarks, fonts, or visual assets. Open-source typography (e.g., Inter, Plus Jakarta Sans, JetBrains Mono) and original Nova vector/shader assets are used throughout.

---

## 2. High-Level System Topology

```
+-----------------------------------------------------------------------------+
| User Session (Unprivileged)                                                 |
|                                                                             |
|  +---------------------------+   +---------------------------------------+  |
|  | Native Applications       |   | Nova Desktop Shell (nova-shell)       |  |
|  | (C++20 / Qt 6 / QML /     |   |  - Global Menu Bar (nova-menubar)     |  |
|  |  NovaKit)                 |   |  - Animated Dock (nova-dock)          |  |
|  |  Files, QuickLook,        |   |  - Launchpad (nova-launchpad)         |  |
|  |  Browser, Mail, Calendar, |   |  - Control Center, Notifications,     |  |
|  |  Notes, Photos, Music,    |   |    Widgets, Spotlight UI, OSD         |  |
|  |  Video, Vault, Settings,  |   +-------------------+-------------------+  |
|  |  Store, Assistant,        |                       |                      |
|  |  Backup, Security         |                       | Wayland Protocols &  |
|  +-------------+-------------+                       | DBusMenu             |
|                |                                     v                      |
|                | Wayland + xdg-shell +       +---------------------------+  |
|                | org_kde_kwin_appmenu        | kwin_wayland Compositor   |  |
|                +---------------------------->| + nova-kwin-plugins       |  |
|                |                             | (Glass, Mission Control,  |  |
|                |                             |  Stage Manager, Gestures, |  |
|                |                             |  Hot Corners, Spaces)     |  |
|                |                             +-------------+-------------+  |
|                v                                           |                |
|  +------------------------------------------------------+  |                |
|  | Session Daemons & Portals (User Scope)               |  |                |
|  | - xdg-desktop-portal-nova   - nova-indexd (Rust)     |  |                |
|  | - nova-vaultd (Rust)        - nova-syncd (Rust)      |  |                |
|  | - nova-aid (Rust)           - PipeWire / WirePlumber |  |                |
|  +----------------------------+-------------------------+  |                |
+-------------------------------|----------------------------|----------------+
                                | D-Bus + Polkit             | DRM/KMS + libinput
+-------------------------------v----------------------------v----------------+
| System Services & Core OS (Privileged / Root / Isolated System Users)       |
|  - systemd, udev, NetworkManager, BlueZ, firewalld, udisks2, UPower         |
|  - nova-updated (Rust: dnf5 offline + Btrfs snapshot rollback)              |
|  - nova-backupd (Rust: Btrfs snapshots + encrypted external/remote backup)  |
|  - nova-sandboxd (Rust: Flatpak/bwrap/SELinux policy verification)          |
|  - SELinux (targeted + Nova policy) | LUKS2 + TPM2 (cryptsetup)             |
|  - Linux Kernel (Fedora x86_64) + Btrfs (@root, @home, @var_log, @snapshots)|
+-----------------------------------------------------------------------------+
```

---

## 3. Application-to-System-Service Communication Architecture

Desktop applications (`nova-*` and third-party Flatpak/RPM apps) **never** access privileged system hardware, `/etc`, package databases, or root filesystems directly. Communication follows four standardized channels:

1. **D-Bus (`org.novaos.*` & `org.freedesktop.*`):**
   - **Technology:** `zbus` (Rust daemons) and `QtDBus` (C++ applications and `nova-shell`).
   - **System Bus (`org.novaos.Updated1`, `org.novaos.Backup1`, `org.novaos.Sandbox1`, `org.novaos.Security1`):** Used for OS updates, Btrfs snapshots, firewall state, and sandbox policy inspection. Every mutating method enforces **Polkit (`org.novaos.*.policy`)** authorization checks before execution.
   - **Session Bus (`org.novaos.Shell1`, `org.novaos.Index1`, `org.novaos.Vault1`, `org.novaos.Sync1`, `org.novaos.AI1`):** Used for Spotlight queries, secret retrieval (`org.freedesktop.secrets`), notifications, Quick Look activation, and AI prompt brokering.
2. **High-Throughput Unix Domain Sockets + `memfd`:**
   - **Use Cases:** Streaming AI tokens from `nova-aid`, passing rendered Quick Look frame buffers/thumbnails between sandboxed preview workers and `nova-quicklook`, and `NovaDrop` local file payload transfers via `nova-syncd`.
   - **Framing:** Length-prefixed CBOR or Protocol Buffers over `$XDG_RUNTIME_DIR/novaos/*.sock` with `SO_PEERCRED` peer PID/UID verification.
3. **XDG Desktop Portals (`xdg-desktop-portal-nova`):**
   - **Use Cases:** Mediates file open/save dialogs, screen/window capture (via PipeWire streams), global shortcuts, background execution, camera/microphone access, and URI opening for Flatpak and Bubblewrap-confined apps.
4. **Wayland Protocols:**
   - **Use Cases:** Surface placement, fractional scaling, input events, clipboard/drag-and-drop (`wl_data_device`), window management metadata, and global menu export (`org_kde_kwin_appmenu`).

---

## 4. Wayland & KWin Integration Strategy

Nova OS uses upstream Fedora `kwin_wayland` as its Wayland compositor (see [ADR-0002](decisions/ADR-0002-desktop-architecture.md)), avoiding `plasmashell` completely.

### 4.1 Protocol & Plugin Stack

| Concern | Mechanism / Protocol | Owner |
|---|---|---|
| Shell Panel / Dock / Popover Layering | `wlr-layer-shell-unstable-v1` & `org_kde_plasma_shell` | `nova-shell` + `kwin_wayland` |
| Global Menu Export | `org_kde_kwin_appmenu` + `com.canonical.dbusmenu` | `NovaKit` / Qt6 + `nova-menubar` |
| Window Tracking & Activation | `org_kde_plasma_window_management` + `xdg-activation-v1` | `nova-dock` + `nova-kwin-bridge` |
| Real-time Glass Blur & Specular Borders | Custom KWin C++ OpenGL/Vulkan Effect (`nova-effect-glass`) | `nova-kwin-plugins` |
| Mission Control & Virtual Desktops | Custom KWin Effect (`nova-effect-missioncontrol`) + KWin `VirtualDesktopManager` D-Bus | `nova-kwin-plugins` |
| Stage Manager | Custom KWin Script/Effect (`nova-effect-stagemanager`) maintaining active window group + left thumbnail rail | `nova-kwin-plugins` |
| Hot Corners | KWin screen-edge/corner trigger (`org.kde.kwin.ScreenEdge`) -> D-Bus signal to `nova-shell` | `nova-kwin-plugins` |
| Trackpad Gestures | `libinput` multi-touch events routed inside KWin `InputRedirection` -> `nova-gestures` plugin | `nova-kwin-plugins` |
| Multi-Monitor Management | KWin `OutputManagement` / `kde-output-management-v2` + `kscreen`-compatible D-Bus adapter | `nova-settings` + `nova-osd` |

### 4.2 KWin ABI Isolation (`nova-kwin-bridge`)
Because `libkwin` C++ headers can break across KDE Plasma 6 releases, all compositor/KWin integration is isolated inside `desktop/nova-kwin-bridge` (`NovaKWinBridge`):
- **KWin D-Bus Adapter (`KWinDBusClient`):** Probes `org.kde.KWin` (`/KWin`, `/Effects`) over `Qt6::DBus` for virtual desktop switching and `overview` effect triggers when running inside a KWin session, degrading safely when `kwin_wayland` is absent.
- **Embedded Wayland Compositor Backend (`NovaWaylandServer`):** Uses `Qt6::WaylandCompositor`, `Qt6::WaylandCompositorXdgShell` (`QWaylandQuickCompositor`, `QWaylandXdgShell`, `QWaylandXdgDecorationManagerV1` with `ServerSideDecoration` preferred, `QWaylandXdgOutputManagerV1`), and `org_kde_kwin_appmenu_manager` (`appmenu.xml`) via `libwayland-server`. This enables `nova-shell` to host real Wayland client windows, server-side `NovaWindowFrame` decorations, tiling, virtual desktops, Mission Control, and crash recovery even on non-KDE hosts (such as Fedora GNOME Workstation).
- **Documented Interface Gaps on Non-KWin Hosts:** When `kwin-devel` and `layer-shell-qt` (`wlr-layer-shell-unstable-v1`) are not installed, KWin-native C++ effects (`nova-effect-glass` Kawase blur, `nova-effect-stagemanager`, `libinput` KWin gestures) cannot be compiled or loaded; `nova-shell` renders panel/dock/overlay layers directly within its own compositor workspace instead.

---

## 5. Detailed Component Architecture

### 5.1 Distribution & Core System Layer
- **Purpose:** Provide a secure, maintainable `x86_64` Linux base with hardware enablement, audio, networking, encryption, and atomic-like rollback support.
- **Technology:** Fedora Linux (`x86_64`), Linux kernel, `systemd`, `Btrfs`, `LUKS2`, `SELinux`, `PipeWire`, `NetworkManager`, `BlueZ`, `firewalld`.
- **Internal Architecture:** Standard FHS layout on a Btrfs volume containing `@root` (`/`), `@home` (`/home`), `@var_log` (`/var/log`), and `@snapshots` (`/.snapshots`) subvolumes inside a LUKS2 encrypted container (optional on dual-boot/VM installs).
- **Dependencies:** Upstream Fedora base packages, `dracut`, `grub2`/`systemd-boot`, `cryptsetup`, `btrfs-progs`.
- **APIs:** `systemd` D-Bus APIs, `NetworkManager` D-Bus, `BlueZ` D-Bus, `UPower`, `udisks2`, `firewalld` D-Bus.
- **Security Boundaries:** SELinux enforcing mode (`targeted` + `nova-selinux` policies); kernel lockdown/integrity checks where Secure Boot is enabled; strict UID separation.
- **Testing Strategy:** `dracut` initramfs boot tests, LUKS2 unlock + Btrfs subvolume mount verification in QEMU/OVMF.
- **Implementation Milestones:** Phase 7 (Fedora Distribution), Phase 8 (Installer & ISO).

---

### 5.2 Compositor & Window Management Plugins (`nova-kwin-plugins`)
- **Purpose:** Deliver Mission Control, Stage Manager, Virtual Desktops, Hot Corners, Trackpad Gestures, Multi-monitor behavior, and Nova Glass compositing shaders.
- **Technology:** C++20, `libkwin`, Qt 6, OpenGL ES / GLSL shaders, QML scene items.
- **Internal Architecture:** Modular KWin C++ plugin bundle containing:
  - `nova-kwin-bridge` (ABI wrapper)
  - `nova-effect-glass` (Kawase dual-pass blur + adaptive contrast tint + 1px specular border)
  - `nova-effect-missioncontrol` (live scaled window thumbnails + top Virtual Desktop space bar)
  - `nova-effect-stagemanager` (active window set + auto-grouped background app thumbnails on left edge)
  - `nova-effect-hotcorners` & `nova-gestures` (3/4-finger swipe/pinch curves mapped 1:1 to animation progress)
- **Dependencies:** `kwin-wayland`, `kwin-devel`, `qt6-qtbase`, `libinput`, `wayland-protocols`.
- **APIs:** `org.novaos.Compositor1` D-Bus service (trigger Mission Control, toggle Stage Manager, configure Hot Corners, query active space), KWin Window Management Wayland protocol.
- **Security Boundaries:** Runs inside `kwin_wayland` user session; cannot read arbitrary application memory; screen capture gated via `xdg-desktop-portal-nova` user consent.
- **Testing Strategy:** Headless `kwin_wayland --virtual` compositor integration tests simulating window open/minimize/space switch/gesture events, plus shader frame-time benchmarks.
- **Implementation Milestones:** Phase 3 (Window Management and Desktop Integration).

---

### 5.3 Nova Desktop Shell (`nova-shell`)
- **Purpose:** Provide the primary desktop user interface: Global Menu Bar, Animated Dock, Launchpad, Control Center, Notification Center, Desktop Widgets, Spotlight UI, and OSD overlays.
- **Technology:** C++20, Qt 6 (`QtQuick`, `QtWaylandClient`, `QtDBus`), QML, `NovaKit`.
- **Internal Architecture:** Coordinated multi-surface Wayland shell process (with watchdogs and modular QML roots per shell region):
  - **Global Menu Bar (`nova-menubar`):** Top 28–32dp translucent bar hosting Nova system menu, active app title + `DBusMenu` tree, and right-aligned status items (Wi-Fi, Bluetooth, Battery, Sound, Focus, Control Center, Spotlight, Date/Time).
  - **Animated Dock (`nova-dock`):** Bottom/side floating glass dock with spring-physics cursor magnification, pinned/running app separation, minimized window live thumbnails, file/folder Stacks, and bounce/badge notifications.
  - **Launchpad (`nova-launchpad`):** Fullscreen blurred overlay displaying `.desktop` applications in customizable pages and folders.
  - **Control Center (`nova-controlcenter`):** Modular grid popover controlling Wi-Fi, Bluetooth, `NovaDrop`, Display brightness/Night Shift, Volume/Output device, Focus modes, and MPRIS Now Playing.
  - **Notification Center & Widgets (`nova-notifications`):** Slide-over right-hand drawer showing grouped notifications (via `org.freedesktop.Notifications`) + interactive desktop/drawer QML widget host (Calendar, Weather, System Stats, Notes, Music).
  - **Spotlight UI (`nova-spotlight`):** Instant `Meta+Space` floating search bar querying `nova-indexd` (apps, files, settings, calculator, currency/unit conversions, quick actions, and optional web/AI handoff).
- **Dependencies:** `NovaKit`, `kwin-wayland`, `NetworkManagerQt` / D-Bus, `BlueZ`, `PipeWire`/`WirePlumber`, `UPower`, `nova-indexd`.
- **APIs:** `org.freedesktop.Notifications`, `org.mpris.MediaPlayer2`, `com.canonical.dbusmenu`, `org.novaos.Shell1` D-Bus.
- **Security Boundaries:** Runs unprivileged in user session; widgets execute in restricted QML contexts without arbitrary shell command execution unless explicitly declared by signed RPM/system widgets.
- **Testing Strategy:** QML `QtQuickTest` component tests, `kwin_wayland --virtual` UI layout & multi-DPI scaling tests, D-Bus mock daemon tests for Control Center and Spotlight.
- **Implementation Milestones:** Phase 2 (Desktop Shell), Phase 3 (Compositor integration).

---

### 5.4 Design System & SDK (`NovaKit`)
- **Purpose:** Guarantee visual consistency, accessibility, and global menu/Quick Look integration across all native applications.
- **Technology:** C++20/23 shared library (`libnovakit.so`) + QML module (`org.novaos.kit`).
- **Internal Architecture:**
  - `NovaTheme`: Adaptive Light/Dark/High-Contrast tokens, Nova Glass material presets, open-source font pairing (Inter / Plus Jakarta Sans / JetBrains Mono).
  - `NovaWindow`: Unified titlebar/toolbar chrome, traffic-light window controls (close/minimize/zoom), automatic global menu export (`DBusMenu`), sheet/popover primitives.
  - `NovaControls`: Buttons, split views, sidebars, search fields, tables, context menus, AT-SPI2 accessibility labels.
- **Dependencies:** `qt6-qtbase`, `qt6-qtdeclarative`, `qt6-qtsvg`, `qt6-qtwayland`.
- **APIs:** Public C++ headers (`<NovaKit/...>`) and QML imports (`import org.novaos.kit 1.0`).
- **Security Boundaries:** Pure unprivileged UI library; validates icon/theme paths against traversal.
- **Testing Strategy:** Visual snapshot regression tests (QML offscreen rendering), accessibility tree verification, and API/ABI header stability checks.
- **Implementation Milestones:** Phase 1 (Architecture & Design System), Phase 2 (Shell adoption).

---

### 5.5 Native Application Ecosystem
All native apps share **C++20 + Qt 6 + QML + `NovaKit`**, export `DBusMenu` to `nova-menubar`, and run unprivileged in the user session.

#### 5.5.1 Nova Files (`nova-files`) & Quick Look (`nova-quicklook`)
- **Purpose:** Spatial file manager (Finder equivalent) and instant spacebar file previewer.
- **Technology:** C++20, Qt 6, QML, `NovaKit`, KIO or custom async VFS workers (SMB, SFTP, MTP, WebDAV), `Poppler`/`QtPdf`, `QtMultimedia`, `libarchive`, `SyntaxHighlighting`.
- **Internal Architecture:**
  - `nova-files`: Column (Miller columns), Icon, List, and Gallery views; sidebar (Favorites, Tags, Locations, Network, `NovaDrop`); batch rename; integrated archive/ISO mount; `nova-indexd` search bar.
  - `nova-quicklook`: Lightweight IPC-triggered floating glass window. Untrusted file parsing (PDF, video, Office/Markdown, archives) runs inside **short-lived Bubblewrap (`bwrap`) worker processes** returning rendered frames via `memfd` to prevent parser exploits from compromising the user session.
- **Dependencies:** `NovaKit`, `udisks2` (removable drives), `nova-indexd` (tags/search), `nova-syncd` (`NovaDrop`), `bubblewrap`.
- **APIs:** `org.freedesktop.FileManager1`, `org.novaos.QuickLook1` (ShowPreview URI/fd).
- **Security Boundaries:** `nova-quicklook` parser workers run with `--unshare-net`, read-only single-file bind mount, seccomp filter, and no `$HOME` write access.
- **Testing Strategy:** VFS unit tests, malicious/malformed file fuzzing against Quick Look sandboxed workers, UI column navigation tests.
- **Implementation Milestones:** Phase 4 (Native Applications).

#### 5.5.2 Nova Settings (`nova-settings`)
- **Purpose:** Unified system configuration center (Appearance, Displays/Multi-monitor, Wi-Fi & Network, Bluetooth, Sound, Keyboard & Shortcuts, Mouse & Trackpad, Notifications, Power & Battery, Privacy, Security & Firewall, Users, Storage, System Information, Updates & Recovery).
- **Technology:** C++20, Qt 6, QML, `NovaAppKit`, QtDBus direct bindings.
- **Internal Architecture:** Modular page QML views (`WifiSettingsPage`, `BluetoothSettingsPage`, etc.) backed by `NetworkManagerBackend` (`org.freedesktop.NetworkManager` + `SecretAgent` D-Bus adaptor), `BluetoothBackend` (`org.bluez` `ObjectManager` + `Adapter1`/`Device1`/`Battery1`/`Agent1`), `PolkitHelper` (`org.freedesktop.PolicyKit1.Authority`), `SystemBackend`, and `SystemInfoProvider` (`org.novaos.Shell1`).
- **Dependencies:** `NetworkManager` D-Bus (`org.freedesktop.NetworkManager`), `BlueZ` D-Bus (`org.bluez`), `Polkit` D-Bus (`org.freedesktop.PolicyKit1`), `UPower`, PipeWire/`pactl`, `kwin_wayland` output management.
- **APIs:** Consumes system D-Bus APIs cleanly; registers `org.freedesktop.NetworkManager.SecretAgent` and `org.bluez.Agent1` interactively without persisting secrets in plaintext.
- **Security Boundaries:** Never runs as `root`; system edits checked via Polkit and enforced by `NetworkManager`/`BlueZ` D-Bus policies; Wi-Fi passphrases are passed transiently to NetworkManager without plaintext config writes.
- **Testing Strategy:** Isolated private `dbus-daemon` integration tests (`tst_wifi_bluetooth`) verifying scan/connect/auth failure/forget/SecretAgent/Bluetooth Agent1 passkey/multi-adapter/service recovery, plus offscreen QML checks.
- **Implementation Milestones:** Phase 4 (Native Applications), Phase 5–6 (System Services & Security UI integration).

#### 5.5.3 Nova Browser (`nova-browser`)
- **Purpose:** Fast, privacy-respecting native web browser integrated with Nova Vault autofill, Nova Glass tab bar, and Reader mode.
- **Technology:** C++20, Qt 6, QML, `QtWebEngine` (Chromium engine packaged by Fedora).
- **Internal Architecture:** Multi-profile browser shell (`WebEngineProfile`) with isolated tab processes, hardware video acceleration (VA-API), built-in content/tracker blocker (`QWebEngineUrlRequestInterceptor`), and `nova-vaultd` credential autofill bridge.
- **Dependencies:** `qt6-qtwebengine`, `NovaKit`, `nova-vaultd`, `xdg-desktop-portal-nova`.
- **APIs:** Internal QWebChannel bridge (strictly scoped to browser UI pages, never exposed to untrusted origins), `org.novaos.Vault1`.
- **Security Boundaries:** Relies on Chromium's multi-process renderer sandbox + seccomp-bpf; zero Node.js/shell access from web content; strict origin isolation for autofill.
- **Testing Strategy:** `QtWebEngine` smoke tests, content-blocker rule tests, autofill origin-matching security tests.
- **Implementation Milestones:** Phase 4 (Native Applications).

#### 5.5.4 Productivity & Media Suite (`nova-mail`, `nova-calendar`, `nova-notes`, `nova-photos`, `nova-music`, `nova-video`)
- **Purpose:** Complete first-party personal information management (Mail, Calendar), knowledge capture (Notes), photo library (Photos), and media playback (Music, Video).
- **Technology:** C++20, Qt 6, QML, `NovaKit`, SQLite (local stores), `libcurl`/Rust PIM sync worker (IMAP/SMTP/JMAP, CalDAV/CardDAV), `QtMultimedia` + `GStreamer`/`FFmpeg` (via PipeWire), `libraw`/`OpenImageIO` (Photos).
- **Internal Architecture:**
  - `nova-mail` & `nova-calendar`: Shared local SQLite cache + OAuth2/XOAUTH2 credential storage in `nova-vaultd`; background mail/calendar sync worker supporting standard IMAP/SMTP/JMAP/CalDAV servers.
  - `nova-notes`: Markdown/rich-text CRDT-ready notes stored locally in `$XDG_DATA_HOME/novaos/notes` with optional `nova-syncd` E2EE replication.
  - `nova-photos`: Non-destructive edit sidecars (JSON adjustment pipeline applied via GPU shaders), album organization, optional local on-device indexing via `nova-indexd`.
  - `nova-music` & `nova-video`: Local library + PipeWire bit-perfect/spatial audio routing, MPRIS2 integration with Control Center, hardware-accelerated video decoding (VA-API/VDPAU).
- **Dependencies:** `NovaKit`, `nova-vaultd`, `nova-syncd`, `PipeWire`, `GStreamer`, `SQLite`.
- **APIs:** `org.mpris.MediaPlayer2`, `mailto:` / `webcal:` XDG URI handlers, `nova-indexd` metadata hooks.
- **Security Boundaries:** `nova-mail` renders HTML emails inside sanitized/sandboxed `QtWebEngine` views with remote images blocked by default and JavaScript disabled.
- **Testing Strategy:** Protocol parser unit tests (MIME/ICS), non-destructive image pipeline tests, media playback regression suite.
- **Implementation Milestones:** Phase 4 (Native Applications).

#### 5.5.5 Nova Store (`nova-store`)
- **Purpose:** Unified graphical application marketplace for curated system RPM packages and sandboxed third-party Flatpak applications.
- **Technology:** C++20, Qt 6, QML, `NovaKit`, `libflatpak`, `libdnf5` / `PackageKit-Qt6`, `AppStreamQt`.
- **Internal Architecture:** Dual-backend catalog aggregator merging AppStream metadata from `NovaHub`/Flathub (Flatpak) and curated Nova RPM groups; enforces pre-install sandbox permission previews (network, filesystem, devices) and background download progress.
- **Dependencies:** `NovaKit`, `flatpak`, `PackageKit` / `libdnf5`, `appstream-qt6`, `polkit-qt6`.
- **APIs:** `org.novaos.Store1` (deep-links `novapp://`), Flatpak D-Bus/libflatpak API, `org.novaos.Updated1` for OS update handoff.
- **Security Boundaries:** Runs unprivileged; Flatpak user installs require no root; system RPM installs require Polkit authentication and GPG-verified repository metadata.
- **Testing Strategy:** AppStream metadata parsing tests, mock Flatpak/DNF repo install/uninstall integration tests.
- **Implementation Milestones:** Phase 4 (UI), Phase 7 (Public Repository integration).

#### 5.5.6 Companion UIs (`nova-vault`, `nova-backup`, `nova-security`, `nova-assistant`)
These four `NovaKit` C++20/Qt 6/QML frontends serve as unprivileged UI clients over the Rust system/session services detailed in Sections 5.6.3–5.6.7:
- **`nova-vault`:** Password, passkey/TOTP, and secure note UI over `org.novaos.Vault1` (Phase 4/5).
- **`nova-backup`:** Snapshot timeline and file restoration UI over `org.novaos.Backup1` (Phase 5).
- **`nova-security`:** Firewall (`firewalld`), SELinux status, FDE/TPM2 health, and XDG Portal permission manager over `org.novaos.Sandbox1` and `org.novaos.Security1` (Phase 6).
- **`nova-assistant`:** Conversational AI overlay and action-confirmation UI over `org.novaos.AI1` and `ai.sock` (Phase 6).

#### 5.5.7 Nova Performance Center (`nova-performance` + `nova-performance-daemon` + Rust `nova-perfd`)
- **Purpose:** Real-time CPU, per-core frequency/utilization, thermal sensor, memory/swap/ZRAM/PSI pressure, disk I/O, multi-GPU telemetry (Intel `i915`/`AMD`/`NVIDIA`), hybrid offload detection, and safe performance-profile management.
- **Technology:** Rust `nova-performance` (`nova-perfd`) worker collecting `/proc/*`, `/sys/*`, and vendor telemetry; C++/QtDBus `nova-performance-daemon` exporting `org.novaos.Performance1` (`/org/novaos/Performance`) with Polkit (`org.freedesktop.PolicyKit1.Authority`) gating; unprivileged C++20/Qt 6/QML GUI (`nova-performance`).
- **Security Boundaries:** GUI never parses `/proc`/`/sys` directly or runs as `root`. Profile mutations require `org.novaos.performance.set-profile` Polkit check, reject arbitrary CPU frequency/thermal limit bypasses (`Custom` read-only policy), and report kernel RAPL `PermissionDenied` states honestly without privilege escalation.

#### 5.5.8 Nova Security Center (`nova-security` + `nova-security-daemon` + Rust `nova-securityd`)
- **Purpose:** Transparent, read-only security posture dashboard covering SELinux status/AVC audit denials, `firewalld` zones/interfaces/rules, `lsblk` LUKS/dm-crypt storage encryption, UEFI Secure Boot, TPM availability, kernel boot flags, cached DNF5 security updates, and Flatpak/`bwrap`/XDG Desktop Portal sandboxing.
- **Technology:** Unprivileged Rust `nova-security` (`nova-securityd`) inspection worker; C++/QtDBus `nova-security-daemon` exporting `org.novaos.Security1` (`/org/novaos/Security`) overlaying live `org.fedoraproject.FirewallD1` and `org.freedesktop.portal.Desktop` state alongside shared `nova::appkit::PolkitHelper`; unprivileged C++20/Qt 6/QML GUI (`nova-security`).
- **Security Boundaries:** Strictly read-only posture inspection without root GUI escalation, never reads LUKS keyslots/passphrases/crypttab secrets, preserves honest `Disabled` / `Unsupported` / `Unavailable` / `Permission denied` states, and gates future mutating action stubs behind `org.freedesktop.PolicyKit1.Authority`.

---

### 5.6 Privileged & Background System Services (Rust Daemons)

#### 5.6.1 `nova-indexd` (Spotlight Search & Metadata Indexer)
- **Purpose:** Power sub-50ms Spotlight search across apps, documents, mail, notes, settings, and metadata.
- **Technology:** Rust, `tantivy` (or SQLite FTS5), `notify` (`inotify`/`fanotify`), `zbus`.
- **Internal Architecture:** User-session daemon watching `$HOME` (respecting `.novaignore` and excluded system/cache dirs), extracting text via sandboxed extractor workers, and building an encrypted/user-private local index under `$XDG_CACHE_HOME/novaos/index`.
- **Dependencies:** `zbus`, `tantivy`/`rusqlite`, `bubblewrap` (for untrusted PDF/Doc extractors).
- **APIs:** `org.novaos.Index1` (`Query`, `ReindexPath`, `SetExcludedPaths`).
- **Security Boundaries:** Runs unprivileged as the user; never indexes other users' directories; respects filesystem permissions; extractor subprocesses run network-disabled in `bwrap`.
- **Testing Strategy:** Incremental index update tests, query latency benchmarks (<50ms on 100k files), malformed file extractor crash-isolation tests.
- **Implementation Milestones:** Phase 5 (System Services).

#### 5.6.2 `nova-updated` / Nova Update & Recovery Foundation (`nova-updater` + `nova-updater-daemon` + Rust `nova-updaterd`)
- **Purpose:** Inspect software updates, RPM/GPG authenticity, Btrfs subvolume layouts, snapshot retention, and recovery/rollback readiness before transactional offline execution is enabled.
- **Technology:** Rust `nova-updater` (`nova-updaterd`) consuming structured `dnf5` `--json` outputs (`repo info`, `check-upgrade`, `advisory list`, `history list`), `rpm`/`rpmkeys`, `findmnt`, and `btrfs-progs`; C++/QtDBus `nova-updater-daemon` exporting `org.novaos.Updater1` (`/org/novaos/Updater`) with `org.rpm.dnf.v0` (`dnf5daemon-server`) detection and `PolkitHelper` gating; unprivileged QML client `nova-updater`.
- **Implemented vs. Planned Boundaries:** Read-only DNF5 update/advisory/history inspection, RPM OpenPGP key & signature checks (`rpmkeys -K`), Btrfs layout & booted-root identification, snapshot retention safety filtering (protecting active root, pinned, user-data `@home`, and sole working snapshots), and Polkit-gated rollback plan validation are implemented. Unattended root `dnf5 offline` execution, `@snapshots` atomic subvolume creation/switching, and BLS/GRUB rollback entry writes remain planned for Phase 5/7.
- **Security Boundaries:** GUI never runs as root; signature verification cannot be disabled and unknown signing keys are never auto-trusted; invalid D-Bus arguments and non-`.rpm` / traversal paths are rejected; mutating actions require Polkit (`org.novaos.updater.*`).
- **Testing Strategy:** `cargo test -p nova-updater` + `tst_updater` over an isolated private `dbus-daemon` (mock Polkit + `org.rpm.dnf.v0.Offline`), followed by future QEMU/VM upgrade + BLS rollback verification in Phase 7.

#### 5.6.3 `nova-vaultd` (Secrets, Passwords & Key Management)
- **Purpose:** Encrypted storage for passwords, TOTP, Wi-Fi/mail credentials, and `org.freedesktop.secrets`.
- **Technology:** Rust, `argon2`, `chacha20poly1305` (XChaCha20-Poly1305), `tss-esapi` (optional TPM2 binding), `zbus`.
- **Internal Architecture:** Zeroizes key material in memory (`zeroize`), stores encrypted vault database in `$XDG_DATA_HOME/novaos/vault.db`, auto-locks on screen lock/idle, and optionally seals unlock keys to TPM2 PCRs or login PAM session.
- **Dependencies:** `zbus`, `libtss2` (optional TPM2), PAM integration (`pam_novavault`).
- **APIs:** `org.freedesktop.secrets` + `org.novaos.Vault1` (TOTP, password generation, browser autofill lookup scoped by confirmed app ID).
- **Security Boundaries:** User-session isolation; explicit user confirmation required for cross-app secret export; cryptographic primitives audited using standard RustCrypto crates.
- **Testing Strategy:** Cryptographic test vectors, auto-lock timeout tests, `org.freedesktop.secrets` compliance tests.
- **Implementation Milestones:** Phase 5 (System Services).

#### 5.6.4 `nova-backupd` / Nova Backup (`nova-backup` + `nova-backup-daemon` + Rust `nova-backupd`)
- **Purpose:** Point-in-time full and incremental personal-data backups with authenticated encryption, destination discovery, retention management, and conflict-safe file restoration.
- **Technology:** Rust `nova-backup` (`nova-backupd`) linking OpenSSL `libcrypto` (`AES-256-GCM` chunked AEAD `NVBK1`, `PBKDF2-HMAC-SHA256` 600,000 iterations, streaming `SHA-256`, optional `secret-tool` Secret Service keyring); C++/QtDBus `nova-backup-daemon` exporting `org.novaos.Backup1` (`/org/novaos/Backup`) with `PolkitHelper` & `NovaNotificationClient`; unprivileged QML client `nova-backup`.
- **Internal Architecture:** Atomic `.staging-<id>` backup commits, content-addressed blob deduplication (`blobs/<aa>/<sha256>`), signed/authenticated manifest verification (`manifest.sha256` / `manifest.enc`), interrupted-staging recovery, `lsblk`/`findmnt`/`gio mount -l` destination probing, and non-secret `QSettings` schedule configuration with `systemd --user` timer preview (not installed on host during development).
- **Dependencies:** `openssl-libs`/`libcrypto`, `btrfs-progs`, `gio`, `lsblk`, `secret-tool` (optional keyring), `polkit`.
- **APIs:** `org.novaos.Backup1` (`GetDashboardJson`, `StartBackup`, `VerifyBackup`, `ListFilesJson`, `PreviewRestore`, `ExecuteRestore`, `PruneBackups`, `SaveScheduleConfig`, `KeyringAction`).
- **Security Boundaries:** Never follows symlinks escaping the selected backup scope; refuses path traversal and protected system roots on backup or restore; requires explicit confirmation before overwriting existing files; never logs or persists plaintext passphrases in config or audit logs; protects the sole remaining valid backup from retention pruning; gates external/system targets and schedule policies behind Polkit.
- **Testing Strategy:** `cargo test -p nova-backup` + `tst_backup` over an isolated private `dbus-daemon` covering full/incremental, large-file encryption & bit-flip tamper checks, deleted-file recovery, symlink escape, manifest tampering, interrupted backups, disconnected destinations, retention safety, and Polkit denial.
- **Implementation Milestones:** Phase 5 (System Services).

#### 5.6.5 `nova-sandboxd` & `xdg-desktop-portal-nova` (Application Sandboxing)
- **Purpose:** Enforce least-privilege sandboxing for third-party and untrusted native components.
- **Technology:** Rust (`nova-sandboxd` policy engine + seccomp/bwrap profiles), C++/Qt 6 (`xdg-desktop-portal-nova`), Flatpak, Bubblewrap (`bwrap`), SELinux.
- **Internal Architecture:** `xdg-desktop-portal-nova` renders native Nova Glass permission dialogs (File Picker, ScreenCast, Camera/Mic, Background Run); `nova-sandboxd` audits active Flatpak overrides and SELinux confinement states for `nova-security`.
- **Dependencies:** `xdg-desktop-portal`, `flatpak`, `bubblewrap`, `libselinux`, `PipeWire`.
- **APIs:** `org.freedesktop.impl.portal.*`, `org.novaos.Sandbox1`.
- **Security Boundaries:** Portals verify peer Flatpak/cgroup app ID via `/proc/<pid>/root/.flatpak-info` or `pidfd`; apps cannot spoof another app's identity.
- **Testing Strategy:** Portal permission denial/grant tests, sandbox escape regression checks (network/filesystem isolation).
- **Implementation Milestones:** Phase 6 (Security & AI).

#### 5.6.6 `nova-syncd` (Cross-Device Synchronization & `NovaDrop`)
- **Purpose:** Synchronize Notes, Contacts, Calendar, Vault blobs (E2EE), clipboard handoff, and peer-to-peer local file transfers (`NovaDrop`).
- **Technology:** Rust, `quinn` (QUIC + TLS 1.3 mutual auth), `mdns-sd`, `zbus`, CalDAV/CardDAV/WebDAV clients.
- **Internal Architecture:** Dual-mode engine:
  1. **Local LAN Mode (`NovaDrop` & Universal Clipboard):** Zero-server mDNS discovery + mutual-TLS QUIC transfer between paired devices running the Nova Companion protocol.
  2. **Cloud/Self-Hosted Sync Mode:** E2EE encrypted blob sync against a user-configured WebDAV/S3/Nova Sync endpoint (no mandatory proprietary cloud lock-in).
- **Dependencies:** `NetworkManager`, `nova-vaultd` (identity keys), `Avahi`/mDNS.
- **APIs:** `org.novaos.Sync1` (`DiscoverPeers`, `SendDrop`, `TriggerSync`, `PairDevice`).
- **Security Boundaries:** **External dependency boundary** — requires paired remote devices or user-configured sync servers. Transfers require explicit device pairing (QR/6-digit SAS verification) and per-transfer user acceptance.
- **Testing Strategy:** Two-node loopback/container QUIC transfer & conflict-resolution tests; TLS certificate pinning tests.
- **Implementation Milestones:** Phase 5 (System Services).

#### 5.6.7 `nova-aid` (AI Desktop Assistant Runtime)
- **Purpose:** Provide privacy-first, context-aware desktop assistance (summarization, Spotlight natural-language queries, system settings help, draft generation).
- **Technology:** Rust daemon + Unix domain socket IPC; pluggable inference backends:
  - **Local Inference Backend (Optional):** `llama.cpp` / Vulkan / CPU or ONNX Runtime running quantized open-weight models downloaded explicitly by the user.
  - **Remote API Backend (Optional):** User-supplied API endpoint/key stored in `nova-vaultd`.
- **Internal Architecture:** Strict **Broker Pattern** — `nova-aid` holds no root privileges and can only invoke declared, user-approved desktop actions (e.g., "open display settings", "summarize selected text") via explicit confirmation cards in `nova-assistant`.
- **Dependencies:** `nova-vaultd` (API keys), `nova-indexd` (optional RAG if user opts in), Vulkan/ROCm/CPU runtime (for local models).
- **APIs:** `org.novaos.AI1` D-Bus + `$XDG_RUNTIME_DIR/novaos/ai.sock` token stream.
- **Security Boundaries:** Disabled or unconfigured by default until user opt-in; prompt-injection defense (model outputs cannot directly execute shell commands or mutate system settings without explicit UI click-confirm).
- **Testing Strategy:** Mock LLM backend integration tests, prompt-injection action-gate unit tests, memory/VRAM limit tests.
- **Implementation Milestones:** Phase 6 (Security & AI).

---

### 5.7 Installer, Live ISO & Public Repositories
- **Purpose:** Package Nova OS into public RPM/Flatpak repositories and produce a bootable UEFI/BIOS Live ISO built on Fedora's native Anaconda installation stack.
- **Technology:** **Anaconda** (`anaconda-core`, `anaconda-webui` over `cockpit-ws`, `anaconda-tui`, `python3-blivet`), Fedora Kickstart (`installer/kickstart/*.ks`, `pykickstart`), Cockpit PatternFly v6 Nova CSS branding (`installer/branding/nova-branding.css`), `lorax` (`livemedia-creator` / `mkksiso` — planned when ISO tooling is installed), `mock` / `createrepo_c`, and post-reboot *Nova Setup Assistant* (Qt 6/QML OOBE).
- **Internal Architecture:** See [INSTALLER_ARCHITECTURE.md](INSTALLER_ARCHITECTURE.md), [INSTALLER_SECURITY.md](INSTALLER_SECURITY.md), and [ADR-0005](decisions/ADR-0005-iso-build-system.md). Storage probing, GPT/ESP/BIOS Boot layout, LUKS2 encryption, Btrfs subvolume creation (`@root`, `@home`, `@var_log`, `@snapshots` with `zstd:1`), and GRUB2/BLS configuration run inside upstream Anaconda + Blivet modules guided by `installer/profiles/nova-default.conf` and `installer/config/nova-installer.conf` rather than an independent Nova partitioner.
- **Dependencies:** `mock`, `lorax`, `pykickstart`, `udisks2`, `cryptsetup`, `btrfs-progs`, `grub2-efi-x64`, `shim-x64`.
- **APIs:** `udisks2` D-Bus API, `systemd-cryptenroll`, `org.novaos.Installer1` internal storage worker socket/D-Bus interface (Polkit/live-root authenticated).
- **Security Boundaries:** All RPMs, repodata (`repomd.xml.asc`), and release ISOs signed with offline/HSM-backed GPG release keys; `nova-installer` authenticates disk destruction actions in live environment and generates unique per-install LUKS2 volume keys and SSH/machine-id entropy.
- **Testing Strategy:** Kickstart syntax validation, `mock` reproducible package builds, automated QEMU/OVMF UEFI boot + automated install-to-virtual-disk smoke test.
- **Implementation Milestones:** Phase 7 (Fedora Distribution), Phase 8 (Installer & ISO), Phase 9 (Testing & Public Beta), Phase 10 (Stable Public Release).

### 5.8 Linux Kernel, Firmware & Boot Strategy
- **Purpose:** Provide the core hardware enablement, DRM/KMS Wayland primitives, Btrfs/LUKS2 storage, SELinux/Lockdown LSMs, and power/thermal subsystem using official stable Fedora release kernels without maintaining a downstream kernel fork.
- **Technology:** Official Fedora `kernel`, `kernel-core`, `kernel-modules`, `kernel-modules-extra`, `linux-firmware`, `microcode_ctl`, `amd-ucode-firmware`, `dracut`, `grub2-efi-x64` / `shim-x64` / `grubby` (BLS), `zram-generator`, and optional `kernel-devel-matched` / `akmods` / `dkms` for external driver builds.
- **Architecture & Policy:** See [KERNEL_ARCHITECTURE.md](KERNEL_ARCHITECTURE.md), [KERNEL_SECURITY.md](KERNEL_SECURITY.md), and [KERNEL_TESTING.md](KERNEL_TESTING.md). Retains >= 3 installed kernels (`installonly_limit`), protects the booted and sole known-good kernels from automatic removal, preserves UEFI Secure Boot + Kernel Lockdown, and documents a read-only Kernel Management inspection view in future `nova-settings`.

---

## 6. Independence vs. External Dependency Classification

To maintain accurate project scoping and prevent false readiness claims, features are separated into **Independently Implementable** vs. **External Hardware / Service / Protocol Dependent**:

### 6.1 Independently Implementable (Self-Contained Software)
Can be developed, unit-tested, and verified in standard Linux/VM CI environments:
- `NovaKit` design system, themes, icons, and branding
- `nova-shell` (Global Menu Bar, Dock, Launchpad, Notification Center, Spotlight UI, OSD)
- KWin plugins for Mission Control, Stage Manager, Virtual Desktops, Hot Corners, and Nova Glass shaders (testable in headless `kwin_wayland --virtual`)
- Native apps: Files, Quick Look, Notes, Vault, Settings framework, Video/Music playback (local files), Security Dashboard UI
- Local services: `nova-indexd`, `nova-vaultd`, `nova-updated` (against local test RPM repos), `nova-backupd` (local Btrfs/loopback targets), `nova-sandboxd` / `xdg-desktop-portal-nova`
- Kickstart + Lorax ISO composition & QEMU virtualized boot/install verification

### 6.2 Dependent on External Hardware, Services, or Upstream Protocols
Require physical hardware, external servers, or third-party ecosystems for full functionality:
- **Trackpad Gestures:** Dependent on physical Precision/libinput multi-touch hardware (synthetic `libinput` replay covers CI, but ergonomic tuning requires real laptops).
- **Multi-Monitor Management:** Dependent on physical GPU outputs (DisplayPort/HDMI/USB-C MST, HiDPI mixed-DPI panels, variable refresh rate).
- **Hardware FDE & TPM2 Unlock:** Dependent on physical TPM 2.0 chips and UEFI firmware (`swtpm` covers CI simulation).
- **GPU-Accelerated Glass Shaders & Video Decode:** Dependent on AMD/Intel/NVIDIA kernel DRM + Mesa/proprietary drivers.
- **Mail & Calendar:** Dependent on external IMAP/SMTP/JMAP/CalDAV/CardDAV mail & calendar providers.
- **Browser Web Compatibility:** Dependent on upstream `qt6-qtwebengine` (Chromium) updates and external websites.
- **AI Desktop Assistant:** Dependent on user-downloaded local model weights + sufficient RAM/GPU/NPU, or external LLM API providers.
- **Cross-Device Synchronization & `NovaDrop`:** Dependent on paired peer devices (Nova Companion apps/other Nova OS hosts) or external WebDAV/sync servers.
- **Application Marketplace (`Nova Store`) & Public Repos:** Dependent on hosted CDN/mirror infrastructure, GPG signing infrastructure, and upstream Fedora/Flathub mirrors.
- **UEFI Secure Boot Out-of-the-Box:** Dependent on Fedora `shim` / Microsoft third-party UEFI CA signing chain for modified kernels or MOK enrollment.

---

## 7. Technical Risks & Unresolved Decisions

The following high-priority risks and open architectural decisions must be resolved in Phases 1–3 before locking downstream implementations:

1. **KWin C++ Plugin ABI Stability (`nova-kwin-bridge`):** `libkwin` internal headers shift across KDE Plasma 6.x releases; requires automated Fedora Rawhide/Branched build checks and minimizing direct `libkwin` surface area in favor of Wayland/D-Bus protocols.
2. **Global Menu Coverage for Non-Qt Applications:** GTK4, Electron, and Flatpak apps vary in `DBusMenu` support; `nova-menubar` must provide graceful fallback behavior and consistent shortcut routing.
3. **KVM/Fedora Runner Availability for Lorax ISO CI:** Standard GitHub-hosted runners may lack nested `/dev/kvm` or Fedora host kernels for `livemedia-creator`; self-hosted KVM-capable Fedora runners vs. containerized `--no-virt` builds remain an infrastructure decision for Phase 7–8.
4. **Bootloader Choice (GRUB2 BLS vs. `systemd-boot`):** Fedora `x86_64` defaults to GRUB2 + BLS with `shimx64.efi` Secure Boot compatibility, whereas `systemd-boot` simplifies BLS snapshot selection; final bootloader decision requires an ADR before Phase 8.
5. **Installer Storage Engine Decision:** Resolved for foundation phase in favor of Fedora's native **Anaconda + `python3-blivet` + `anaconda-webui`** stack (`docs/INSTALLER_ARCHITECTURE.md`) instead of building an independent custom partitioner; Phase 8 ISO composition (`lorax` / `livemedia-creator`) and OOBE handoff remain to be verified end-to-end in QEMU/OVMF.
6. **NVIDIA Proprietary Driver & Wayland Glass Shaders:** Ensuring smooth `nova-effect-glass` rendering and suspend/resume stability across Intel/AMD Mesa and optional user-installed NVIDIA drivers.
7. **`QtWebEngine` Security Maintenance Cadence:** `nova-browser` relies on Fedora's `qt6-qtwebengine` package cadence; timely security backports must be verified in Phase 7/9.
8. **Cross-Device Sync Protocol Scope (`nova-syncd`):** Defining whether mobile/non-Linux companion sync targets open standards only (CalDAV/CardDAV/WebDAV + local LAN `NovaDrop`) or dedicated companion apps in future releases.

---

## 8. Installation Layout & Staging Architecture (Phase 8.2A)

Nova OS binaries, QML modules, assets, and Rust daemons support clean FHS `DESTDIR` staging using `GNUInstallDirs` (defaulting `CMAKE_INSTALL_PREFIX` to `/usr` for distribution builds) with zero hardcoded build-tree or developer home paths when configured with `-DNOVA_USE_BUILD_TREE_PATHS=OFF`:

- **Executables (`${CMAKE_INSTALL_BINDIR}`, e.g. `/usr/bin`):**
  - C++/Qt binaries (`cmake --install`): `nova-shell`, `nova-settings`, `nova-finder`, `nova-terminal`, `nova-preview`, `nova-backup`, `nova-backup-daemon`, `nova-performance`, `nova-performance-daemon`, `nova-security`, `nova-security-daemon`, `nova-updater`, `nova-updater-daemon`.
  - Rust release system daemons (`scripts/stage-rust-daemons.sh`): `nova-backupd`, `nova-perfd`, `nova-securityd`, `nova-updaterd`.
- **QML Modules (`${NOVA_INSTALL_QMLDIR}`, default `${CMAKE_INSTALL_LIBDIR}/qt6/qml`, e.g. `/usr/lib64/qt6/qml/Nova/*`):** `DesignSystem`, `AppKit`, `Dock`, `Launchpad`, `Shell`, `Settings`, `Finder`, `Terminal`, `Preview`, `Performance`, `Security`, `Updater`, `Backup` (installing `qmldir`, `*.qmltypes`, and `qml/*.qml`, excluding static `.a` plugin archives and build `.qrc` maps).
- **Desktop Entries, Icons & Brand Assets:** `.desktop` launchers in `${CMAKE_INSTALL_DATADIR}/applications/`, 12 scalable SVG icons in `${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps/`, wallpapers in `${CMAKE_INSTALL_DATADIR}/novaos/wallpapers/`, `brand-tokens.json` in `${CMAKE_INSTALL_DATADIR}/novaos/`, and docs in `${CMAKE_INSTALL_DOCDIR}`.
- **Development Artifacts (`-DNOVA_INSTALL_DEVEL=OFF` by default):** Static libraries (`*.a`) and C++ headers (`include/nova/...`) are excluded from runtime staging unless explicitly enabled.
- **Runtime Path Resolution (`NovaRuntimePaths`):** Executables and asset directories resolve relocatable install locations (`QCoreApplication::applicationDirPath()`, `$PATH`, `NOVA_INSTALL_BINDIR`/`NOVA_INSTALL_DATADIR`, `/usr/bin`, `/usr/share/novaos`) before optional compile-time development fallbacks (`NOVA_USE_BUILD_TREE_PATHS=ON`).
- **Remaining System Integration Artifacts (Phase 8.2B+):** RPM `.spec` files, D-Bus `.service` files, Polkit `.policy` definitions, Wayland session `.desktop` / SDDM integration, Anaconda staging install rules, and `livesys` Live ISO startup units are not yet installed.
