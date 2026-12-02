# Nova OS — Development Roadmap

> **Overview:** Development is organized into **10 sequential, independently testable phases**. A phase must satisfy all exit criteria and automated verification gates before the subsequent phase is declared complete.

---

## Phase 1: Architecture and Design System
- **Goal:** Finalize system architecture, repository scaffolding, CI checks, and the `NovaKit` UI design system & visual identity.
- **Key Deliverables:**
  - Architecture docs and ADRs (`docs/` — **Completed & Maintained**)
  - Original Nova OS branding assets (`branding/`: SVG logos, app icons, Light/Dark aurora wallpapers, brand tokens — **Implemented**)
  - `Nova.DesignSystem` (`design-system/`: `NovaTheme` with reduced-motion & UI scale tokens, `NovaGlassSurface` with lazy `MultiEffect` shadow, `NovaWindowFrame` drag/resize/tiling chrome, `NovaContextMenu`, `NovaSwitch`, `NovaSlider`, `NovaSegmentedControl`, `NovaButton`, `NovaCard`, `NovaTextField` — **Implemented**)
  - GitHub Actions CI workflow for C++20/Qt6 builds, Rust `cargo test`/`clippy`, and formatting (`ci.yml` — **Implemented**)
- **Independent Verification Gate:**
  - `NovaKit` gallery application builds cleanly on Fedora container in CI and passes `QtQuickTest` + offscreen theme contrast/accessibility checks.

## Phase 2: Desktop Shell
- **Goal:** Build a functional, standalone `nova-shell` with core spatial chrome.
- **Key Deliverables:**
  - Global menu bar (`nova-shell`: active app title, window/space menus, `org_kde_kwin_appmenu` protocol listener, `UPower`/`NetworkManager`/display/clock indicators — **In development**)
  - `nova-dock` (`Nova.Dock`: SVG icons, hover magnification, live Wayland running counts, right-click context menu, keyboard nav — **In development**)
  - `nova-launchpad` (`Nova.Launchpad`: XDG `.desktop` app scanning, category pills, search & keyboard nav — **In development**)
  - `nova-controlcenter` & `nova-osd` — **Planned**
  - `nova-notifications` & `nova-spotlight` — **Planned**
- **Independent Verification Gate:**
  - `tst_shell_models`, `nova_qml_tests`, and `tst_wayland_session` launch and test `DockModel`, `LauncherModel`, QML components, and real Wayland client sessions cleanly.

## Phase 3: Window Management and Desktop Integration
- **Goal:** Implement compositor integration, workspace management, tiling, Mission Control, and multi-monitor awareness.
- **Key Deliverables:**
  - `nova-kwin-bridge` (`KWinDBusClient` + `NovaWaylandServer` on `Qt6::WaylandCompositor` + `XdgShell` + `XdgDecorationManagerV1` + `AppMenuProtocol` — **In development**)
  - Mission Control (`MissionControlView.qml`), Application Switcher (`AppSwitcherOverlay.qml`), Virtual Desktop Spaces, Window Tiling (`LeftHalf`, `RightHalf`, `Maximized`, `Centered`), Fullscreen handling, and Crash Recovery — **In development**
  - `DisplayModel` (`QGuiApplication::screens()` multi-monitor & DPR tracking — **In development**)
  - KWin-native C++ effects (`nova-effect-glass` Kawase blur, `nova-effect-stagemanager`, `nova-effect-hotcorners`, `libinput` gestures) — **Planned** (requires `kwin-devel` / `kwin_wayland` host packages)
- **Independent Verification Gate:**
  - Automated `kwin_wayland --virtual` multi-output tests validating space switching, Stage Manager grouping, hot-corner D-Bus triggers, synthetic gesture replay, and shader frame-time budgets (<4ms pass on reference GPU).

