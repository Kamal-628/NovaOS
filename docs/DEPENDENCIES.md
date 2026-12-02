# Nova OS — Dependencies & Technology Stack

This document defines the exact system, build-time, runtime, and packaging dependencies for Nova OS on **Fedora Linux (`x86_64`)**.

---

## 1. Base Distribution & Core Plumbing

| Category | Package / Project | Role in Nova OS | License |
|---|---|---|---|
| Base OS | Fedora Linux (`x86_64`) | Upstream kernel, glibc, coreutils, RPM ecosystem | Various (FSF/OSI) |
| Kernel | `kernel`, `kernel-core`, `kernel-modules`, `kernel-modules-extra`, `linux-firmware`, `microcode_ctl`, `amd-ucode-firmware` | Official stable Fedora mainline-tracked kernel (no fork), DRM/KMS, `libinput`, Btrfs, `dm-crypt`, eBPF, SELinux, CPU microcode & vendor firmware blobs ([KERNEL_ARCHITECTURE.md](KERNEL_ARCHITECTURE.md)) | GPL-2.0-only / Redistributable |
| Boot & External Kernel Modules | `dracut`, `grubby`, `grub2-common`, `grub2-efi-x64`, `shim-x64`, `zram-generator`, `kernel-devel-matched`, `kernel-headers`, `akmods`, `dkms` | Initramfs generation, BLS kernel command-line & multi-kernel retention, ZRAM swap, and optional external module builds (e.g., third-party NVIDIA) | GPL-2.0+ / MIT |
| Init & Service Manager | `systemd`, `udev`, `dracut` | Boot, `system-update.target`, `systemd-cryptenroll`, user sessions | LGPL-2.1+ |
| Storage & Encryption | `btrfs-progs`, `cryptsetup`, `udisks2` | `@root/@home/@snapshots` Btrfs layout, LUKS2 FDE, removable media | GPL-2.0+ |
| Security / MAC | `selinux-policy-targeted`, `polkit`, `firewalld`, `bubblewrap`, `flatpak` | Mandatory access control, privilege escalation, firewall, app sandboxing | GPL-2.0+ / LGPL-2.1+ |
| Audio & Video Routing | `pipewire`, `wireplumber` | Low-latency audio, Bluetooth audio, Wayland screencast streams | MIT |
| Networking & BT | `NetworkManager`, `bluez`, `avahi` | Wi-Fi/VPN/Ethernet, Bluetooth peripherals, mDNS for `NovaDrop` | GPL-2.0+ / LGPL-2.1+ |
| Power & Firmware | `upower`, `power-profiles-daemon`, `fwupd` | Battery telemetry, performance profiles, LVFS firmware updates | GPL-2.0+ / LGPL-2.1+ |

---

## 2. Display, Compositor & UI Stack

| Category | Package / Project | Role in Nova OS |
|---|---|---|
| Display Manager | `sddm` (Wayland backend) | Login session launch (`nova-greeter` QML theme on `kwin_wayland`) |
| Compositor | `kwin-wayland`, `kwin-devel`, `wayland-protocols` | Core Wayland compositor, DRM/KMS, XWayland, plugin host for `nova-kwin-plugins` |
| UI Framework | `qt6-qtbase`, `qt6-qtdeclarative`, `qt6-qtwayland`, `qt6-qtsvg` | C++20/QML runtime for `NovaKit`, `nova-shell`, and native apps |
| Web Engine | `qt6-qtwebengine` | Chromium-based web view for `nova-browser` and sanitized `nova-mail` HTML pane |
| Media & PDF | `qt6-qtmultimedia`, `gstreamer1-*`, `poppler-qt6`, `libarchive` | `nova-music`, `nova-video`, `nova-quicklook` previews |
| Graphics / Fonts | `mesa-dri-drivers`, `mesa-vulkan-drivers`, `inter-fonts`, `jetbrains-mono-fonts` | OpenGL/Vulkan shaders for Nova Glass + original open-source typography |
| Desktop Portals | `xdg-desktop-portal` + `xdg-desktop-portal-nova` | Sandboxed file picker, screencast, camera/mic, global shortcuts |
| Global Menu Bridge | `libdbusmenu-qt6` / QtDBusMenu, `appmenu-gtk-module` (optional) | Exports menus to `nova-menubar` via `org_kde_kwin_appmenu` |

