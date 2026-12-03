# Nova OS

**An experimental Fedora-based Linux desktop and distribution project with an original Wayland desktop shell, Qt 6 / QML application suite, and Rust system services.**

> **Project Status: Experimental Pre-Release — Not Ready for Daily Use**
>
> Nova OS is an open-source hobby/experimental Linux desktop project built for exploration, virtual machine testing, and community contribution. Feature development is currently paused at its current practical scope. Some components compile and pass unit/offscreen tests, others are partial foundations, and many planned components remain unimplemented. **Do not install Nova OS on a primary computer.**

---

## Architecture Overview

Nova OS is built on a **Fedora Linux 45 (`x86_64`)** base with strict privilege separation between unprivileged desktop UI components and privileged/inspection system services:

| Layer | Technologies | Role |
|---|---|---|
| Base distribution | Fedora Linux 45 (`x86_64`), Linux kernel, systemd, Btrfs, LUKS2, SELinux | Core OS, kernel/drivers, storage, MAC policy |
| Display & compositor | Wayland, `kwin_wayland`, `Qt6::WaylandCompositor`, `XdgShell`, `XdgDecorationManagerV1`, `org_kde_kwin_appmenu` | Embedded Wayland compositor bridge + KWin D-Bus adapter |
| UI & design system | C++20, Qt 6 (`QtQuick`, `QtQuickControls2`, `QtDBus`, `QtSvg`), QML | `Nova.DesignSystem` (`NovaGlassSurface`, `NovaTheme`, `NovaWindowFrame`) and `Nova.AppKit` |
| Native applications | C++20, Qt 6 / QML | Unprivileged user-session GUI apps and D-Bus service adaptors |
| System services | Rust (`system/` workspace, `std` + `libcrypto`), Polkit, D-Bus | `nova-backupd`, `nova-perfd`, `nova-securityd`, `nova-updaterd` workers |
| Packaging & ISO | CMake `GNUInstallDirs`, RPM `.spec`, Fedora Kickstart, Anaconda Web UI config, Lorax | Staging, RPM packaging, and Live ISO composition |

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the complete architecture specification and [docs/decisions/](docs/decisions/) for Architecture Decision Records.

---

## Screenshots

No verified desktop screenshots are bundled in the repository yet.

| Surface | Status | Preview |
|---|---|---|
| Nova Desktop Shell (`nova-shell` + Dock + Launchpad) | Placeholder — capture pending VM session screenshot | *Screenshot not yet available* |
| Native Applications (`nova-settings`, `nova-finder`, `nova-terminal`) | Placeholder — capture pending VM session screenshot | *Screenshot not yet available* |
| Security, Performance, Backup & Updater Centers | Placeholder — capture pending VM session screenshot | *Screenshot not yet available* |

---

## Feature Status (Honest Breakdown)

Nova OS strictly distinguishes between **implemented foundations**, **partially implemented components**, **planned components**, and **unverified workflows**. See [docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md) for the full 35-item matrix.

### Implemented / Active Foundations (In-Tree, Building, and Tested)
- **Design System & AppKit (`design-system/`):** `Nova.DesignSystem` (`NovaTheme`, `NovaGlassSurface`, `NovaWindowFrame`, buttons, cards, sliders, switches, context menus) and `Nova.AppKit` (`NovaApplication`, `NovaPreferences`, `NovaPolkitHelper`, `NovaRuntimePaths`, `NovaThemeController`, `NovaWallpaperController`, `NovaNotificationClient`).
- **Desktop Shell & Compositor Bridge (`desktop/`):** `nova-shell`, `Nova.Dock`, `Nova.Launchpad`, `nova-kwin-bridge` (`QtWaylandCompositor`, `XdgShell`, `XdgDecorationManagerV1`, `XdgOutputManagerV1`, `AppMenuProtocol`, `DisplayModel`, `KWinDBusClient`), virtual workspaces, basic tiling (`LeftHalf`, `RightHalf`, `Maximized`, `Centered`), Mission Control view, and Application Switcher.
- **Native Applications (`applications/`):**
  - `nova-finder` — local directory browser, List/Grid/Column views, copy/move/rename/trash, Quick Look launch
  - `nova-terminal` — single-window, multi-tab terminal with real Linux `<pty.h>` shell execution
  - `nova-preview` — image, text/code, and PDF (`poppler-utils`) previewer
  - `nova-settings` — 15 configuration pages with `NetworkManager`, `BlueZ`, and `Polkit` D-Bus integration plus appearance persistence