## Phase 4: Native Applications
- **Goal:** Deliver the first-party native application suite in C++20 / Qt 6 / QML using `NovaAppKit`.
- **Key Deliverables:**
  - `NovaAppKit` (`Nova.AppKit` shared app window, toolbar, dialogs, `QSettings` preferences, and D-Bus notification client) *(In development)*
  - `nova-settings` (15 configuration pages + `org.freedesktop.NetworkManager`/`org.bluez`/`org.freedesktop.PolicyKit1` D-Bus management + `org.novaos.Shell1` appearance sync) *(In development)*
  - `nova-finder` (directory browsing, mounted volumes, List/Grid/Column views, search, Trash, confirmed delete, Quick Look handoff) *(In development)*
  - `nova-terminal` (real Linux `<pty.h>` multi-tab shell sessions, search, clipboard, preferences) *(In development)*
  - `nova-preview` (image, PDF via `poppler-utils`, and text/code previewer with metadata and zoom) *(In development)*
  - `nova-browser` (`QtWebEngine` + content blocker + hardware decode) *(Planned)*
  - `nova-mail` & `nova-calendar` (IMAP/SMTP/JMAP, CalDAV/CardDAV) *(Planned)*
  - `nova-notes`, `nova-photos`, `nova-music`, `nova-video`, `nova-vault` UI, `nova-store` UI *(Planned)*
- **Independent Verification Gate:**
  - Per-application unit tests (`tst_app_ecosystem`), `QtQuickTest` UI suite (`nova_qml_tests`), Quick Look parser fuzzing inside `bwrap`, and browser/mail HTML isolation tests.

## Phase 5: System Services
- **Goal:** Implement memory-safe Rust background & privileged daemons and connect native apps to them via D-Bus / Unix sockets.
- **Key Deliverables:**
  - `nova-indexd` (Spotlight indexer + sandboxed extractors) wired to `nova-spotlight` and `nova-files`
  - `nova-performance` / `nova-perfd` + `nova-performance-daemon` (hardware CPU/memory/ZRAM/PSI/GPU/thermals & Polkit-gated PowerProfiles/`tuned` monitor over `org.novaos.Performance1` D-Bus) *(In development)*
  - `nova-vaultd` (`org.freedesktop.secrets` + Argon2id/XChaCha20-Poly1305) wired to `nova-vault`, `nova-browser`, and `nova-mail`
  - `nova-updater` / `nova-updaterd` + `nova-updater-daemon` (DNF5 update/advisory/GPG-trust inspection, Btrfs layout/retention/rollback readiness, and Polkit-gated recovery plan over `org.novaos.Updater1`; unattended offline commits & BLS switching planned) *(In development)*
  - `nova-backup` / `nova-backupd` + `nova-backup-daemon` (AES-256-GCM encrypted full/incremental backups, destination discovery, conflict-safe point-in-time restore, retention protection, and `org.novaos.Backup1` D-Bus/Polkit backend; host timer installation & hot-plug triggers planned) *(In development)*
  - `nova-syncd` (`NovaDrop` mDNS/QUIC peer transfer + E2EE sync) wired to `nova-files` and `nova-notes`
- **Independent Verification Gate:**
  - `cargo test` suite with mock D-Bus buses, `zbus` contract tests, Spotlight <50ms query benchmark, and VM test proving `nova-updated` rollback after simulated failed boot.

## Phase 6: Security and AI
- **Goal:** Harden OS boundaries, complete sandboxing/portal enforcement, security dashboard, FDE/TPM2 integration, and privacy-first AI assistant.
- **Key Deliverables:**
  - `xdg-desktop-portal-nova` & `nova-sandboxd` (Flatpak/bwrap/SELinux inspection and permission dialogs)
  - `nova-selinux` targeted policy extensions for Nova daemons
  - `nova-security` dashboard (`firewalld`, SELinux, LUKS2/TPM2/Secure Boot status, cached DNF5 updates, Flatpak/bwrap/Portal sandboxing via `org.novaos.Security1` & `nova-securityd`) *(In development)*
  - `nova-aid` & `nova-assistant` (pluggable local Vulkan/CPU or user-API inference with strict action-confirmation gates)
- **Independent Verification Gate:**
  - Sandbox escape / portal spoof tests, SELinux enforcing-mode audit (`ausearch -m AVC` clean during full desktop session), and AI prompt-injection action-gate tests.

## Phase 7: Fedora Distribution
- **Goal:** Package the entire Nova OS stack as reproducible RPMs and Flatpaks in signed public repositories.
- **Key Deliverables:**
  - RPM `.spec` files for every `nova-*` package, `nova-branding`, `nova-release`, and `nova-selinux`
  - `mock` build configs (`nova-x86_64.cfg`) and GitHub Actions RPM pipeline
  - Public DNF repository metadata (`createrepo_c` + GPG signing) and `NovaHub` Flatpak remote schema
  - `nova-greeter` (SDDM Wayland session integration) and Plymouth boot splash
  - Kernel baseline integration ([KERNEL_ARCHITECTURE.md](KERNEL_ARCHITECTURE.md), [KERNEL_SECURITY.md](KERNEL_SECURITY.md)): verify Fedora `kernel` / `linux-firmware` / `microcode_ctl` / `dracut` / BLS multi-kernel retention (`installonly_limit >= 3`), plus read-only Kernel Management inspection in `nova-settings`
