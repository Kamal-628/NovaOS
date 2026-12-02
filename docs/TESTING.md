# Nova OS — Testing & Verification Strategy

> **Project Status:** Phase 1 (Architecture & Design System). No automated test suites exist or have been executed yet. This document defines the verification gates required across Phases 1–10.

---

## 1. Testing Philosophy

1. **No False Claims:** Tests are reported as passing only when actually executed against built artifacts without skipped critical assertions.
2. **Isolation First:** Privileged daemons (`nova-updated`, `nova-backupd`, `nova-installer`) must **never** run destructive tests against a developer or CI host filesystem; all disk, LUKS2, Btrfs, and bootloader tests run inside disposable QEMU/KVM VMs or loopback images.
3. **Hardware vs. Software Separation:** Clearly separate software/VM-verifiable tests from physical-hardware validation (trackpads, multi-monitor docks, Wi-Fi/BT chipsets, physical TPM2).

---

## 2. Test Pyramid by Component Layer

### 2.1 `NovaKit` & Native Applications (C++20 / Qt 6 / QML)
- **Unit Tests (`QtTest` / `GoogleTest`):** ViewModels, file/URI parsers, mail MIME/ICS parsers, non-destructive photo adjustment math, content-blocker filter matching.
- **QML Component & Visual Tests (`QtQuickTest`):** Component rendering, keyboard navigation, Light/Dark contrast ratio checks, AT-SPI2 accessibility labels.
- **Parser Fuzzing (`libFuzzer`):** Targeted fuzzing of Quick Look previewers (`nova-quicklook` worker binaries) and archive/image/PDF decoders inside Bubblewrap.

### 2.2 Desktop Shell & KWin Integration (`nova-shell`, `nova-kwin-plugins`)
- **Headless Wayland Session Tests:** Run `kwin_wayland --virtual --exit-with-session` in CI to verify:
  - `nova-shell` layer-shell surface placement (`menubar`, `dock`, `notifications`, `spotlight`)
  - `org_kde_kwin_appmenu` / `DBusMenu` menu export and focus switching
  - Multi-output virtual monitor add/remove/fractional-scaling behavior
  - Mission Control, Stage Manager, and Hot Corner D-Bus state transitions
- **Shader Frame-Time Benchmarks:** Automated render-loop timing on Mesa `llvmpipe` (correctness) and physical AMD/Intel GPUs (performance <16.6ms @ 60Hz / <8.3ms @ 120Hz).

### 2.3 Rust System Services (`nova-*d`)
- **Unit & Property Tests (`cargo test`):** Cryptographic round-trips (`nova-vaultd` Argon2id + XChaCha20-Poly1305), index ranking (`nova-indexd`), Btrfs snapshot retention math (`nova-updated`, `nova-backupd`), and prompt-injection action gates (`nova-aid`).
- **D-Bus Contract Tests:** Spin up isolated `dbus-daemon --session` / mock system bus per test to verify `zbus` interfaces, Polkit denial paths, and `SO_PEERCRED` verification on Unix domain sockets.
- **Sandbox & Portal Escape Tests:** Launch confined test apps via Flatpak/`bwrap` and verify blocked `$HOME` reads, blocked network when `--unshare-net`, and `xdg-desktop-portal-nova` prompt enforcement.

### 2.4 Distribution, Update Rollback & ISO Tests (QEMU/KVM + OVMF + `swtpm`)
Every release candidate ISO and `nova-updated` release must pass automated VM scenarios:
1. **Live ISO UEFI Boot Test:** Boot ISO under QEMU + OVMF → assert `sddm` → `kwin_wayland` → `nova-shell` ready state within timeout, zero kernel panics, zero SELinux AVC denials (`ausearch -m AVC`).
2. **Automated Graphical Install Test:** Run `nova-installer` automated profile against a virtual NVMe disk with LUKS2 + Btrfs (`@root`, `@home`, `@var_log`, `@snapshots`) + simulated `swtpm` TPM2 → reboot → verify encrypted root unlock and first-boot desktop readiness.
3. **Update & Automated Rollback Test:** Apply mock DNF5 offline update containing an intentionally broken `nova-shell` unit → verify `nova-healthcheck.service` failure counter triggers automatic BLS rollback to the pre-update Btrfs snapshot on next boot.

---

## 3. Physical Hardware Validation Matrix (Phase 9+)

Features classified as `Hardware Dependent` in [FEATURE_MATRIX.md](FEATURE_MATRIX.md) require manual/lab verification before Phase 10 release:
- **Input:** Precision I2C/SPI trackpads (3/4-finger gestures, palm rejection), external Bluetooth mice/keyboards.
- **Display:** USB-C/Thunderbolt docks, mixed HiDPI + 1080p multi-monitor hot-plug, sleep/resume display restoration.
- **Power & Firmware:** S0ix / S3 suspend-resume battery drain, Wi-Fi/BT reconnection after wake, physical TPM 2.0 PCR sealing.
- **GPU:** AMD RDNA, Intel Arc/Iris Xe, and fallback NVIDIA behavior.