- **Rust Workers & D-Bus Daemons (`system/`, `applications/`):**
  - `nova-performance` + `nova-performance-daemon` + `nova-perfd` — CPU, memory/ZRAM/PSI, thermal, disk, GPU telemetry, and Polkit-gated power profiles
  - `nova-security` + `nova-security-daemon` + `nova-securityd` — read-only security posture dashboard (SELinux, `firewalld`, `lsblk` LUKS2, UEFI/TPM, cached DNF5 updates, Flatpak/`bwrap`/portal checks)
  - `nova-backup` + `nova-backup-daemon` + `nova-backupd` — full/incremental content-addressed backups with OpenSSL `AES-256-GCM` + `PBKDF2-HMAC-SHA256`, symlink containment, retention safety, and restore conflict gating
  - `nova-updater` + `nova-updater-daemon` + `nova-updaterd` — read-only DNF5 update/advisory/GPG inspection, `rpmkeys -K` checks, Btrfs subvolume inspection, and Polkit-gated rollback readiness planning
- **Staging & Packaging Foundations (`integration/`, `packages/`, `installer/`, `iso/`):** CMake `DESTDIR` staging, D-Bus/Polkit/systemd/SDDM/SELinux integration files, RPM `.spec` files, Kickstart configs, Anaconda Web UI config/branding, and Live ISO composition/verification scripts.

### Partially Implemented / Foundation Only
- **Global Menu Bar:** `org_kde_kwin_appmenu` protocol listener and system menus exist; full `com.canonical.dbusmenu` tree ingestion is not implemented.
- **Software Updates & Rollback:** Read-only inspection and rollback planning work; unattended offline `dnf5` execution, live snapshot switching, and BLS boot-entry edits are not enabled.
- **Backup Scheduling:** Manual backup/restore and schedule config saving exist; automatic background host timers and `udisks2` hot-plug triggers are not active by default.
- **Security Center:** Strictly read-only inspection; live firewall rule editing and per-app portal revocation are not implemented.

### Planned (Not Implemented)
- Native applications: `nova-browser`, `nova-mail`, `nova-calendar`, `nova-notes`, `nova-photos`, `nova-music`, `nova-video`, `nova-store`, `nova-vault`, `nova-assistant`
- Desktop shell overlays: `nova-controlcenter`, `nova-notifications`, `nova-spotlight`, `nova-osd`
- Native KWin C++ effects: `nova-effect-glass` (Kawase blur), `nova-effect-stagemanager`, `nova-effect-hotcorners`, `libinput` trackpad gestures
- Rust background daemons beyond placeholder crates: `nova-indexd`, `nova-vaultd`, `nova-sandboxd` / `xdg-desktop-portal-nova`, `nova-syncd` (`NovaDrop`), `nova-aid`
- Hosted public DNF/Flatpak mirror CDN infrastructure

### Unverified in Live Environments
- End-to-end Live ISO graphical boot in QEMU/OVMF and VirtualBox (must be tested per release)
- Full Anaconda Web UI installation onto a virtual or physical disk with LUKS2 + Btrfs subvolumes
- Physical hardware matrix (multi-touch trackpads, external multi-monitor hot-plug, Wi-Fi/Bluetooth chipsets, hybrid NVIDIA GPUs, suspend/resume, physical TPM 2.0)

---

## Repository Directory Structure

