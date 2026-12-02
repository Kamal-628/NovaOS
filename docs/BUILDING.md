# Nova OS — Build Architecture & Developer Guide

> **Project Status:** Phase 3 (Wayland Desktop Environment — `In development`). `NovaDesignSystem`, `NovaKWinBridge`, `NovaDock`, `NovaLaunchpad`, `nova-shell`, `nova-settings`, Rust service crates, and unit/QML/Wayland tests are in-tree. Compilation requires the Fedora `-devel` packages listed below (`./scripts/check-deps.sh`).

---

## 1. Repository Layout

```text
NovaOS/
├── branding/               # Original SVG logos, brand tokens, Light/Dark wallpapers
├── design-system/          # NovaDesignSystem (C++20/Qt6/QML: Nova.DesignSystem)
├── desktop/                # nova-shell, nova-dock, nova-launchpad, and planned shell modules
├── applications/           # nova-settings (initial app) and planned native apps
├── system/                 # Rust Cargo workspace (nova-updater, nova-security, nova-backup, nova-ai, nova-network, nova-sync)
├── packages/               # Planned RPM .spec files and Flatpak manifests
├── installer/              # Planned nova-installer (Qt6/QML) + LUKS2/Btrfs helpers
├── iso/                    # Planned Fedora Kickstart definitions and Lorax scripts
├── scripts/                # Dependency check, configure, build, test, and run scripts
├── tests/                  # Qt Test, GoogleTest, and QtQuickTest suites
├── docs/                   # Architecture, ADRs, Roadmap, Security, Contributor guides
└── .github/workflows/      # GitHub Actions CI pipelines
```

---

## 2. Host Prerequisites (Fedora Build Workstation)

On Fedora Linux (`x86_64`), inspect what is installed before building:

```bash
./scripts/check-deps.sh
```

To install the required C++20, Qt 6, GoogleTest, and Rust development packages on Fedora:

```bash
sudo dnf5 install -y \
  cmake ninja-build gcc-c++ \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  qt6-qtsvg-devel qt6-qttools-devel gtest-devel \
  rust cargo clippy rustfmt
```

For Phase 3+ KWin compositor plugins, RPM packaging, and ISO builds, additionally install:

```bash
sudo dnf5 install -y \
  kwin-devel wayland-protocols-devel \
  mock rpmdevtools createrepo_c pykickstart lorax \
  qemu-system-x86 edk2-ovmf swtpm
```

> **Safety Rule:** Developers must never install unverified OS packages directly onto their host root filesystem or run experimental `nova-installer` disk commands outside isolated VMs/loopback images.

---

## 3. Planned Build Tiers

### Tier A: Component Iteration (C++ / QML & Rust)
1. **C++ / Qt 6 (`NovaKit`, `nova-shell`, `nova-kwin-plugins`, `apps/*`):**
   - Configured via top-level or per-component `CMakePresets.json` using Ninja.
   - Tested in-tree inside a nested `kwin_wayland --virtual` session without modifying the host desktop.
2. **Rust Services (`services/*`):**
   - Organized as a Cargo workspace (`Cargo.toml` at `services/`).
   - Built with `cargo build` and verified against user-session mock D-Bus buses.

### Tier B: Reproducible RPM Packaging (`mock`)
1. Source tarballs (with vendored Rust crates via `cargo vendor` for offline builds) are packaged using `rpmbuild -bs` into SRPMs.
2. `mock -r nova-x86_64 --rebuild <pkg>.src.rpm` compiles every package inside a clean, network-isolated Fedora chroot.
3. Built RPMs are collected into a local staging directory and indexed with `createrepo_c` + GPG-signed (`repomd.xml.asc`).

### Tier C: Live ISO Composition (Kickstart + Lorax)
1. Validate Kickstart syntax:
   `ksvalidator kickstart/nova-live.ks`
2. Compose bootable `x86_64` Live ISO using Lorax (`livemedia-creator`):
   - Consumes the Fedora base mirror + Nova OS staging DNF repository.
   - Produces `NovaOS-<version>-x86_64.iso` (UEFI + BIOS hybrid) and `SHA256SUMS`.
3. Verify ISO integrity in headless QEMU/KVM + OVMF before publishing artifacts.

---

## 4. Planned GitHub Actions CI/CD Architecture

| Workflow | Trigger | Jobs |
|---|---|---|
| `ci-docs.yml` | PR / Push to `docs/**` | Markdown lint, broken internal link check, ADR numbering check |
| `ci-desktop.yml` | PR / Push to `libs/`, `shell/`, `compositor/`, `apps/` | Fedora container CMake build, `clang-format` check, `ctest`, `QtQuickTest` under `xvfb`/`kwin_wayland --virtual` |
| `ci-services.yml` | PR / Push to `services/` | `cargo fmt --check`, `cargo clippy -- -D warnings`, `cargo test` |
| `ci-rpm.yml` | Tag / Nightly / Packaging PR | SRPM generation + `mock` RPM rebuild + `rpmlint` |
| `ci-iso.yml` | Release Tag / Manual Dispatch | `ksvalidator`, Lorax ISO build (KVM-enabled self-hosted Fedora runner), QEMU/OVMF UEFI boot & installer smoke test |

### CI Runner Constraint (Important Technical Risk)
Standard GitHub-hosted Ubuntu runners may lack Fedora kernel/SELinux host features or `/dev/kvm` availability required for `livemedia-creator` and fast QEMU/KVM ISO verification. ISO builds and KVM boot tests will run on dedicated containerized/self-hosted Fedora KVM runners with ephemeral workspaces and strictly scoped signing secrets.
