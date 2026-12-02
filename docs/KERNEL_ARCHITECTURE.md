# Nova OS Kernel Architecture

> **Status:** Architectural Strategy & Reference Hardware Audit (No custom kernel compiled or fork maintained in this milestone)
> **Foundation:** Official stable Fedora Linux (`x86_64`) kernel RPMs (`kernel`, `kernel-core`, `kernel-modules`, `kernel-modules-extra`)
> **Reference Environment Inspected:** Fedora release 45 (`7.3.6-300.fc45.x86_64 x86_64`) on Intel Core i5-7200U + Intel HD Graphics 620 + NVIDIA GeForce 940MX (Btrfs root, `/dev/zram0`)

---

## 1. Strategic Kernel Foundation

Nova OS treats the Linux kernel as a first-class core distribution layer integrated tightly with Wayland/KWin, Btrfs snapshots (`nova-updaterd`), LUKS2/TPM2 storage, and `systemd`.

1. **Use Official Stable Fedora Release Kernels:**
   - Nova OS ships the unmodified, GPG-signed stable kernel packages provided by the targeted Fedora Linux release (`fedora:42` in CI / Fedora 43+ installer baseline; verified against Fedora 45 packages).
   - **Never ship Rawhide or arbitrary upstream `-rc` / development kernels as the production default.**
   - **Do not fork or independently maintain the Linux kernel at this stage.** Maintaining an out-of-tree kernel fork introduces high CVE backport, ABI breakage, and QA risk without proven benefit.
2. **Evaluation of Nova-Specific Kernel Customization:**
   - **Finding:** A custom kernel `.config` or patched kernel RPM is **not genuinely necessary** for Nova OS Phases 1–9. Upstream Fedora `x86_64` kernels already enable Btrfs with zstd compression, `dm-crypt` / LUKS2, `zram`, `psi` (Pressure Stall Information), `drm`/`kms` Wayland primitives, `evdev`/`libinput`, `wireguard`, SELinux + Lockdown + BPF LSM, cgroups v2, and UEFI Secure Boot signing.
   - **Customization Scope:** Nova-specific behavior belongs in **userspace & boot plumbing** — `dracut` configuration, kernel command-line defaults via `grubby`/BLS/Kickstart (`quiet`, `rhgb`, `rootflags=subvol=@root`), `zram-generator` config, and optional `nova-release` `sysctl.d` / `modules-load.d` drop-ins — rather than patching kernel source.
   - **Future Customization Gate:** Any future Nova kernel config delta or out-of-tree patch requires an approved ADR demonstrating reproducible benchmark gains or missing hardware enablement that cannot be solved via `linux-firmware` or `sysctl`/`dracut`.
3. **Kernel Update & Compatibility Policy:**
   - Kernel updates flow through Nova OS's offline DNF5 transaction pipeline (`nova-updater` / `nova-updaterd`), paired with pre-update Btrfs `@snapshots` creation and multi-kernel retention (`installonly_limit=3` minimum) so regressions remain recoverable from the bootloader menu.
   - Userspace daemons (`nova-perfd`, `nova-securityd`, `nova-updaterd`, `nova-shell`) rely only on stable kernel UAPIs (`/proc`, `/sys/class/drm`, `/sys/fs/btrfs`, `io_uring`/syscalls, `netlink`), avoiding brittle internal kernel ABI assumptions.

---

## 2. Core Kernel & Boot Components (Verified on Fedora 45)

