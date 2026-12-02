# ADR-0001: Distribution Foundation

- **Status:** Accepted (Planned Implementation)
- **Date:** 2026-12-02
- **Decision Makers:** Nova OS Architecture Team
- **Scope:** Base Linux distribution, target architecture, kernel, packaging format, and core system plumbing

## Context

Nova OS aims to deliver a complete, publicly downloadable and installable Linux distribution whose desktop experience reproduces the polish, visual hierarchy, and workflows of macOS Tahoe using original code, assets, and branding. Building an operating system from scratch (independent kernel, libc, toolchain, and thousands of userland packages) would consume excessive engineering bandwidth and compromise security patch velocity.

The distribution base must provide:
1. Recent Linux kernels with strong Wayland, GPU (Mesa/AMDGPU/Intel/Nouveau), Wi-Fi, audio (PipeWire), and laptop power/trackpad (`libinput`) support.
2. Modern C++ (GCC/Clang, C++20/23), Qt 6, KDE Frameworks / KWin, and Rust toolchains in well-maintained upstream repositories.
3. Declarative image/ISO composition tooling (Kickstart and Lorax) and enterprise-grade package management (RPM and DNF5).
4. Mandatory access control (SELinux) and reproducible build tooling (`mock`).

## Decision

Nova OS will be built as a **Fedora Linux-derived distribution targeting `x86_64` (`x86_64-v2` / standard Fedora baseline)** using:

- **Kernel & Core Plumbing:** Fedora upstream `kernel`, `systemd`, `udev`, `dracut`, `PipeWire` + `WirePlumber`, `NetworkManager`, `BlueZ`, `firewalld`, `cryptsetup` (LUKS2), and `SELinux` (`targeted` policy extended with Nova OS policy modules).
- **Package Management:** RPM packages managed via `dnf5` / `libdnf5`, built in isolated chroots with `mock` and published to signed public DNF repositories (`nova-base`, `nova-desktop`, `nova-updates`).
- **Filesystem Layout:** Btrfs default root layout with dedicated subvolumes (`@root`, `@home`, `@var_log`, `@snapshots`) on top of LUKS2 full-disk encryption (with optional TPM2 enrollment via `systemd-cryptenroll`).
- **Third-Party Applications:** Flatpak (`NovaHub` curated remote and optional user-enabled Flathub) for sandboxed third-party GUI software, keeping the base RPM footprint small and deterministic.

## Alternatives Considered

### 1. Debian / Ubuntu Base (`apt` / `.deb`)
- **Pros:** Broad third-party `.deb` availability.
- **Cons:** Slower cadence for Qt 6, KWin, and kernel releases (especially on LTS bases); lacks native Kickstart + Lorax ecosystem and Fedora's tight SELinux integration out of the box.

### 2. Arch Linux Base (`pacman`)
- **Pros:** Rolling latest Qt 6 / KWin / Rust packages.
- **Cons:** Rolling upgrades increase desktop breakage risk; weaker out-of-the-box MAC (no default SELinux); lacks declarative Fedora Kickstart + Lorax ISO pipeline.

### 3. Fedora Atomic / `bootc` / `rpm-ostree` Base
- **Pros:** Image-based atomic upgrades out of the box.
- **Cons:** Conflicts with standard RPM/DNF package workflows and traditional Kickstart/Lorax customization flexibility required by the Nova OS technical foundation. (See [ADR-0003](ADR-0003-system-update-strategy.md) for how Nova achieves atomic-like rollback on top of DNF5 + Btrfs snapshots.)

## Consequences

### Positive
- Immediate access to current Fedora Linux kernels, Mesa graphics stack, PipeWire, and Qt 6 / KWin packages.
- Reproducible RPM builds via `mock` and declarative ISO builds via Kickstart + Lorax.
- Strong security posture via Fedora's SELinux `targeted` policy, compiler hardening flags (`-fstack-protector-strong`, PIE, RELRO), and signed RPM metadata.

### Negative / Risks
- **Fedora Release Cadence:** Tracking Fedora releases (every 6 months, ~13 months support per release) requires a dedicated rebase/testing pipeline for Nova OS packages (`nova-*`) on each Fedora major version bump.
- **Proprietary Drivers / Codecs:** Fedora excludes patented media codecs and proprietary NVIDIA drivers from its main repos; Nova OS must clearly document legal distribution boundaries and optional user-enabled third-party repositories (e.g., RPM Fusion / Flatpak runtime extensions).
- **KWin Coupling:** Tracking Fedora's KWin version requires CI compatibility tests against KWin ABI changes whenever KWin updates within a Fedora release.

## Related Decisions

- [ADR-0002: Desktop Architecture](ADR-0002-desktop-architecture.md)
- [ADR-0003: System Update Strategy](ADR-0003-system-update-strategy.md)
- [ADR-0005: ISO Build System](ADR-0005-iso-build-system.md)