```text
NovaOS/
├── .github/            # CI workflow, issue templates, and PR template
├── applications/       # Native Qt 6 / QML apps and C++ D-Bus daemon adaptors
├── branding/           # Original Nova SVG icons, logos, aurora wallpapers, brand tokens
├── design-system/      # Nova.DesignSystem and Nova.AppKit C++20/QML libraries
├── desktop/            # nova-shell, Nova.Dock, Nova.Launchpad, and nova-kwin-bridge
├── docs/               # Architecture, ADRs, feature matrix, ISO/VM guide, release notes
├── installer/          # Anaconda configs, Web UI CSS branding, profiles, and Kickstarts
├── integration/        # D-Bus services/policies, Polkit actions, systemd units, SELinux, SDDM
├── iso/                # Live ISO Containerfile, dracut/GRUB configs, build/verify/QEMU scripts
├── packages/           # RPM .spec files, mock config, RPM build and local repo scripts
├── scripts/            # Dependency check, configure, build, test, staging, and run scripts
├── system/             # Rust Cargo workspace (nova-*d workers and placeholder crates)
└── tests/              # Qt Test, GoogleTest, QtQuickTest, and nested Wayland tests
```

---

## Hardware Requirements & Compatibility Notes

- **Target Architecture:** `x86_64` only.
- **Virtual Machine Minimum (Recommended for Testing):**
  - 2+ vCPUs (KVM hardware virtualization recommended)
  - 3 GiB RAM minimum (4 GiB recommended)
  - 24+ GiB virtual disk if testing installation
  - UEFI (OVMF) firmware
- **Compatibility Notes:** Physical laptop/desktop peripherals (Wi-Fi/Bluetooth adapters, precision trackpads, hybrid Intel/NVIDIA GPUs, external Thunderbolt/DisplayPort docks, and TPM 2.0 chips) have **not** been broadly validated. Proprietary NVIDIA drivers and patented multimedia codecs are not bundled.

---

## Build Instructions (Fedora Linux Developers)

Nova OS is developed and tested on **Fedora Linux (`x86_64`)** (reference host: Fedora 45).

1. **Inspect build dependencies:**
   ```bash
   ./scripts/check-deps.sh
   ```
   Install core C++/Qt 6/Rust/test packages if missing:
   ```bash
   sudo dnf5 install -y \
     cmake ninja-build gcc-c++ \
     qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
     qt6-qtsvg-devel qt6-qttools-devel wayland-devel gtest-devel \
     rust cargo clippy rustfmt openssl-devel \
     dbus-daemon poppler-utils python3-kickstart checkpolicy policycoreutils
   ```
2. **Build C++ components and Rust workspace (limit parallelism to 2 on 8 GiB RAM machines):**
   ```bash
   ./scripts/configure.sh dev-debug
   cmake --build --preset dev-debug --parallel 2
   cargo build --manifest-path system/Cargo.toml --jobs 2
   ```
3. **Run automated tests:**
   ```bash
   cargo test --manifest-path system/Cargo.toml --all --jobs 2
   QT_QPA_PLATFORM=offscreen ctest --preset dev-debug -j 1 --output-on-failure
   ```
4. **Validate release staging (`DESTDIR` install + offline Rust daemon staging):**
   ```bash
   ./scripts/validate-staging.sh --jobs 2
   ```
5. **Run the desktop shell (experimental nested/desktop preview):**
   ```bash
   ./scripts/run-shell.sh
   ```

See [docs/BUILDING.md](docs/BUILDING.md), [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md), and [docs/TESTING.md](docs/TESTING.md) for details.

---

## Building the Live ISO

> Note: Building the Live ISO requires `rpm-build`, `createrepo_c`, `lorax`, `livemedia-creator`, `pykickstart`, `mock`, and network access to Fedora repositories, or an isolated container using `iso/Containerfile.fedora`.

1. **Validate Kickstart and RPM specs:**
   ```bash
   ./installer/scripts/validate-kickstart.sh
   ./packages/rpm/validate-specs.sh
   ```
