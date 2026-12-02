# Nova OS — Security Architecture & Threat Model

> **Project Status:** Phase 1 (Architecture & Design System). Controls documented here define mandatory engineering requirements for Phases 2–10.

---

## 1. Security Objectives

Nova OS aims to provide defense-in-depth equivalent to modern desktop operating systems without compromising user ownership or open-source auditability:
1. **Protect Data at Rest:** Default LUKS2 Full-Disk Encryption with optional TPM 2.0 auto-unlock and encrypted credential storage (`nova-vaultd`).
2. **Confine Untrusted Code & Parsers:** Sandbox third-party apps (Flatpak + `xdg-desktop-portal-nova`), untrusted file previewers (`nova-quicklook` / `nova-indexd` extractors in `bwrap`), and web content (`nova-browser`).
3. **Eliminate Unnecessary Root Execution:** GUI apps, `nova-shell`, and `kwin_wayland` run unprivileged; system mutations go through narrow Rust daemons guarded by Polkit and SELinux.
4. **Ensure Supply-Chain Integrity:** Signed RPMs, signed DNF metadata, signed Flatpak commits, and signed Live ISOs.
5. **Privacy-Respecting AI & Telemetry:** Zero silent telemetry; AI features (`nova-aid`) are strictly opt-in with explicit confirmation before any desktop action.

---

## 2. Security Boundaries & Trust Zones

| Trust Zone | Components | Privilege Level | Mandatory Controls |
|---|---|---|---|
| **T0 — Boot & Kernel** | UEFI/Shim, GRUB2/systemd-boot, Linux Kernel, `dracut`, LUKS2 | Ring 0 / Pre-boot | LUKS2 `aes-xts-plain64` + Argon2id KDF; optional TPM2 PCR binding (`systemd-cryptenroll`); Fedora `shim` Secure Boot path |
| **T1 — Privileged System Daemons** | `systemd`, `nova-updated`, `nova-backupd`, `nova-sandboxd`, `firewalld`, `udisks2` | `root` or dedicated system UID | Written in Rust (`nova-*d`); minimal D-Bus surface; Polkit auth (`auth_admin_keep`); SELinux confined domains |
| **T2 — User Session Core** | `kwin_wayland`, `nova-shell`, `xdg-desktop-portal-nova`, `nova-vaultd`, `nova-indexd`, `nova-syncd`, `nova-aid` | Unprivileged User UID | Wayland process isolation (no X11 global keylogging); `SO_PEERCRED` socket auth; `nova-vaultd` memory zeroization & auto-lock |
| **T3 — Native Applications** | `nova-files`, `nova-browser`, `nova-mail`, `nova-settings`, etc. | Unprivileged User UID | No raw disk/system config write access; `nova-mail` HTML views JS-disabled; `nova-browser` Chromium seccomp sandbox |
| **T4 — Untrusted Parsers & Third-Party Apps** | `nova-quicklook` workers, `nova-indexd` extractors, Flatpak apps | Sandboxed (`bwrap` / Flatpak) | `--unshare-net`, read-only minimal mounts, seccomp-bpf filters, mediated via `xdg-desktop-portal-nova` |

---

## 3. Key Security Controls

### 3.1 Full-Disk Encryption (LUKS2 + Optional TPM2)
- `nova-installer` defaults to LUKS2 encryption over the OS partition (`@root`, `@home`, `@var_log`, `@snapshots`) with Argon2id key derivation and a user-recorded recovery passphrase.
- **TPM2 Enrollment Risk Mitigation:** If TPM2 auto-unlock is enabled, binding to PCRs 7 (Secure Boot state) + 11/14 must be paired with user session lock (`sddm`/`kwin_wayland` screen locker) and cold-boot/DMA mitigations (`iommu=force` kernel parameter where supported) so physical theft cannot trivially extract `nova-vaultd` secrets.

