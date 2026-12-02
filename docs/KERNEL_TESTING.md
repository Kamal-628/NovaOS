# Nova OS Kernel Verification & Hardware Testing Plan

> **Status:** Verification Strategy & Non-Destructive Test Matrix
> **Host Safety Rule:** Automated developer and CI test suites must **never** install host packages, rebuild host initramfs (`dracut`), alter host GRUB/BLS entries, unload host kernel modules, or reboot the workstation.

---

## 1. Layered Verification Strategy

| Tier | Environment | Scope & Gates | Execution Policy |
| :--- | :--- | :--- | :--- |
| **Tier 1: Non-Destructive Code & Telemetry Tests** | Developer workstation / Fedora CI container | `nova-perfd` CPU/PSI/GPU/RAPL permission probes; `nova-securityd` `/proc/cmdline` / Secure Boot / SELinux parsing; `DisplayModel` DRM/EDID sysfs probing; `nova-updaterd` Btrfs subvolume & `rpmkeys -K` validation | Runs in `ctest` and `cargo test` without elevated privileges or host mutation |
| **Tier 2: Disposable Virtualized Kernel & Boot Matrix** | **QEMU/KVM + OVMF (UEFI) + `swtpm` (TPM 2.0)** *(Planned Phase 8/9)* | Boot target Fedora kernel + Nova initramfs from Live ISO (`lorax`); test encrypted LUKS2 + Btrfs `@root` boot, ZRAM swap bring-up, SELinux enforcing boot (`0` AVC boot denials), multi-kernel BLS menu switching, and failed-kernel fallback recovery | Automated headless CI once Lorax ISO pipeline is active |
| **Tier 3: Physical Reference Hardware Matrix** | Reference Laptops & Desktops (Intel / AMD / Hybrid NVIDIA) *(Planned Phase 9)* | Real-world DRM/KMS external display hotplug, Wi-Fi/Bluetooth sleep-wake cycles, HDA/SOF audio routing, `s2idle`/`deep` suspend/resume soak tests, thermal throttling & battery curves, empirical performance profiling | Executed carefully on dedicated test installations — never mutating developer's primary OS |

---

## 2. Reference Hardware Checklist (Baseline: Core i5-7200U / HD 620 / 940MX)

The following matrix tracks hardware subsystems requiring validation before Phase 9 Public Beta:

- [ ] **CPU & Microcode:** Verify `microcode_ctl` (Intel) / `amd-ucode-firmware` (AMD) early-cpio load matches latest Fedora advisory; verify `intel_pstate` / `amd-pstate-epp` active scaling governors cleanly respond to `Power Saver` / `Balanced` / `Performance`.
- [ ] **Graphics & Wayland:**
  - [ ] Intel iGPU (`i915` / `xe`): atomic KMS, hardware cursor, Nova Glass blur shaders, fractional scaling on `kwin_wayland`.
  - [ ] AMD APU/dGPU (`amdgpu`): atomic KMS, Vulkan compute/video decode, FreeSync/VRR where supported.
  - [ ] Hybrid / NVIDIA (`nvidia_drm.modeset=1` via `akmods` opt-in): PRIME render offload, external HDMI/DP output routing when laptop lid closed, MOK Secure Boot compatibility check, clean fallback if `akmod` rebuild lags a new kernel.
- [ ] **External Displays:** Connect/disconnect HDMI & DisplayPort monitors, mixed DPI/refresh rates, lid-close external-only persistence cleanly matched between `nova-shell` and `nova-settings`.
- [ ] **Wireless & Bluetooth:** Atheros `ath10k` (QCA9377 reference) / Intel `iwlwifi` / Realtek / MediaTek association, WPA2/WPA3 reconnect after suspend, BlueZ A2DP audio sink continuity.
- [ ] **Audio:** PipeWire + WirePlumber jack detection, HDMI/DP sink auto-switching (`snd_hda_codec_intelhdmi`), `alsa-sof-firmware` DMIC laptops.
- [ ] **Storage & Btrfs:** NVMe & SATA AHCI I/O, USB-C hub hotplug, Btrfs `zstd:1` scrub/health, LUKS2 + TPM2 unlock (`swtpm` + physical TPM 2.0), `zram-generator` swap stability under memory pressure.
- [ ] **Power & Thermals:** 20-cycle suspend/resume soak test without GPU/Wi-Fi hang, accurate UPower battery/AC state transitions, thermal fan/throttling measurement before any power/scheduler default changes.
- [ ] **Kernel Update & Rollback Soak (VM / Dedicated Test Disk):** Install kernel `N → N+1` via offline DNF5 transaction (`nova-updaterd`), verify pre/post Btrfs snapshot and 3 retained BLS entries; simulate broken `N+1` initramfs boot failure and verify clean recovery into kernel `N`.
