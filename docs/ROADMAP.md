# Nova OS — Development Roadmap

> **Overview:** Development is organized into **10 sequential, independently testable phases**. A phase must satisfy all exit criteria and automated verification gates before the subsequent phase is declared complete.

---

## Phase 1: Architecture and Design System
- **Goal:** Finalize system architecture, repository scaffolding, CI checks, and the `NovaKit` UI design system & visual identity.
- **Key Deliverables:**
  - Architecture docs and ADRs (`docs/` — **In Progress / Current Phase**)
  - Original Nova OS branding assets (vector logo, geometric icon theme `nova-icons`, open-source typography config, default wallpapers)
  - `NovaKit` (`libnovakit` + `org.novaos.kit` QML module): color/glass tokens, `NovaWindow`, unified toolbar, sidebar, buttons, sheets, `DBusMenu` export helper
  - GitHub Actions CI workflow for C++20/Qt6 builds, Rust `cargo test`/`clippy`, and clang-format/linting
- **Independent Verification Gate:**
  - `NovaKit` gallery application builds cleanly on Fedora container in CI and passes `QtQuickTest` + offscreen theme contrast/accessibility checks.

## Phase 2: Desktop Shell
- **Goal:** Build a functional, standalone `nova-shell` running on `kwin_wayland` with core spatial chrome.
- **Key Deliverables:**
  - `nova-menubar` (global menu bar via `org_kde_kwin_appmenu` + `DBusMenu`, system tray/status bar)
  - `nova-dock` (animated dock, pinned apps, running state tracking, window preview popups)
  - `nova-launchpad` (fullscreen app launcher grid)
  - `nova-controlcenter` & `nova-osd` (UI surfaces backed initially by mock/standard `UPower`/`NetworkManager`/`PipeWire` bindings)
  - `nova-notifications` & `nova-spotlight` (notification drawer + UI shell)
- **Independent Verification Gate:**
  - Headless `kwin_wayland --virtual` CI test launches `nova-shell`, opens a `NovaKit` test window, verifies global menu registration, dock running indicator, notification delivery, and clean shutdown without leaks/crashes.

## Phase 3: Window Management and Desktop Integration
- **Goal:** Implement KWin compositor plugins for spatial multitasking, gestures, shaders, and multi-monitor workflows.
- **Key Deliverables:**
  - `nova-kwin-bridge` ABI isolation layer
  - `nova-effect-glass` (Kawase backdrop blur + specular border shader)
  - `nova-effect-missioncontrol` & Virtual Desktops (Spaces strip + exposé)
  - `nova-effect-stagemanager` (active window group + left thumbnail rail)
  - `nova-effect-hotcorners` & `nova-gestures` (3/4-finger `libinput` swipe/pinch mapping)
  - Multi-monitor hot-plug, per-display fractional scaling, and display arrangement persistence
- **Independent Verification Gate:**
  - Automated `kwin_wayland --virtual` multi-output tests validating space switching, Stage Manager grouping, hot-corner D-Bus triggers, synthetic gesture replay, and shader frame-time budgets (<4ms pass on reference GPU).

## Phase 4: Native Applications
- **Goal:** Deliver the first-party native application suite in C++20 / Qt 6 / QML using `NovaKit`.
- **Key Deliverables:**
  - `nova-files` (Finder-equivalent) + `nova-quicklook` (`bwrap`-sandboxed preview workers)
  - `nova-settings` (System Settings modular shell)
  - `nova-browser` (`QtWebEngine` + content blocker + hardware decode)
  - `nova-mail` & `nova-calendar` (IMAP/SMTP/JMAP, CalDAV/CardDAV)
  - `nova-notes` & `nova-photos`
  - `nova-music` & `nova-video` (PipeWire + GStreamer + MPRIS2)
  - `nova-vault` UI & `nova-store` UI
- **Independent Verification Gate:**
  - Per-application unit tests, `QtQuickTest` UI suite, Quick Look parser fuzzing inside `bwrap`, and browser/mail HTML isolation tests.

## Phase 5: System Services
- **Goal:** Implement memory-safe Rust background & privileged daemons and connect native apps to them via D-Bus / Unix sockets.
- **Key Deliverables:**
  - `nova-indexd` (Spotlight indexer + sandboxed extractors) wired to `nova-spotlight` and `nova-files`
  - `nova-vaultd` (`org.freedesktop.secrets` + Argon2id/XChaCha20-Poly1305) wired to `nova-vault`, `nova-browser`, and `nova-mail`
  - `nova-updated` (offline `dnf5` + Btrfs pre/post snapshots + BLS rollback) wired to `nova-settings`
  - `nova-backupd` (automated Btrfs snapshots + encrypted external/network backups) wired to `nova-backup`
  - `nova-syncd` (`NovaDrop` mDNS/QUIC peer transfer + E2EE sync) wired to `nova-files` and `nova-notes`
- **Independent Verification Gate:**
  - `cargo test` suite with mock D-Bus buses, `zbus` contract tests, Spotlight <50ms query benchmark, and VM test proving `nova-updated` rollback after simulated failed boot.

## Phase 6: Security and AI
- **Goal:** Harden OS boundaries, complete sandboxing/portal enforcement, security dashboard, FDE/TPM2 integration, and privacy-first AI assistant.
- **Key Deliverables:**
  - `xdg-desktop-portal-nova` & `nova-sandboxd` (Flatpak/bwrap/SELinux inspection and permission dialogs)
  - `nova-selinux` targeted policy extensions for Nova daemons
  - `nova-security` dashboard (`firewalld`, SELinux, LUKS2/TPM2 status, app permissions)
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
- **Independent Verification Gate:**
  - Clean `mock` build of 100% of Nova RPMs from source tarballs with zero network access during build; `dnf5 install @nova-desktop` succeeds cleanly onto a minimal Fedora base VM.

## Phase 8: Installer and ISO
- **Goal:** Deliver a bootable `x86_64` Live ISO and custom graphical installer supporting LUKS2 FDE and Btrfs subvolumes.
- **Key Deliverables:**
  - `kickstart/nova-live.ks` and Lorax (`livemedia-creator`) build scripts
  - `nova-installer` (Qt 6/QML graphical installer + storage/LUKS2/Btrfs/TPM2 backend + Setup Assistant OOBE)
  - GitHub Actions automated ISO build + checksum/GPG artifact publication
- **Independent Verification Gate:**
  - Headless **QEMU/KVM + OVMF** automated boot of Live ISO → reaches live `nova-shell` desktop → runs automated `nova-installer` onto virtual NVMe disk with LUKS2 + Btrfs → reboots cleanly into installed system.

## Phase 9: Testing and Public Beta
- **Goal:** Validate real-world hardware compatibility, performance, security posture, and public upgrade paths.
- **Key Deliverables:**
  - Hardware Compatibility Matrix testing (Intel/AMD laptops, precision trackpads, Wi-Fi/BT chipsets, multi-monitor USB-C docks, TPM2)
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