### 3.2 Application Sandboxing & Firewall Dashboard (`nova-security`)
- **Firewall:** `firewalld` active by default (`public` / `home` zone drop-by-default for inbound unsolicited connections; mDNS/QUIC ports opened selectively only when `NovaDrop` / local sharing is enabled).
- **SELinux:** Enforcing mode (`targeted`) with custom `nova-selinux` policy modules restricting `nova-*d` daemons to strictly required paths and sockets.
- **Permissions Dashboard:** `nova-security` surfaces active Flatpak/Portal permissions (Camera, Microphone, ScreenCast, Home Folder access, Background Run) so users can inspect and revoke grants at any time.

### 3.3 Password Manager (`nova-vaultd`)
- Master key derived via Argon2id; vault entries encrypted with XChaCha20-Poly1305 AEAD.
- Secrets are locked automatically on idle/suspend/screen-lock; plaintext key material is cleared with `zeroize`.
- Browser autofill (`nova-browser` ↔ `nova-vaultd`) verifies exact origin matching and peer executable/app ID.

### 3.4 AI Desktop Assistant (`nova-aid`) Safeguards
- **Prompt Injection Defense:** Data retrieved from emails, web pages, or indexed files is treated as untrusted data. `nova-aid` separates system tool schemas from untrusted context and **never** executes shell commands, file deletions, or system setting changes autonomously. Every action requires a structured confirmation prompt in `nova-assistant`.
- **Credential Isolation:** Remote AI API keys are stored in `nova-vaultd`, never logged to disk or journald.

### 3.5 Software Supply Chain & Repository Integrity
- Every RPM and `repomd.xml` published to public Nova OS repositories is GPG-signed. `dnf5` enforces `gpgcheck=1` and `repo_gpgcheck=1`.
- Release ISOs ship with detached GPG signatures and SHA-256 manifests.
- CI build secrets and release signing keys are strictly segregated: automated PR CI never has access to release GPG keys.

### 3.6 Performance Center & Hardware Telemetry (`nova-perfd` & `nova-performance`)
- **Unprivileged Telemetry Collection:** `nova-perfd` collects user-readable `/proc` and `/sys` telemetry without setuid or root escalation. Restricted sensors such as Intel RAPL `energy_uj` (mode `0400 root:root` under kernel CVE-2020-8694 mitigations) explicitly report `PermissionDenied` in UI instead of probing or bypassing kernel restrictions.
- **Polkit-Gated Power Profiles:** `PerformanceService` (`org.novaos.Performance1`) enforces `org.freedesktop.PolicyKit1.Authority` checks (`org.novaos.performance.set-profile`) before delegating profile changes to `power-profiles-daemon` or `tuned`, and rejects arbitrary CPU frequency overrides or thermal limit bypasses (`Custom` policy guardrail).
- **Non-Destructive Memory Pressure Guidance:** High PSI memory pressure surfaces clear explanations and user recommendations without autonomously killing processes or writing sysctl kernel memory parameters.

### 3.7 Security Center Read-Only Posture Audit (`nova-securityd` & `nova-security`)
- **Zero-Secret Inspection:** Disk encryption checks inspect block device topology and filesystem types (`lsblk`) only; `nova-securityd` never reads keyfiles, `/etc/crypttab` secrets, LUKS headers/keyslots, or private EFI auth keys.
- **Honest Failure & Permission Reporting:** Restricted kernel/audit paths (such as `/var/log/audit/audit.log`), disabled SELinux kernels, legacy BIOS/container environments without UEFI `efivarfs`, or unavailable `dnf5` metadata report explicit states (`Permission denied`, `Disabled`, `Unsupported`, `Unavailable`) and their exact detection sources instead of synthetic pass results or opaque scores.
- **Polkit & Read-Only Separation:** `SecurityService` (`org.novaos.Security1`) exposes inspection data to unprivileged D-Bus clients and routes action-readiness checks (`PrepareSecurityAction`) through `nova::appkit::PolkitHelper` (`org.freedesktop.PolicyKit1.Authority`), keeping SELinux, `firewalld`, bootloader, and storage configuration read-only in this foundation release.

