# Nova OS v0.1.0-alpha — Experimental Community Preview

Nova OS is an experimental Fedora-based community Linux desktop project published for learning, experimentation, evaluation and community feedback.

IMPORTANT:
- This is experimental software, not a production-ready operating system.
- Boot, installer and hardware compatibility have not been fully verified.
- Unexpected failures, incomplete features and bugs are possible.
- Test in a virtual machine first.
- Do not use as your primary operating system.
- Do not install on a computer containing important data without a complete backup.
- Downloading and testing this preview is voluntary.

Community contributions and bug reports are welcome.

---

## Overview

This initial public release publishes the Nova OS source tree, build/staging scripts, RPM specifications, Kickstart configurations, and automated unit/QML/Wayland tests for contributors and VM testers.

### Highlights in This Release

- **Wayland Desktop Shell & Compositor Bridge (`desktop/`):**
  - `nova-shell` with global menu bar foundation, `Nova.Dock`, `Nova.Launchpad`, virtual desktop workspaces, window tiling (`LeftHalf`, `RightHalf`, `Maximized`, `Centered`), Mission Control view, and Application Switcher.
  - `nova-kwin-bridge` providing an embedded `Qt6::WaylandCompositor` (`XdgShell`, `XdgDecorationManagerV1`, `XdgOutputManagerV1`, `org_kde_kwin_appmenu` protocol listener) plus KWin D-Bus adapter.
- **Design System & AppKit (`design-system/`):**
  - `Nova.DesignSystem` (`NovaTheme`, `NovaGlassSurface`, `NovaWindowFrame`, buttons, cards, sliders, switches, context menus).
  - `Nova.AppKit` (`NovaApplication`, `NovaPreferences`, `NovaPolkitHelper`, `NovaRuntimePaths`, `NovaThemeController`, `NovaWallpaperController`, `NovaNotificationClient`).
- **Native Qt 6 / QML Applications (`applications/`):**
  - `nova-finder` (local file browser, list/grid/column views, Trash/copy/move/rename, Quick Look handoff)
  - `nova-terminal` (real Linux `<pty.h>` multi-tab shell terminal)
  - `nova-preview` (image, PDF via `poppler-utils`, and text/code previewer)
  - `nova-settings` (15 settings pages + NetworkManager & BlueZ D-Bus backends + Polkit integration + appearance sync)
  - `nova-performance` + `nova-performance-daemon` + Rust `nova-perfd`
  - `nova-security` + `nova-security-daemon` + Rust `nova-securityd`
  - `nova-backup` + `nova-backup-daemon` + Rust `nova-backupd` (OpenSSL `AES-256-GCM` / `PBKDF2-HMAC-SHA256`)
  - `nova-updater` + `nova-updater-daemon` + Rust `nova-updaterd` (read-only DNF5/RPM/Btrfs inspection & rollback readiness)
- **Distribution, Staging & Packaging Foundations (`integration/`, `packages/`, `installer/`, `iso/`):**
  - CMake `GNUInstallDirs` staging (`validate-staging.sh`), D-Bus activation/policy files, Polkit policies, systemd user units, SELinux `.te`/`.fc` policy, SDDM/Wayland session files, RPM `.spec` files, Anaconda Web UI config/branding, Kickstart files, and Live ISO composition/verification scripts.

---

## Known Limitations & Unverified Functionality

1. **Not Production Ready:** Many planned components in [FEATURE_MATRIX.md](FEATURE_MATRIX.md) remain `Planned` (`nova-browser`, `nova-mail`, `nova-calendar`, `nova-notes`, `nova-photos`, `nova-music`, `nova-video`, `nova-store`, `nova-vault`/`nova-vaultd`, `nova-indexd`, `nova-sandboxd`/`xdg-desktop-portal-nova`, `nova-syncd`, `nova-aid`, `nova-controlcenter`, `nova-notifications`, `nova-spotlight`, and native `libkwin` C++ effects such as Stage Manager, Hot Corners, and Kawase blur).
2. **ISO Boot & Anaconda Install Verification:** Live ISO end-to-end graphical boot and full Anaconda installation inside QEMU/OVMF or VirtualBox must be verified for each published ISO release; do not assume bare-metal hardware compatibility.
3. **Read-Only / Foundation Scopes in Daemons:**
   - `nova-security` is a read-only security posture dashboard (no live firewall rule editing or per-app portal revocation).
   - `nova-updater` performs read-only DNF5 update/advisory/GPG inspection and Btrfs rollback readiness planning; unattended offline DNF5 commits and BLS boot-entry switching are not yet enabled.
   - `nova-backup` supports manual/on-demand encrypted backup and restore; background systemd user timer scheduling and `udisks2` hot-plug triggers are not active by default.
4. **Parallel CTest Under Offscreen Wayland:** Running `tst_wayland_session` concurrently with other heavy tests under `QT_QPA_PLATFORM=offscreen` can encounter a `QtWaylandCompositor` `ClientBuffer::sendRelease()` teardown race when simulating `SIGKILL` on a client; running `tst_wayland_session` standalone or with `ctest -j 1` passes reliably.
5. **Hardware-Dependent Features:** Trackpad multi-touch gestures, multi-monitor physical arrangement, hardware TPM 2.0 sealing, Wi-Fi/Bluetooth chipsets, and GPU-specific acceleration depend on host hardware and drivers.

---

## Release Asset & Checksum Instructions

When downloading the Live ISO from **GitHub Releases**:

- **Expected asset filename:** `NovaOS-Live-x86_64.iso`
- **Checksum file:** `SHA256SUMS`

Verify the downloaded ISO before booting in a VM:

```bash
sha256sum -c SHA256SUMS
```

See [ISO_AND_VM_TESTING.md](ISO_AND_VM_TESTING.md) for QEMU/OVMF and VirtualBox boot instructions.
