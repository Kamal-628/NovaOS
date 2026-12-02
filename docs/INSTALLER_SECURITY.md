# Nova OS Installer Security & Storage Safety Model

> **Status:** Foundation Policy & Automated Static Enforcement
> **Related Security Policy:** [SECURITY.md](SECURITY.md) (Trust Zones T0–T4 and Privilege Separation)

---

## 1. Threat Model & Trust Boundaries

An operating system installer executes with full block-device (`CAP_SYS_ADMIN`, root storage DBus, LUKS, partition table write) authority inside a Live session. A single configuration error, unvalidated device path, or silent fallback can destroy host operating systems, dual-boot EFI partitions, or user data.

| Trust Boundary | Mechanism | Enforcement |
| :--- | :--- | :--- |
| **Static Kickstart Safety** | No default wipe or fixed block device | All Kickstarts in `installer/kickstart/` are statically checked to forbid `clearpart --all` and hardcoded `/dev/sda`, `/dev/sdb`, `/dev/vda`, or `/dev/nvme0n1` targets. |
| **Runtime Disk Target Selection** | Explicit interactive or isolated VM binding | Production installs require interactive disk selection in Anaconda Web UI; automated Kickstarts apply only inside disposable QEMU/KVM VM tests or explicit user selection. |
| **Dual-Boot & Foreign OS Protection** | Shared ESP preservation | Installer storage profiles forbid reformatting pre-existing FAT32 EFI System Partitions when foreign `\EFI\*` bootloaders are detected unless the user manually deletes/recreates them in custom partitioning. |
| **Cryptographic Disk Protection** | LUKS2 + Argon2id + unencrypted minimal `/boot` | Encrypted profile mandates LUKS2 (`--luks-version=luks2`), enforces passphrase policy, keeps `/boot/efi` and `/boot` appropriately formatted for GRUB2 boot, and avoids cleartext on-disk swap partitions (uses ZRAM). |
| **Localhost UI Boundary** | `anaconda-webui-opener` URL whitelist | The Web UI opener accepts only `http://127.0.0.1:<port>/...` or `http://localhost:<port>/...`, rejects remote URLs, and never exposes `cockpit-ws` on external network interfaces. |
| **Host Development Safety** | Strict non-destructive CI & dev tests | Unit/CI tests run offline against synthetic JSON disk fixtures and temporary files; they never invoke `parted`, `wipefs`, `mkfs.*`, `cryptsetup`, `btrfs`, `grub2-install`, `efibootmgr`, or `livemedia-creator` against real host hardware. |

---

## 2. Destructive-Operation Safeguards

1. **Zero Silent Full-Disk Erases:**
   - Default Kickstarts and installer profile configs omit `clearpart --all` and `zerombr`.
   - Profile schema validates that destructive plans require an explicit `requires_explicit_confirmation: true` flag and an explicit target identifier before execution in Anaconda Web UI.
2. **Minimum Space & Partition Floor Enforcement:**
   - `/boot/efi` floor: `500 MiB` (`600 MiB` recommended to avoid cross-OS ESP exhaustion).
   - `/boot` floor: `1024 MiB` (`ext4`) to hold multiple kernel/initramfs images and snapshots safely.
   - Root container floor: `20 GiB` minimum (`24 GiB`+ recommended for `@root`, `@home`, `@var_log`, `@snapshots`).
3. **Dual-Boot & Unknown Filesystem Handling:**
   - If a layout fixture or probe shows existing unknown partitions, mounted partitions, missing ESP with insufficient unallocated space, or an attempted format of a foreign EFI partition in a dual-boot profile, validation **fails closed** and refuses plan approval.
4. **Installer Source Integrity:**
   - Live ISO composition (Phase 8) uses signed Fedora / Nova RPM repositories with GPG verification (`gpgcheck=1`, `repo_gpgcheck` where available) and publishes SHA-256 + GPG signatures alongside the ISO image.
5. **No Fake Installation Progress or Simulated Disk Writes:**
   - Nova OS strictly prohibits simulated progress bars or mock storage backends in production code. Every installation step maps 1:1 to real Anaconda DBus / Blivet state transitions.

---

## 3. LUKS2 & Key Management Policy

- **Cipher & Header:** LUKS2 (`luks_version = luks2`) with modern KDF (Argon2id via Fedora cryptsetup defaults).
- **Passphrase Policy:** Configured in `installer/config/nova-installer.conf` (`[User Interface] password_policies`) to prevent empty LUKS passphrases and guide users toward high-entropy recovery passphrases.
- **No Unaudited Key Escrows:** Neither Nova OS nor Anaconda transmits encryption keys, recovery keys, or hardware identifiers over the network.
- **TPM2 Policy:** Hardware-backed TPM2 auto-unlock is optional post-install via `systemd-cryptenroll` only after the user possesses and confirms their primary LUKS2 passphrase.

---

## 4. Verification Status & Honest Limits

| Security Control | Verified Now (Offline) | Requires Future ISO / QEMU Phase 8 Gate |
| :--- | :--- | :--- |
| Kickstart syntax validation (`pykickstart`) | **Yes** (`validate-kickstart.sh` + `tst_installer`) | Re-verify after adding full Live ISO package list |
| Ban on `clearpart --all` & hardcoded block devices | **Yes** (regex + parser inspection in CI/tests) | Maintain in `mkksiso` VM test wrapper |
| Anaconda `.conf` INI structure & Web UI CSS sanity | **Yes** (`tst_installer`) | Visual & runtime inspection in `anaconda-webui` session |
| Synthetic storage layout safety / dual-boot rejection | **Yes** (fixture JSON tests in `tst_installer`) | Real Blivet probing on UEFI/OVMF VM virtual NVMe disk |
| End-to-end encrypted install + reboot + recovery | **No** (no ISO built yet) | Automated QEMU/KVM + OVMF + `swtpm` boot-to-desktop verification |