### 3.8 Update & Recovery Integrity Safeguards (`nova-updaterd` & `nova-updater`)
- **No Signature Bypass:** `nova-updaterd` and `UpdaterService` (`org.novaos.Updater1`) never disable `pkg_gpgcheck`, never auto-import unknown OpenPGP signing keys, and distinguish `Verified` (`digests signatures OK`), `MissingKey` (`NOKEY`), `Unsigned` (`digests OK` without signatures), and `InvalidSignature` honestly via `rpmkeys -K`.
- **Snapshot & User Data Protection:** Btrfs snapshot layout inspection never assumes a single subvolume layout across installations, protects `@home`/`/home` user-data subvolumes, active booted snapshots, pinned snapshots, and the sole working system snapshot from retention pruning or rollback overwrite, and reports non-Btrfs/container layouts as `Unsupported`.
- **Polkit & Input Validation:** Unprivileged GUI operates strictly over session D-Bus; invalid D-Bus action names, newline command-injection attempts, path traversal, and unauthorized Polkit calls are rejected before invoking worker or planning checks.

### 3.9 Backup & Restore Cryptographic & Containment Controls (`nova-backupd` & `nova-backup`)
- **Authenticated Encryption:** Encrypted backups use OpenSSL `libcrypto` (`PBKDF2-HMAC-SHA256` at `600,000` iterations with 16-byte `RAND_bytes` salts and `AES-256-GCM` 1 MiB chunked AEAD containers `NVBK1` + encrypted `manifest.enc` with AAD chunk/manifest binding). Passphrases are scrubbed from key buffers on drop, accepted via D-Bus/stdin memory or optional `secret-tool` Secret Service keyring, and **never** written to config files, audit logs, or URLs.
- **Symlink & Traversal Containment:** `nova-backupd` refuses symlinks pointing outside the selected backup source scope, refuses `..` traversal and protected OS roots (`/`, `/boot`, `/usr`, `/etc`, `/proc`, `/sys`, `/dev`), verifies manifest digests/AEAD tags and blob SHA-256 hashes before restoring, requires explicit overwrite confirmation on file conflicts, and never deletes the sole remaining valid backup.
- **Privilege Separation:** GUI runs unprivileged over `org.novaos.Backup1`; external/system backup paths and schedule policy changes require `PolkitHelper` authorization.

### 3.10 Installer & Storage Safety Boundaries (`installer/`)
- **No Unattended Host Wipe:** Nova OS Kickstarts and Anaconda configurations omit `clearpart --all` and forbid hardcoded `/dev/sda` or `/dev/nvme0n1` target paths; guided and manual installations require interactive confirmation (`docs/INSTALLER_SECURITY.md`).
- **Dual-Boot & Firmware Preservation:** Shared FAT32 EFI System Partitions with existing OS loaders are preserved by default in manual/dual-boot workflows, and encrypted `/boot/efi` configurations are rejected.
- **Web UI Opener Boundary & Non-Destructive CI:** `installer/anaconda/nova-webui-opener` permits only loopback URLs (`127.0.0.1` / `localhost`), and all installer validation tests (`tst_installer`) execute strictly against temporary files and synthetic JSON disk fixtures with zero real block-device writes.

---

## 4. Vulnerability Reporting & Legal Compliance

- **Responsible Disclosure:** Security advisories and `SECURITY.md` contact channels will be established before Phase 9 Public Beta.
- **No Credential Exposure:** Contributors must never commit API tokens, private keys, signing certificates, or user data to Git.
- **IP & Trademark Hygiene:** No proprietary Apple code, reverse-engineered private APIs, or copyrighted assets are permitted anywhere in Nova OS.
