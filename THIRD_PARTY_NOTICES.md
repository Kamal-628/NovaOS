# Licensing & Third-Party Attribution

## 1. Repository License Status (Author Confirmation Notes)

Before publishing or packaging RPMs externally, note the current license metadata state across the repository:

1. **Root `LICENSE` file:** Contains the **GNU General Public License Version 2 (GPL-2.0)** license text.
2. **Rust crates (`system/*/Cargo.toml`):** All seven workspace crates (`nova-ai`, `nova-backup`, `nova-network`, `nova-performance`, `nova-security`, `nova-sync`, `nova-updater`) declare `license = "GPL-2.0-or-later"`.
3. **RPM packaging specifications (`packages/rpm/*.spec`):**
   - `packages/rpm/novaos.spec` currently declares `License: GPL-3.0-or-later AND Apache-2.0`.
   - `packages/rpm/nova-release.spec` currently declares `License: GPL-3.0-or-later`.
4. **Source file headers:** Individual C++, QML, Rust, CSS, SVG, and shell source files in this repository do not currently carry per-file copyright or SPDX license headers (`SPDX-License-Identifier`).

**Action for Maintainer Confirmation:** Confirm whether the unified project license should be **GPL-2.0-or-later** (aligning `packages/rpm/*.spec` with `LICENSE` and `system/*/Cargo.toml`) or **GPL-3.0-or-later** (updating `LICENSE` and `system/*/Cargo.toml`), and confirm copyright holder attribution before distribution packaging.

---

## 2. Original Project Assets

Original Nova OS assets created for this repository include:
- Branding logos, application icons, wallpapers, and design tokens in `branding/` (`nova-logo.svg`, `app-*.svg`, `nova-aurora-dark.svg`, `nova-aurora-light.svg`, `brand-tokens.json`).
- C++20/Qt 6/QML components under `design-system/`, `desktop/`, and `applications/`.
- Rust workspace crates under `system/`.
- Integration manifests, Kickstart files, RPM specs, and documentation under `integration/`, `installer/`, `iso/`, `packages/`, `scripts/`, `tests/`, and `docs/`.

Nova OS contains **no** proprietary Apple source code, binaries, trademarks, or proprietary fonts.

---

## 3. Third-Party Components & Dependencies (Not Bundled in Git)

The following external/upstream components are referenced at build time, runtime, or in Live ISO composition on Fedora Linux. They are **not** bundled inside this Git repository and remain licensed under their respective upstream terms:

| Component / Project | Usage in Nova OS | Typical Upstream License |
|---|---|---|
| **Fedora Linux** (`x86_64`) | Base OS packages, toolchain, and Live ISO package set | Various FSF/OSI-approved licenses |
| **Linux Kernel** & `linux-firmware` / microcode | Core kernel, DRM/KMS, Btrfs, dm-crypt, SELinux | `GPL-2.0-only` (kernel) / vendor redistributable firmware |
| **Qt 6** (`qt6-qtbase`, `qt6-qtdeclarative`, `qt6-qtwayland`, `qt6-qtsvg`, `qt6-qttools`) | C++/QML UI framework, Wayland compositor library, QML QuickTest | `LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only` |
| **Wayland** (`wayland-server`, `wayland-scanner`) & **KDE AppMenu protocol XML** | Wayland IPC and `/usr/share/qt6/wayland/protocols/appmenu/appmenu.xml` used at build time | `MIT` / `LGPL-2.1-or-later` |
| **KWin** (`kwin-wayland`) | Target Wayland compositor in live session packaging | `GPL-2.0-or-later` / `LGPL-2.1-or-later` |
| **OpenSSL** (`openssl-libs` / `libcrypto`) | Linked dynamically at build/runtime by `system/nova-backup` | `Apache-2.0` |
| **GoogleTest** (`gtest-devel`) | Optional C++ unit test (`gtest_theme`) | `BSD-3-Clause` |
| **Anaconda / Blivet / Cockpit / PatternFly** | LiveOS installation stack and Web UI styling integration | `GPL-2.0-or-later` / `LGPL-2.1-or-later` / `MIT` |
| **DNF5 / RPM / Polkit / NetworkManager / BlueZ / firewalld / Btrfs-progs / Cryptsetup / PipeWire / SDDM / SELinux** | Host OS system services and tools invoked or queried over D-Bus/CLI | `GPL-2.0-or-later` / `LGPL-2.1-or-later` / `MIT` |
| **Inter**, **Plus Jakarta Sans**, **Noto Sans**, **JetBrains Mono**, **Noto Sans Mono** | Referenced font families in `branding/brand-tokens.json` (loaded from system fonts if installed; not bundled in repo) | `OFL-1.1` / `Apache-2.0` |
| **Contributor Covenant v2.1** | Basis of `CODE_OF_CONDUCT.md` | `CC-BY-4.0` |
