# Nova OS — Live ISO Build, Verification & VM Testing Guide

> **Safety Warning:** Nova OS is an **experimental** Linux distribution project. Always test Live ISOs inside a disposable virtual machine first. **Do not install Nova OS on a primary computer or on any drive containing important data.**

---

## 1. Prerequisites on Fedora Linux (`x86_64`)

Core build and validation tools:

```bash
sudo dnf5 install -y \
  cmake ninja-build gcc-c++ \
  qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel \
  qt6-qtsvg-devel qt6-qttools-devel wayland-devel gtest-devel \
  rust cargo clippy rustfmt openssl-devel \
  dbus-daemon poppler-utils python3-kickstart checkpolicy policycoreutils
```

Additional tools for RPM packaging, ISO composition, verification, and QEMU VM testing:

```bash
sudo dnf5 install -y \
  rpm-build createrepo_c mock \
  lorax pykickstart xorriso squashfs-tools \
  grub2-efi-x64 grub2-efi-x64-modules shim-x64 \
  qemu-system-x86 qemu-img edk2-ovmf
```

---

## 2. Building RPMs & Composing the Live ISO

> **Note:** Live ISO composition downloads Fedora packages (`@core`, `kwin-wayland`, `sddm`, `anaconda-webui`, `qt6-*`, etc.), requires significant disk space and time, and uses `livemedia-creator --no-virt` (or the container workflow in `iso/Containerfile.fedora`).

### Option A: Containerized Pipeline (Recommended)

```bash
./iso/scripts/build-in-container.sh --container --jobs 2
```

### Option B: Direct Step-by-Step Pipeline on Fedora

1. Build Nova OS source and binary RPMs into `build/rpm/`:
   ```bash
   ./packages/rpm/build-rpms.sh --jobs 2
   ```
2. Generate local DNF repository metadata in `build/rpm-repo/`:
   ```bash
   ./packages/rpm/create-local-repo.sh
   ```
3. Validate Kickstart configurations:
   ```bash
   ./installer/scripts/validate-kickstart.sh
   ```
4. Compose the Live ISO (or run `--dry-run` first to validate Kickstart + templates without composing):
   ```bash
   ./iso/scripts/build-live-iso.sh --dry-run
   ./iso/scripts/build-live-iso.sh
   ```

The output ISO is written under `build/iso/` (not tracked by Git).

---

## 3. Verifying an ISO Image (Read-Only)

Run the read-only verifier to check GRUB boot entries, `LiveOS/squashfs.img`, Dracut LiveOS modules (`dmsquash-live`, `livenet`, `pollcdrom`, `qemu`, `crypt`, `btrfs`), and kernel drivers (`squashfs`, `isofs`, `loop`, `overlay`):

```bash
./iso/scripts/verify-live-iso.sh --iso <path-to-NovaOS-Live-x86_64.iso>
```

Verify download integrity with SHA-256 before booting:

```bash
sha256sum -c SHA256SUMS
```

---

## 4. Testing in QEMU / KVM + OVMF (Recommended)

Use the repository's non-destructive VM script, which creates an ephemeral temporary QCOW2 virtual disk in `/tmp` and cleans it up on exit (never touching host block devices):

```bash
# Validate QEMU + OVMF availability without booting:
./iso/scripts/test-iso-qemu.sh --iso <path-to-iso> --dry-run --print-cmd

# Boot with GTK display and virtio clipboard sharing (3 GiB RAM, 2 vCPUs, 24 GiB ephemeral virtual disk):
./iso/scripts/test-iso-qemu.sh --iso <path-to-iso> --display gtk

# Or boot with SPICE (connect via `remote-viewer spice://127.0.0.1:5900`):
./iso/scripts/test-iso-qemu.sh --iso <path-to-iso> --display spice
```

Minimum recommended VM allocation:
- **CPU:** 2+ vCPUs (`x86_64` with KVM acceleration recommended)
- **RAM:** 3072 MiB (3 GiB) minimum; 4096 MiB (4 GiB) recommended
- **Disk:** 24 GiB virtual disk if testing installation
- **Firmware:** UEFI (OVMF)

---

## 5. Testing in VirtualBox

1. Create a new VM:
   - **Type:** Linux
   - **Version:** Fedora (64-bit)
   - **Memory:** 4096 MB (minimum 3072 MB)
   - **Processors:** 2+ CPUs
   - **System -> Extended Features:** Enable **EFI (special OSes only)** (recommended for UEFI testing)
   - **Display -> Video Memory:** 64–128 MB, **Graphics Controller:** `VMSVGA` (enable 3D acceleration only if your host VirtualBox setup works reliably with Wayland; disable if you observe blank screens)
   - **Storage:** Attach `NovaOS-Live-x86_64.iso` to the Optical Drive; use a blank 25+ GB VDI virtual disk if testing installation
2. Boot the VM from the Live ISO.

---

## 6. Installation Safety Warnings

- **Do not run Kickstarts or installer tests against real host disks.**
- Nova OS Kickstarts omit `clearpart --all` and forbid hardcoded `/dev/sd*` or `/dev/nvme*` targets, but installing any experimental Linux distribution onto a physical drive can still result in boot issues or data loss if you select the wrong partition.
- Live hardware compatibility (Wi-Fi chipsets, hybrid NVIDIA GPUs, precision trackpads, suspend/resume, physical TPM 2.0) has not been broadly validated.
