# Nova OS Kernel Security, Signing & Recovery Policy

> **Status:** Security Architecture & Boot Recovery Policy
> **Related Security Docs:** [SECURITY.md](SECURITY.md), [INSTALLER_SECURITY.md](INSTALLER_SECURITY.md)

---

## 1. Secure Boot & Cryptographic Trust Chain

Nova OS preserves Fedora Linux's UEFI Secure Boot verification chain end-to-end:

1. **Boot Chain:** UEFI Firmware (Microsoft UEFI CA) → Fedora signed `shimx64.efi` → Fedora signed `grubx64.efi` → Signed `kernel-core` (`vmlinuz`) → `dracut` initramfs → systemd + SELinux init.
2. **Signed Packages & Modules:**
   - All official kernel packages (`kernel`, `kernel-core`, `kernel-modules`, `kernel-modules-extra`) are verified via OpenPGP RPM signatures (`pkg_gpgcheck=1`) in `nova-updaterd` (`rpmkeys -K`) before offline staging.
   - Official in-tree modules carry Fedora kernel build signatures checked against the compiled kernel key ring when `CONFIG_MODULE_SIG_FORCE` / Kernel Lockdown is active.
3. **Out-of-Tree Modules (NVIDIA `akmods` / MOK Workflow):**
   - Because proprietary GPU drivers (e.g., NVIDIA) cannot be pre-signed by Fedora's official release key, Nova OS preserves `akmods` + MOK (Machine Owner Key) enrollment cleanly:
     - When `akmods` builds a local module with `kernel-devel-matched`, `kmodgenca` signs it with the system's local MOK certificate.
     - Users must explicitly enroll that local MOK once via `mokutil --import` and UEFI MokManager reboot UI if Secure Boot is enabled; Nova OS **never** weakens or bypasses Secure Boot silently.
   - `rd.driver.blacklist=nouveau,nova_core modprobe.blacklist=nouveau,nova_core` is added only when user-installed proprietary NVIDIA packages configure it, preventing driver races cleanly.

---

## 2. SELinux & Kernel Lockdown Compatibility

- **SELinux:** Enforced by default (`selinux --enforcing` in Kickstarts, `selinux-policy-targeted`). Kernel LSM hooks mediate daemon confinement (`nova-updated`, `nova-backupd`, `nova-sandboxd`) and Flatpak/Bubblewrap sandboxes.
- **Kernel Lockdown:** Under UEFI Secure Boot, Linux Kernel Lockdown defaults to `integrity` mode:
  - Prevents runtime unsigned kernel code injection (`/dev/mem`, `/dev/kmem`, kexec of unsigned kernels, unverified PCI BAR writes, unsigned `.ko` insertion).
  - Read-only telemetry consumers (`nova-perfd`, `nova-securityd`, `nova-settings`) are specifically engineered to work without disabling Kernel Lockdown (for example, `nova-perfd` handles `EACCES` on Intel RAPL `/sys/class/powercap` energy counters cleanly under kernel CVE-2020-8694 policy rather than requesting unsafe privileges!).

---

## 3. Kernel Update Safety & Multi-Version Retention

Kernel updates are high-risk mutations; a corrupt initramfs or broken GPU driver can render a system unbootable. Nova OS enforces five non-negotiable safeguards:

1. **Multi-Kernel Retention (`installonly_limit >= 3`):**
   - Keeps at least the currently running kernel plus two prior installed kernels and their matching `/boot/loader/entries/*.conf` BLS entries + initramfs images.
2. **Hard Protection Against Deleting Active or Sole Kernel:**
   - DNF5 and `nova-updaterd` retention logic **must never** remove the currently booted `uname -r` kernel or the last remaining known-good kernel/Btrfs snapshot.
3. **Offline Update Execution (`system-update.target`):**
   - Kernel RPM upgrades and `dracut` initramfs generation run inside `dnf5` offline update mode before booting into the new kernel, avoiding live in-place driver mismatches while desktop apps run.
4. **External Module Verification Gate (NVIDIA / `akmods`):**
   - Before promoting a newly installed kernel to default or pruning old kernels, verify whether any active external module package (`akmod-nvidia` / `dkms`) has finished building `nvidia.ko` / matching `kernel-devel-matched` for the target kernel version. If external module builds fail, retain the working prior kernel as selectable fallback!
5. **Pre-Update Btrfs Snapshot + GRUB/BLS Menu Recovery:**
   - Combined with Btrfs `@root` / `@snapshots`, every kernel transaction pairs with an intact prior BLS entry in GRUB2 (`grub2-common`), allowing immediate boot-time recovery by holding `Shift` / tapping `Esc` / selecting a previous kernel or snapshot at the GRUB menu.

---

## 4. Unprivileged User Separation Policy

- Desktop GUIs (`nova-settings`, `nova-security`, `nova-performance`) **never** execute `grubby`, `dracut`, `sysctl -w`, `insmod`, `rmmod`, `mokutil`, or direct `/boot` writes unprivileged.
- Kernel package verification (`rpmkeys -K`), offline upgrade planning, and future BLS/kernel fallback management run solely inside Polkit-authorized root daemons (`nova-updaterd`).
