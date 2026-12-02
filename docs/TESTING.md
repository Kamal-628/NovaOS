# Nova OS — Testing & Verification Strategy

> **Project Status:** Phases 2–4 (`In development`). Offscreen C++/Qt/QML tests (`tst_app_ecosystem` including real PTY shell execution, `FinderController`, `PreviewController`, `SystemBackend`, `NovaAppKit`, plus `NovaAppKitQml`), live nested `QtWaylandCompositor` client-server protocol tests, and Rust `cargo test` suites are active in-tree. Headless `kwin_wayland` and QEMU/ISO tests remain planned for later phases.

---

## 1. Testing Philosophy

1. **No False Claims:** Tests are reported as passing only when actually executed against built artifacts without skipped critical assertions.
2. **Isolation First:** Privileged daemons (`nova-updated`, `nova-backupd`, `nova-installer`) must **never** run destructive tests against a developer or CI host filesystem; all disk, LUKS2, Btrfs, and bootloader tests run inside disposable QEMU/KVM VMs or loopback images.
3. **Hardware vs. Software Separation:** Clearly separate software/VM-verifiable tests from physical-hardware validation (trackpads, multi-monitor docks, Wi-Fi/BT chipsets, physical TPM2).

---

## 2. Test Pyramid by Component Layer

### 2.1 `NovaKit` / `NovaAppKit` & Native Applications (C++20 / Qt 6 / QML)
- **Unit & Integration Tests (`tst_app_ecosystem`, `tst_wifi_bluetooth`, `tst_performance_center`, `tst_security_center`, `tst_updater`, `tst_backup`, `tst_installer`, `tst_appearance`, `tst_shell_ux`, `tst_display_management`, `tst_wallpaper`):**
  - `tst_wallpaper` (`tests/unit/tst_wallpaper.cpp`) verifies built-in/empty gallery discovery, PNG/JPG/WebP/SVG validation, custom wallpaper preservation & corrupt/missing rejection, persistence across Settings & `ShellController` restarts, all 5 layout modes, solid/gradient & time-based Day/Night dynamic backgrounds, per-display stable EDID monitor assignments across disconnect/reconnect, slideshow interval/advancement/cancellation, and safe missing-file recovery.
  - `tst_display_management` (`tests/unit/tst_display_management.cpp`) verifies EDID monitor-name parsing (`MSI MAG 255F E20`), DRM connector & refresh-rate normalization, connected-vs-disabled laptop panel detection, `NOVA-1` fallback, top-panel and Settings single-source consistency, external monitor/DisplayPort/hotplug scenarios via mock compositor backend, and 15-second confirmation countdown & failure rollback.
  - `tst_shell_ux` (`tests/unit/tst_shell_ux.cpp`) verifies async `PowerStatusMonitor` states (missing UPower, no-battery AC desktop, laptop battery charging/discharging/full, PowerProfiles normalization), `Nova`/`Nova Shell`/`Spaces`/`Displays`/`Window`/`Help` top menu construction and action routing, non-conflicting Shell Preferences vs Mission Control opening, real workspace management, and `SettingsNavigator` page mapping.
  - `tst_appearance` (`tests/unit/tst_appearance.cpp`) verifies `NovaThemeController` & shared `NovaPreferences("novaos")` persistence across accent color, dark/light mode, glass opacity, dock magnification, reduced motion, and UI scale, controller destroy/recreate, multi-process `NovaApplication("nova-settings")` + `Nova.Settings` QML restart, `ShellController` restart, safe fallbacks for corrupt config values, non-overwrite on startup, and live cross-instance theme sync.
  - `tst_installer` (`tests/unit/tst_installer.cpp`) validates `nova-live.ks` and `nova-install.ks` via `validate-kickstart.sh` (`ksvalidator` / `python3-kickstart`), rejects invalid Kickstarts and unsafe `clearpart --all` / hardcoded device rules, verifies `check-installer-dependencies.sh` honesty when `lorax`/`livemedia-creator`/`mock` are missing, parses Anaconda `.conf` profiles & Web UI CSS, enforces `nova-webui-opener` loopback-only URL checks, and tests dual-boot / encryption / insufficient-space rules solely against synthetic JSON storage fixtures (`installer/tests/*.json`).
  - `tst_app_ecosystem` verifies `NovaPreferences`, `NovaNotificationClient`, `SystemBackend` probes, `FinderController` file ops/trash, multi-tab real `/bin/sh` PTY execution/isolation/resize/alternate-screen cleanup, and `PreviewController` image/text/PDF/unsupported formats.
  - `tst_wifi_bluetooth` launches an isolated private `dbus-daemon` running mock `org.freedesktop.NetworkManager`, `org.freedesktop.PolicyKit1.Authority`, and `org.bluez` services to verify Wi-Fi radio control, scanning, open/WPA2/hidden connections, auth errors, saved profile auto-join/forget, `SecretAgent` interactive challenges, Bluetooth discovery, `Agent1` passkey confirmation (`482910`), battery/RSSI metadata, multi-adapter switching, Polkit denial handling, and D-Bus service stop/restart recovery (explicitly distinct from physical RF hardware validation).
  - `tst_performance_center` + `cargo test -p nova-performance` verify `/proc/stat` CPU delta math, `/proc/meminfo` + ZRAM + PSI pressure parsing, thermal & RAPL permission/missing sensor handling, NVIDIA/Intel/AMD DRM GPU discovery, power-daemon conflict detection, Polkit denial gating on `org.novaos.Performance1.SetProfile`, invalid/`Custom` profile rejection, and live `PerformanceClient` D-Bus synchronization over an isolated private `dbus-daemon`.
  - `tst_security_center` + `cargo test -p nova-security` verify SELinux `getenforce`/`sestatus`/AVC denial parsing, `firewalld` zone/service/port parsing, `lsblk` LUKS detection, UEFI `efivars`/`mokutil` Secure Boot parsing, `/proc/cmdline` indicators, capability default-deny enforcement, `org.novaos.Security1` D-Bus integration against mock `org.fedoraproject.FirewallD1` / `org.freedesktop.portal.Desktop` / `org.freedesktop.PolicyKit1.Authority` services, Polkit authorization denial (`PrepareSecurityAction`), daemon disconnect/reconnect recovery, and malformed worker JSON resilience.
  - `tst_updater` + `cargo test -p nova-updater` verify `dnf5 --json` repo/upgrade/advisory/history parsing, repo GPG trust & missing-key detection, `rpmkeys -K` signature verification, Btrfs subvolume layout detection & non-Btrfs refusal, retention protection of active/pinned/user-data/sole-working snapshots, rollback plan gating, `org.novaos.Updater1` D-Bus validation (`InvalidArgument`, `InvalidSnapshot`, `Unsupported`), mock `org.rpm.dnf.v0.Offline` integration, Polkit denial handling, and worker timeout/malformed-JSON recovery.
  - `tst_backup` + `cargo test -p nova-backup` verify full & incremental backups, file updates & deletions, large (>2.5 MiB) multi-chunk OpenSSL `AES-256-GCM` encryption/decryption & bit-flip tamper checks, wrong-passphrase rejection, symlink escape exclusion, manifest traversal/SHA-256 verification, interrupted staging detection, disconnected destinations, retention protection (never deleting sole valid backup), overwrite-conflict gating, zero passphrase leakage in audit JSON, Polkit denial handling, and worker timeout/restart recovery.
  - `tst_staging` + `scripts/validate-staging.sh` verify `NovaRuntimePaths` executable and relocatable data-directory discovery, `.desktop` `Exec`/`Icon` integrity, clean CMake `DESTDIR` runtime installation (all 13 C++ binaries, 13 QML modules without `.a`/`.qrc` leaks, 8 `.desktop` entries, 12 scalable SVGs, wallpapers, brand tokens, docs, zero dev headers), offline Rust release daemon staging (`nova-backupd`, `nova-perfd`, `nova-securityd`, `nova-updaterd`), and absence of hardcoded `/home/` or build-tree paths when built with `-DNOVA_USE_BUILD_TREE_PATHS=OFF`.