- **Independent Verification Gate:**
  - Clean `mock` build of 100% of Nova RPMs from source tarballs with zero network access during build; `dnf5 install @nova-desktop` succeeds cleanly onto a minimal Fedora base VM.

## Phase 8: Installer and ISO
- **Goal:** Deliver a bootable `x86_64` Live ISO using Fedora's native **Anaconda Web UI**, **Blivet**, **Kickstart**, and **Lorax** stack with LUKS2 FDE and Nova Btrfs subvolumes (`@root`, `@home`, `@var_log`, `@snapshots`), followed by post-install *Nova Setup Assistant* (OOBE).
- **Key Deliverables:**
  - CMake `GNUInstallDirs` runtime staging foundation, relocatable path resolution (`NovaRuntimePaths`), offline Rust daemon release staging (`scripts/stage-rust-daemons.sh`), and staging validation (`scripts/validate-staging.sh`, `tst_staging`) — *implemented (Phase 8.2A)*
  - Installer architecture & safety model ([INSTALLER_ARCHITECTURE.md](INSTALLER_ARCHITECTURE.md), [INSTALLER_SECURITY.md](INSTALLER_SECURITY.md)), Anaconda profile/drop-in/Web UI branding/opener (`installer/`), `nova-live.ks` & `nova-install.ks`, and non-destructive validation tests (`tst_installer`) — *foundation implemented*
  - D-Bus `.service`, Polkit `.policy`, Wayland session `.desktop`, RPM `.spec` packaging, Lorax (`livemedia-creator` / `mkksiso`) Live ISO build scripts (requires installing `lorax`, `livemedia-creator`, `mock`), and *Nova Setup Assistant* OOBE integration — *planned (Phase 8.2B+)*
  - GitHub Actions automated ISO build + checksum/GPG artifact publication — *planned*
- **Independent Verification Gate:**
  - Headless **QEMU/KVM + OVMF** automated boot of Live ISO → reaches live `nova-shell` desktop → runs Anaconda Web UI (`anaconda-webui`) / VM Kickstart onto virtual NVMe disk with LUKS2 + Btrfs (`@root`, `@home`, `@var_log`, `@snapshots`) → reboots cleanly into installed system. *(Not yet met; no Live ISO has been built or booted yet.)*

## Phase 9: Testing and Public Beta
- **Goal:** Validate real-world hardware compatibility, performance, security posture, and public upgrade paths.
- **Key Deliverables:**
  - Hardware Compatibility Matrix testing ([KERNEL_TESTING.md](KERNEL_TESTING.md): Intel/AMD CPUs & iGPUs, hybrid NVIDIA opt-in, precision trackpads, Wi-Fi/BT chipsets, suspend/resume, thermals, multi-monitor external displays, TPM2, and multi-kernel BLS recovery)
  - Public Beta ISO release & public DNF/Flatpak mirror load testing
  - External security audit of `nova-vaultd`, `nova-updated`, `nova-sandboxd`, and Polkit policies
  - Automated crash/bug triage workflow (opt-in diagnostic bundle generator, zero silent telemetry)
- **Independent Verification Gate:**
  - Zero critical/blocker bugs (boot failure, data loss, privilege escalation, compositor crash loops) across beta test matrix; 100% passing upgrade-and-rollback soak tests.

## Phase 10: Stable Public Release
- **Goal:** Release **Nova OS 1.0** with long-term maintenance, security advisory workflow, and reproducible builds.
- **Key Deliverables:**
  - Signed Nova OS 1.0 Live ISO + SHA256SUMS + GPG verification guide
  - Public DNF repositories (`nova-1.0`, `nova-1.0-updates`) and `NovaHub` Flatpak catalog
  - Published security advisory process, release notes, and Fedora rebase cadence plan
- **Independent Verification Gate:**
  - Signed release artifacts verified on clean hardware & VMs, public mirror sync check, and zero P0/P1 open issues.
