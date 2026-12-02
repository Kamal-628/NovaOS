# ADR-0005: ISO Build System

- **Status:** Accepted (Planned Implementation)
- **Date:** 2026-12-02
- **Decision Makers:** Nova OS Architecture Team
- **Scope:** Bootable live ISO generation, declarative OS composition, graphical installer integration, and CI verification

## Context

Nova OS must be publicly downloadable as a bootable `x86_64` Live ISO supporting UEFI (including Secure Boot path planning) and BIOS boot, booting directly into a live Nova desktop session (`nova-shell` on `kwin_wayland`) and launching the graphical installer (`nova-installer`). The build pipeline must be declarative, reproducible, auditable, and integrated with GitHub Actions.

## Decision

Nova OS will compose bootable Live ISOs using **Fedora Kickstart (`kickstart/*.ks`) and Lorax (`livemedia-creator` / `lorax` + `mkksiso`)**, executed inside isolated `mock` / containerized Fedora build environments triggered by **GitHub Actions**.

### Build & Installation Flow

1. **RPM Repository Input:**
   - All Nova OS packages (`nova-shell`, `nova-kit`, `nova-kwin-plugins`, `nova-*` apps and Rust daemons, `nova-branding`, `nova-selinux`) are built as signed RPMs via `mock` and published to a staging DNF repo.
2. **Kickstart Definition (`kickstart/nova-live.ks`):**
   - Declares base Fedora + Nova DNF repos, package groups (`@nova-desktop`, `@nova-apps`, `@hardware-support`), kernel parameters (`quiet splash rhgb`), Btrfs/LUKS2 defaults, enabled `systemd` units (`sddm`, `NetworkManager`, `firewalld`, `nova-updated`), and live-user post-install setup (`%post` creates unprivileged live session launching `nova-shell` + `nova-installer` shortcut).
3. **Lorax ISO Generation:**
   - `livemedia-creator --make-iso` (backed by Lorax inside `mock` or KVM-enabled builder) produces the compressed SquashFS/EROFS live image, UEFI GRUB2 EFI boot image (`efiboot.img`), isolinux/GRUB BIOS fallback, and checksums (`SHA256SUMS` + GPG detached signature).
4. **Graphical Installer (`nova-installer`):**
   - Built with Qt 6 / QML (`NovaKit`), backed by `udisks2`/`storaged`, `parted`/`sgdisk`, `cryptsetup` (LUKS2), `btrfs-progs`, and `systemd-boot`/`grub2-install` (or `blivet` D-Bus storage backend).
   - Supports: Guided Disk Erase + LUKS2 FDE + Btrfs subvolumes, Dual-Boot / Custom Partitioning, TPM2 unlock enrollment option, User Creation, Timezone/Keyboard, and Post-Install OOBE (*Nova Setup Assistant*).
   - Automated/server installs continue to support headless Kickstart (`anaconda` / Kickstart profile) where needed.
5. **CI Verification:**
   - GitHub Actions runs Kickstart linting (`ksvalidator`), builds RPMs in `mock`, builds the Live ISO (on KVM-capable runners or self-hosted Fedora runner), and boots the resulting ISO in headless **QEMU/KVM + OVMF** to verify UEFI boot, `sddm`/`kwin_wayland`/`nova-shell` startup, and automated installer smoke tests.

## Alternatives Considered

### 1. Upstream Anaconda GUI Unmodified
- **Pros:** Zero installer development effort.
- **Cons:** Visually jarring compared to Nova OS; does not deliver a cohesive macOS-grade installation and first-boot Setup Assistant experience.

### 2. Custom `mkosi` + `systemd-repart` Only
- **Pros:** Very clean modern tooling.
- **Cons:** Diverges from the required Fedora Kickstart + Lorax foundation and loses mature Fedora live-boot (`dracut-live`, `dmsquash-live`) integration.

## Consequences

### Positive
- 100% alignment with Fedora's standard Kickstart and Lorax release engineering tooling.
- Declarative, version-controlled ISO definitions under Git review.
- Automated QEMU/OVMF smoke testing catches broken boots, missing kernel modules, or broken `kwin_wayland` sessions before release.

### Negative / Risks
- **GitHub-Hosted Runner Limitations:** Standard GitHub-hosted Ubuntu runners lack native `/dev/kvm` nested virtualization in all tiers or Fedora host kernels for `livemedia-creator --no-virt` / `--virt`.
  - *Mitigation:* Run `livemedia-creator --no-virt` inside privileged `mock`/Podman Fedora container where permitted, or provision dedicated KVM-enabled self-hosted Linux runners for ISO composition and QEMU boot tests (documented in `docs/BUILDING.md`).
- **UEFI Secure Boot Signing:** Distribution ISOs booting with Secure Boot enabled require a Microsoft-signed `shim` chain or user-enrolled MOK keys.
  - *Mitigation:* Reuse Fedora's signed `shimx64.efi` chain for unmodified Fedora kernels, and document Secure Boot / MOK policy clearly in `docs/SECURITY.md`.

## Related Decisions

- [ADR-0001: Distribution Foundation](ADR-0001-distribution-foundation.md)
- [ADR-0003: System Update Strategy](ADR-0003-system-update-strategy.md)