- **QML Component & Visual Tests (`nova_qml_tests` / `QtQuickTest`):** Component rendering, `NovaAppKit` (`NovaAppWindow`, `NovaToolbar`, `NovaConfirmDialog`), keyboard navigation, and Light/Dark theme transitions.
- **Parser Fuzzing (`libFuzzer`):** Targeted fuzzing of Quick Look previewers and archive/image/PDF decoders inside Bubblewrap (planned).

### 2.2 Desktop Shell & Wayland Integration (`nova-shell`, `NovaKWinBridge`)
- **Offscreen Unit & QML Tests (`QT_QPA_PLATFORM=offscreen`):**
  - `tst_design_system`, `tst_shell_models`, `tst_system_info`, `tst_kwin_bridge`, `gtest_theme`, and `nova_qml_tests` (`QtQuickTest`) verify models, tiling math, `.desktop` parsing, display enumeration, safe KWin D-Bus fallback, theme transitions, and context menus without requiring a display server.
- **Live Nested Wayland Protocol Test (`tst_wayland_session`):**
  - Spawns `NovaWaylandServer` (`QWaylandQuickCompositor` + `QWaylandXdgShell` + `QWaylandXdgDecorationManagerV1` + `AppMenuProtocol`) over an isolated `$XDG_RUNTIME_DIR` Unix socket and launches real `nova-settings` and `nova-terminal` binaries with `QT_QPA_PLATFORM=wayland`.
  - Verifies real `xdg_toplevel` creation, server-side decoration mode, single-window `nova-terminal` toplevel registration, tiling, virtual workspace migration, fullscreen toggle, abrupt client crash cleanup (`kill()`), relaunch recovery, and graceful `sendClose()`.
- **Future KWin Virtual Session Tests (Planned for Phase 3/7 with `kwin-wayland`):**
  - Run `kwin_wayland --virtual --exit-with-session` to test `wlr-layer-shell-unstable-v1` placement, `nova-effect-glass` Kawase blur benchmarks, and multi-output hot-plug.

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