| Component / RPM Package | Purpose in Nova OS | Availability Status |
| :--- | :--- | :--- |
| **`kernel`** | Meta-package ensuring core kernel + standard hardware modules install together | Verified installed (`7.3.6-300.fc45`) |
| **`kernel-core`** | Signed `vmlinuz` image, core VFS/scheduler/crypto/Btrfs/LSM subsystems | Verified installed (`7.3.6-300.fc45`) |
| **`kernel-modules` / `kernel-modules-core`** | Standard DRM/KMS GPU, NVMe/AHCI/USB storage, HID, Wi-Fi/BT, and HDA/SOF audio drivers | Verified installed (`7.3.6-300.fc45`) |
| **`kernel-modules-extra`** | Less common NICs, legacy filesystems, specialty USB/CAN/media hardware | Verified installed (`7.3.6-300.fc45`) |
| **`linux-firmware`** (plus split firmware RPMs: `intel-gpu-firmware`, `amd-gpu-firmware`, `nvidia-gpu-firmware`, `atheros-firmware`, `iwlwifi-*-firmware`, `iwlbluetooth-firmware`, `alsa-sof-firmware`) | Vendor microcode/firmware blobs required for Wi-Fi, Bluetooth, GPU acceleration, and modern laptops | Verified installed (`20261124-1.fc45`) |
| **`microcode_ctl`** (Intel) & **`amd-ucode-firmware`** (AMD) | Early boot CPU microcode security/errata loading folded into initramfs | Verified installed (`microcode_ctl-2.1-76.fc45`, `amd-ucode-firmware-20261124-1.fc45`); note separate Debian-style `intel-ucode` / `amd-ucode` package names are not used on Fedora |
| **`dracut`** | Generates modular initramfs containing LUKS2 `systemd-cryptsetup`, Btrfs root mounting, early KMS, and microcode | Verified installed (`111-5.fc45`) |
| **`grub2-common` / `grub2-efi-x64` / `shim-x64` / `grubby`** | UEFI Secure Boot chain, Boot Loader Specification (`/boot/loader/entries/*.conf`), and safe kernel cmdline edits | Verified (`grubby-8.40-91.fc45`, `grub2-common-2.12-83.fc45`) |
| **`systemd`** | Early boot (`systemd-udevd`, `systemd-cryptenroll`, `systemd-bootchart`), cgroup v2 resource isolation, journald | Verified installed (`262.2-1.fc45`) |
| **`zram-generator`** | Configures compressed RAM swap (`/dev/zram0`, zstd/lzo-rle) avoiding slow/unencrypted disk swap partitions | Verified installed (`1.2.1-6.fc45`) |
| **`kernel-devel` / `kernel-devel-matched` / `kernel-headers`** | Kernel headers/kbuild tree needed for compiling external modules (`akmods` / `dkms` / VM guest tools) | Verified (`kernel-devel-matched-7.3.6-300.fc45`, `kernel-headers-7.3.3-300.fc45`) |
| **`akmods` / `dkms`** | Optional external module rebuild automation (e.g., third-party NVIDIA driver packages via RPM Fusion) | Verified installed (`akmods-0.6.2-14.fc45`, `dkms-3.4.4-1.fc45`) |

### Kernel Command Line Integration
- Standard Nova OS Boot Loader Specification (BLS) rootfs arguments:
  `root=UUID=<btrfs-uuid> ro rootflags=subvol=@root rhgb quiet`
- Optional LUKS2 FDE arguments managed by Anaconda/Blivet: `rd.luks.uuid=luks-<uuid>`.
- Optional proprietary NVIDIA opt-in (when user installs `akmod-nvidia` post-install): `rd.driver.blacklist=nouveau,nova_core modprobe.blacklist=nouveau,nova_core` (observed active on reference laptop).

---

## 3. Hardware Compatibility Priorities & Reference Baseline

Nova OS targets `x86_64` workstations and laptops. The **development reference laptop** provides a concrete hybrid-graphics/Btrfs/ZRAM baseline:
- **CPU:** Intel Core i5-7200U (`GenuineIntel`, `x86_64`)
- **Hybrid Graphics:** Intel HD Graphics 620 (`8086:5916`, `i915`) + NVIDIA GeForce 940MX (`10de:134d`, `nvidia` / `nvidia_drm` / `nvidia_modeset` / `nvidia_uvm`)
- **Storage & Filesystem:** Intel SATA RST controller (`8086:282a`), Btrfs root filesystem (`subvol`), `/dev/zram0` (`7.5 GiB`)
- **Networking / Audio:** Qualcomm Atheros QCA9377 802.11ac (`168c:0042`) + Bluetooth (`rfcomm`), Intel Sunrise Point-LP HD Audio (`8086:9d71`) + HDMI audio (`snd_hda_codec_intelhdmi`)

| Subsystem | Supported Upstream Kernel Stack | Priority Verification Targets |
| :--- | :--- | :--- |
| **CPUs** | `intel_pstate`, `amd-pstate-epp`, KVM virtualization | Intel Core (7th–14th Gen / Core Ultra), AMD Ryzen desktop & laptop APUs |
| **GPUs & Hybrid** | `i915`/`xe`, `amdgpu`, `nouveau`/`nova_core` (out-of-box); optional user-installed `nvidia` (`akmods`) | Wayland/KWin DRM/KMS atomic modesetting, Prime render offload, external HDMI/DP sinks |
| **Display & Hotplug** | DRM/KMS connectors, VESA EDID (`edid`), DisplayPort MST | External monitor hotplug, mixed-DPI fractional scaling, external-only laptop lid closed |
| **Wireless & BT** | `iwlwifi`, `ath10k`/`ath11k`/`ath12k`, `mt76`, `rtw88`/`rtw89`, `btusb` | WPA2/WPA3 connect, sleep-wake Wi-Fi recovery, BlueZ A2DP/HFP headsets |
| **Audio** | PipeWire + ALSA + `alsa-sof-firmware` + `snd_hda_intel` | Internal speakers/mics, HDMI/DP audio switching, Bluetooth headset profile switch |
| **Storage & FS** | `nvme`, `ahci`, `xhci_hcd`, `btrfs`, `dm-crypt` | NVMe PCIe Gen3/4/5, USB-C Thunderbolt docks, Btrfs snapshot send/receive, LUKS2 |
| **Power & Input** | ACPI `s2idle`/`deep`, `thermald`, `upower`, `libinput`, `hid_multitouch` | S0ix/S3 suspend-resume reliability, battery charge curves, precision trackpads |