2. **Build RPMs, local DNF repository, and Live ISO (or use `--container`):**
   ```bash
   ./packages/rpm/build-rpms.sh --jobs 2
   ./packages/rpm/create-local-repo.sh
   ./iso/scripts/build-live-iso.sh --dry-run
   ./iso/scripts/build-live-iso.sh
   ```
3. **Verify ISO structure (read-only):**
   ```bash
   ./iso/scripts/verify-live-iso.sh --iso build/iso/NovaOS-Live-x86_64.iso
   ```

Full instructions are in [docs/ISO_AND_VM_TESTING.md](docs/ISO_AND_VM_TESTING.md).

---

## Testing in QEMU or VirtualBox

Use the non-destructive QEMU helper (creates an ephemeral QCOW2 image in `/tmp` and removes it on exit):

```bash
./iso/scripts/test-iso-qemu.sh --iso <path-to-NovaOS-Live-x86_64.iso> --display gtk
```

For **VirtualBox**, create a Fedora (64-bit) VM with **4096 MB RAM**, **2+ CPUs**, **EFI enabled**, **`VMSVGA` graphics**, and attach the ISO to the optical drive. See [docs/ISO_AND_VM_TESTING.md](docs/ISO_AND_VM_TESTING.md) for step-by-step instructions.

---

## Installation Safety Warnings

- **Do not install Nova OS on a primary machine or any disk with irreplaceable data.**
- **Do not run Kickstart or installer scripts against real host block devices.**
- Always verify ISO checksums (`sha256sum -c SHA256SUMS`) and test inside an isolated VM first.

---

## GitHub Releases

Pre-release Live ISO downloads (`NovaOS-Live-x86_64.iso`) and matching `SHA256SUMS` files appear under the repository's **GitHub Releases** page:

- **Repository:** [Kamal-628/NovaOS](https://github.com/Kamal-628/NovaOS)
- **Releases:** [github.com/Kamal-628/NovaOS/releases](https://github.com/Kamal-628/NovaOS/releases)
- **Experimental Preview Release (`v0.1.0-alpha`):** [github.com/Kamal-628/NovaOS/releases/tag/v0.1.0-alpha](https://github.com/Kamal-628/NovaOS/releases/tag/v0.1.0-alpha)
- **Release Notes:** [docs/RELEASE_NOTES.md](docs/RELEASE_NOTES.md)

The 2+ GB ISO image is distributed exclusively as a GitHub Release asset and is **never** committed to Git history.

---

## Known Limitations

- Experimental software; many components in [docs/FEATURE_MATRIX.md](docs/FEATURE_MATRIX.md) are `Planned` or `In development`.
- Live ISO graphical boot and full Anaconda installation in QEMU/VirtualBox require manual VM verification per release.
- Hardware-dependent features (Wi-Fi/Bluetooth hardware, trackpad gestures, multi-monitor physical layout, TPM 2.0, GPU acceleration) are not validated across broad hardware matrices.
- Running `tst_wayland_session` in parallel under `QT_QPA_PLATFORM=offscreen` can hit a `QtWaylandCompositor` teardown race during simulated client `SIGKILL`; run with `ctest -j 1` or standalone.

---

## Contributing

Contributions, bug reports, packaging fixes, and VM test feedback are welcome! Please read [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), and [SECURITY.md](SECURITY.md) before submitting issues or pull requests.

---

## License & Third-Party Attribution

- **Repository License:** See [LICENSE](LICENSE) (GNU General Public License v2.0 text; Rust crates under `system/*/Cargo.toml` specify `GPL-2.0-or-later`). Note: `packages/rpm/novaos.spec` and `packages/rpm/nova-release.spec` currently list `GPL-3.0-or-later` pending maintainer license alignment.
- **Third-Party Attribution:** See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for details on Fedora Linux, Linux kernel, Qt 6, Wayland/KWin, OpenSSL, Anaconda, and system font dependencies (none of which are bundled in this repository).