---

## 3. Rust System Service Crates (Planned)

> **Packaging Note:** In Fedora `mock` builds (offline chroots), Rust crate dependencies are vendored via `cargo vendor` or packaged as `rust-*-devel` RPMs per Fedora Rust Packaging Guidelines.

| Crate / Role | Used By | Purpose |
|---|---|---|
| `zbus` + `tokio` | All `nova-*d` daemons | Async D-Bus client/server bindings |
| `tantivy` or `rusqlite` (FTS5) | `nova-indexd` | Full-text + metadata search index |
| `notify` | `nova-indexd` | Filesystem event watching (`inotify`/`fanotify`) |
| `argon2`, `chacha20poly1305`, `zeroize` | `nova-vaultd`, `nova-backupd` | Key derivation, AEAD encryption, memory zeroization |
| `tss-esapi` (optional) | `nova-vaultd`, `nova-installer` | TPM 2.0 key sealing integration |
| `quinn` + `rustls` + `mdns-sd` | `nova-syncd` | Mutual-TLS QUIC peer transport (`NovaDrop`) and LAN discovery |
| `serde` + `cbor4ii` / `prost` | `nova-aid`, `nova-quicklook`, `nova-syncd` | Typed Unix socket / IPC framing |
| `libdnf5` FFI / `std::process` | `nova-updated`, `nova-store` | DNF5 repository queries and offline update transactions |

---

## 4. Build, Packaging & Release Tooling

| Tool | Purpose |
|---|---|
| `gcc` / `clang` (C++20/23), `cmake`, `ninja-build` | C++ & Qt 6 compilation (`gcc-c++`, `cmake`, `ninja-build`), `GNUInstallDirs` `DESTDIR` staging |
| `rustc`, `cargo`, `clippy`, `rustfmt` | Rust system service compilation (`system/` uses only `std` + system `openssl-libs` `libcrypto`, enabling offline `--locked` release builds) |
| `gtest-devel` | Optional GoogleTest C++ unit tests (`gtest_theme`) |
| `qt6-qtbase-devel`, `qt6-qtdeclarative-devel`, `qt6-qtwayland-devel`, `qt6-qtsvg-devel`, `qt6-qttools-devel` | Qt 6 C++ headers, `QuickTest`, and QML module tooling |
| `rpm-build`, `rpmdevtools`, `mock`, `createrepo_c` | Reproducible chroot RPM builds and signed DNF repo generation *(planned; not required for DESTDIR staging)* |
| `pykickstart` (`ksvalidator`), `lorax`, `anaconda` / `livemedia-creator` | Kickstart validation (`pykickstart` available) and Live ISO composition *(`lorax` / `livemedia-creator` not yet installed on dev host)* |
| `qemu-system-x86_64`, `edk2-ovmf`, `swtpm` | Automated UEFI/TPM2 ISO boot and installer testing in CI *(planned for Phase 8 ISO verification)* |
| GitHub Actions | Continuous integration, RPM/ISO artifact builds, automated QEMU smoke tests |

### Fedora Installation Command (Desktop & Test Toolchain)

```bash
sudo dnf5 install -y \
  cmake ninja-build gcc-c++ \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  qt6-qtsvg-devel qt6-qttools-devel gtest-devel \
  rust cargo clippy rustfmt
```

---

## 5. External & Optional Runtime Dependencies

These components are **not** bundled by default in the base repository due to licensing, hardware variance, or external hosting requirements:
1. **Patented Multimedia Codecs / Proprietary GPU Drivers:** Proprietary NVIDIA drivers and patented codecs (e.g., H.264/HEVC patent-encumbered encoders) cannot be redistributed in Fedora-aligned base repos; users may opt in to third-party repositories (e.g., RPM Fusion / Flathub `ffmpeg-full`) post-install.
2. **Local AI Model Weights:** Not included in the base ISO (multi-GB footprint & diverse model licenses); users optionally download open-weight GGUF/ONNX models via `nova-settings` or supply remote API credentials.
3. **Mail/Calendar/Sync Providers:** `nova-mail`, `nova-calendar`, and `nova-syncd` cloud sync require user-configured external IMAP/JMAP/CalDAV/WebDAV servers.
4. **Hardware Firmware Blobs:** Redistributable `linux-firmware` comes from Fedora; vendor UEFI updates come via LVFS (`fwupd`).