---

## 4. Planned UI Design: Nova Settings → Kernel Management (Read-Only Observability First)

> **Design Status:** Architectural Specification only — **not yet implemented** in `nova-settings` QML/C++. Notice dangerous actions (raw `sysctl` tuning UI, unrestricted `insmod`/`rmmod`) will **not** be exposed to unprivileged desktop users.

Future Nova Settings integration (e.g., System Information / Updates sub-panel or dedicated Kernel page) will expose safe, read-only diagnostics backed by kernel UAPIs and `nova-updaterd` / `nova-securityd`:

| Displayed Field | Authoritative Data Source | User Interaction Policy |
| :--- | :--- | :--- |
| **Running Kernel Version** | `QSysInfo::kernelVersion()` / `/proc/version` | Read-only display + copy |
| **Installed / Bootable Kernels** | `rpm -q kernel-core` + `/boot/loader/entries/` via privileged helper | Read-only list; default fallback pinning via Polkit in Phase 7 |
| **CPU Architecture & Microcode** | `QSysInfo::currentCpuArchitecture()`, `/proc/cpuinfo` (`microcode`) | Read-only |
| **Loaded Kernel Modules** | `/proc/modules` (module name, size, taint flags) | Search/filter read-only (no arbitrary load/unload in GUI) |
| **Active GPU Driver** | `/sys/class/drm/card*/device/driver` + Mesa/Vulkan probe | Read-only + link to Displays / Performance |
| **Secure Boot & Lockdown State** | `efivarfs` (`SecureBoot-*`), `/sys/module/lockdown/parameters/lockdown` | Read-only indicator (`nova-securityd`) |
| **Kernel Update & Reboot Required** | `nova-updaterd` (`dnf5` available kernel version vs `uname -r`) | Read-only status + `"Reboot to Apply"` confirmation action |
| **Kernel Errors / Warnings** | `journalctl -k -p warning..err` (via Polkit / `systemd-journal` group) | Collapsible diagnostic viewer & sanitized export bundle |

---

## 5. Performance, Power, Memory & Reliability Defaults

Nova OS adopts upstream Fedora defaults and **requires empirical hardware measurement before tuning**:
- **CPU Frequency Scaling & Profiles:** `intel_pstate` / `amd-pstate-epp` governed dynamically by `power-profiles-daemon` (`tuned-ppd`), already queried by `nova-perfd` and Nova Shell (`Power Saver`, `Balanced`, `Performance`).
- **Thermal Management:** Upstream kernel ACPI thermal zones + `thermald` (Intel) / hardware sensors monitored cleanly via `hwmon` (`nova-perfd`).
- **Memory & ZRAM:** Fedora's `zram-generator` default (observed `7.5 GiB` `/dev/zram0` on the reference host) + upstream PSI (`/proc/pressure/{cpu,memory,io}`) telemetry.
- **Process Scheduler:** Uses the mainline Linux scheduler (`EEVDF` in modern 6.6+/7.x kernels). Nova OS does **not** swap in experimental third-party schedulers (`BORE`, `PDS`, `MuQSS`) or `-O3` compiler tweaks on unverified claims; any future scheduler or sysctl change must prove latency/throughput/battery gains across [KERNEL_TESTING.md](KERNEL_TESTING.md) benchmarks.

---

## 6. Current Implementation vs. Planned Scope

| Area | Implemented Today | Planned (Phases 7–9) |
| :--- | :--- | :--- |
| **Runtime Probes** | `nova-securityd` inspects `/proc/cmdline`, UEFI Secure Boot, `dnf5`; `nova-perfd` inspects `/proc/stat`, `psi`, `hwmon`, GPU/DRM; `DisplayModel` inspects `/sys/class/drm` & EDID; `nova-updaterd` detects Btrfs subvolumes & booted snapshot | Dedicated Kernel Management pane in `nova-settings`, full `/proc/modules` taint & `needs-restarting` check, `akmods` build status probe |
| **Boot & Packaging** | Kickstart templates (`nova-live.ks`, `nova-install.ks`) specify Btrfs subvolumes, ZRAM, SELinux | Fedora `installonly_limit`, `grub2`/`BLS` multi-kernel fallback UI, Lorax Live ISO kernel + initramfs build & QEMU verification |
