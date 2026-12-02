# Nova OS Installer Architecture

> **Status:** Foundation / Architecture & Declarative Configuration
> **Target Foundation:** Fedora Linux x86_64 (Fedora 43+ baseline; verified against Fedora 45 packaging `anaconda-core 45.30`, `anaconda-webui 90`, `python3-blivet 3.14.2`, `python3-kickstart 3.77`)
> **Scope Notice:** This document specifies Nova OS's Anaconda + Kickstart + Lorax installer architecture and the configuration/validation foundation present in `installer/`. A full bootable Live ISO has **not** yet been built or booted in QEMU/hardware because `lorax`, `livemedia-creator`, `mkksiso`, and `mock` are not installed on the current host and ISO media builds are deferred to Phase 8 verification.

---

## 1. Strategic Choice: Fedora Native Installation Stack

Nova OS uses Fedora's upstream installation stack rather than writing an independent disk partitioner or rootfs installer engine:

| Layer | Technology | Role in Nova OS |
| :--- | :--- | :--- |
| **Installation Engine** | **Anaconda** (`anaconda-core`, `anaconda-live`, `anaconda-webui`, `anaconda-tui`) | Orchestrates storage probing, LUKS2 formatting, Btrfs subvolume layout, RPM/Live image deployment, bootloader (`grub2` / BLS) installation, and user/locale setup over Anaconda DBus modules. |
| **Storage Engine** | **Blivet** (`python3-blivet`, `blivet-data`) | Executes device discovery, GPT partitioning, EFI/BIOS boot partition placement, LUKS2 encryption, and Btrfs subvolume creation inside Anaconda's Storage DBus module. |
| **Declarative Config** | **Fedora Kickstart** (`pykickstart`) | Defines unattended/automated live-image composition (`nova-live.ks`) and declarative target installation defaults (`nova-install.ks`) validated offline before ISO assembly. |
| **Media Tooling** | **Lorax** (`lorax`, `livemedia-creator`, `mkksiso`) | Produces reproducible bootable Live ISO images and Kickstart-injected test media (planned for Phase 8 ISO pipeline). |
| **Graphical UI** | **Anaconda Web UI** (`anaconda-webui` over `cockpit-ws`) + **Nova Branding** | Renders the browser-based PatternFly v6 guided installer launched by `/usr/libexec/anaconda/webui-desktop` (`anaconda-webui-opener` contract) with custom Nova Light/Dark CSS tokens, followed post-reboot by Nova Setup Assistant (OOBE). |

### Official Upstream References
- [Anaconda Documentation](https://anaconda-installer.readthedocs.io/en/latest/)
- [Anaconda Profiles & Configuration Reference](https://anaconda-installer.readthedocs.io/en/latest/configuration-files.html)
- [Anaconda Web UI Architecture (`rhinstaller/anaconda-webui`)](https://github.com/rhinstaller/anaconda-webui)
- [Pykickstart Reference (`rhinstaller/pykickstart`)](https://pykickstart.readthedocs.io/en/latest/)
- [Lorax & livemedia-creator Documentation](https://weldr.io/lorax/)
- [Blivet Storage Library](https://blivet.readthedocs.io/en/latest/)

---

## 2. Host Compatibility Audit Findings (Fedora 42–45)

Auditing `.github/workflows/ci.yml` (`fedora:42`) alongside the installed host packages on **Fedora Linux 45** revealed critical architectural constraints that shape Nova OS's installer integration:

1. **Web UI Transition (Fedora 42 → Fedora 43+):**
   - Fedora 42 introduced `anaconda-webui` as the default installer UI for Workstation Live.
   - Fedora 43 expanded `anaconda-webui` across all Fedora Spins and KDE variants.
   - On the inspected Fedora 45 system, `anaconda-core-45.30-1.fc45`, `anaconda-live-45.30-1.fc45`, `anaconda-webui-90-1.fc45`, `anaconda-tui-45.30-1.fc45`, `cockpit-ws-373-1.fc45`, `python3-blivet-3.14.2-4.fc45`, and `python3-kickstart-3.77-1.fc45` are installed, while the legacy GTK `anaconda-gui` package is **not** installed.
2. **Branding Mechanism Change (`branding.css` vs GTK `custom_stylesheet`):**
   - The legacy `anaconda.conf` `[User Interface] custom_stylesheet` directive applies **only** to GTK (`anaconda-gui`) and does **not** style `anaconda-webui`.
   - `anaconda-webui` serves `/usr/share/cockpit/anaconda-webui/index.html` through `cockpit-ws`, loading `../../static/branding.css` from `/usr/share/cockpit/branding/<ID>/branding.css`. Custom Nova Light/Dark styling must therefore target Cockpit PatternFly v6 tokens (`--pf-t--global--color--brand--default`, `.pf-v6-theme-dark .anaconda`, `.anaconda`, `#badge`, `#brand::before`).
3. **Custom Opener Contract (`anaconda-webui-opener`):**
   - `/usr/libexec/anaconda/webui-desktop` searches for `anaconda-webui-opener` or `webui_web_engine` configuration to launch the local `http://localhost:<port>/cockpit/@localhost/anaconda-webui/index.html` URL inside a sandboxed kiosk browser / Qt WebEngine / Wayland surface during a Live session.
4. **Legacy GTK Addons Unsupported in Web UI:**
   - Anaconda Web UI intentionally rejects legacy GTK third-party addon spokes. Any Nova post-install customization belongs in post-reboot **Nova Setup Assistant (OOBE)** (`org.novaos.SetupAssistant`) or Kickstart `%post` hooks rather than patching Anaconda core Python code.
5. **Toolchain Availability Status:**
   - Currently available on host: `python3-kickstart` (via Python `pykickstart.parser` / `pykickstart.version`), `anaconda-core`, `anaconda-webui`, `anaconda-tui`, `python3-blivet`.
   - Currently **missing** on host (reported accurately by `installer/scripts/check-installer-dependencies.sh`): `ksvalidator` standalone CLI binary, `lorax`, `livemedia-creator`, `mkksiso`, `mock`.

---

## 3. High-Level System Architecture

```mermaid
flowchart TD
    LiveBoot["Live ISO Boot (GRUB2 / systemd LiveOS)"] --> NovaSession["Nova Wayland Live Session (nova-shell)"]
    NovaSession --> Opener["Nova Web UI Opener (installer/anaconda/nova-webui-opener)"]
    Opener --> Liveinst["Anaconda Runner (liveinst / pyanaconda)"]
    Conf["Profile & Drop-in Config (nova-default.conf + 90-nova-installer.conf)"] --> Liveinst
    Branding["Cockpit PatternFly v6 Theme (nova-branding.css)"] --> WebUI["Anaconda Web UI (cockpit-ws)"]
    Liveinst --> WebUI
    Liveinst --> StorageMod["Anaconda Storage DBus + Blivet"]
    Liveinst --> PayloadMod["Anaconda Payload DBus (LiveOS / DNF5)"]
    Liveinst --> BootMod["Anaconda Bootloader DBus (GRUB2 / BLS + EFI)"]
    StorageMod --> TargetDisk["Target Disk (GPT + ESP + ext4 /boot + LUKS2/Btrfs)"]
    BootMod --> Reboot["First Reboot into Installed System"]
    Reboot --> OOBE["Nova Setup Assistant (Qt 6 / QML OOBE)"]
```

---

## 4. Five Architectural Component Domains

### 4.1 Installation Media & Kickstart Composition (`installer/kickstart/`)
- `nova-live.ks` captures the declarative Live ISO recipe (`lang`, `keyboard`, `timezone`, SELinux `enforcing`, Firewalld, NetworkManager, ZRAM, base desktop package groups, Nova package set, offline `%post` systemd defaults) without destructive host commands.
- `nova-install.ks` captures declarative target install defaults for automated VM testing (`--interactive` / VM Kickstart injection only; zero `clearpart --all` and zero hardcoded `/dev/sda` or `/dev/nvme0n1`).
- Composition relies on upstream Lorax (`livemedia-creator` / `mkksiso`) in a mock/containerized build environment once ISO build tooling is installed.

### 4.2 Anaconda Profile, Drop-in Config & Web UI Branding (`installer/config/`, `installer/profiles/`, `installer/branding/`, `installer/anaconda/`)
- `installer/profiles/nova-default.conf` ships as an Anaconda profile (`/etc/anaconda/profile.d/nova.conf`) extending `base_profile = fedora` and matching `os_id = nova` (`variant_id = desktop`).
- `installer/config/nova-installer.conf` provides the drop-in overrides (`/etc/anaconda/conf.d/90-nova-installer.conf`) configuring:
  - `[Bootloader]`: `efi_dir = nova`, `menu_auto_hide = True`, `type = DEFAULT`.
  - `[Storage]`: `default_scheme = BTRFS`, `btrfs_compression = zstd:1`, `luks_version = luks2`, `gpt_discoverable_partitions = True`, `disk_label_type = gpt`.
  - `[Storage Constraints]`: `swap_is_recommended = False` (Nova defaults to `zram-generator`), `/boot >= 1 GiB`, `/boot/efi >= 500 MiB`.
  - `[User Interface]`: hides legacy server/corporate pages if inapplicable, enforces passphrase/password quality policies for `root`, `user`, and `luks` without forcing weak defaults.
- `installer/branding/nova-branding.css` maps Nova OS design tokens (`#0EA5E9`, `#6366F1`, `#14B8A6`, dark `#0D1117`, light `#F8FAFC`) onto PatternFly v6 Cockpit variables and Nova SVG wordmark/badge classes.
- `installer/anaconda/nova-webui-opener` implements the `anaconda-webui-opener` interface to display Anaconda Web UI securely over localhost (`127.0.0.1` / `localhost` only, validating scheme and URL before invoking a browser/viewer).

### 4.3 Target Storage, Encryption & Subvolume Layout Model
Because Anaconda's `default_partitioning` creates plain mountpoint subvolume names (`root`, `home`), whereas Nova's Btrfs rollback architecture (`nova-updater` / `nova-updaterd` snapshot layout) expects explicit subvolumes (`@root`, `@home`, `@var_log`, `@snapshots`), Nova aligns both layers:

| Partition / Volume | Filesystem / Format | Mountpoint / Subvolume | Minimum Size | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **ESP** (UEFI) | `FAT32` (`efi`) | `/boot/efi` | `600 MiB` | UEFI GRUB2 / shim bootloader & Nova EFI directory (`\EFI\nova`). |
| **BIOS Boot** (GPT Legacy BIOS only) | `biosboot` | None | `2 MiB` | GRUB2 stage 1.5 embedding on non-UEFI GPT disks. |
| **Boot Partition** | `ext4` | `/boot` | `1024 MiB` | Kernel (`vmlinuz`), `initramfs`, and BLS loader entries readable by GRUB2 before LUKS unlock. |
| **System Container** | `btrfs` (optionally inside **LUKS2** + Argon2id) | Pool `nova_sys` | `>= 20 GiB` | Root storage pool (`compress=zstd:1`, `discard=async`, `noatime`). |
| ↳ `@root` | Btrfs subvolume | `/` | Dynamic | Operating system root (`/usr`, `/etc`, `/var` except logs/snapshots). |
| ↳ `@home` | Btrfs subvolume | `/home` | Dynamic | User data isolated from root OS rollbacks. |
| ↳ `@var_log` | Btrfs subvolume | `/var/log` | Dynamic | Persistent audit/journal logs across OS rollbacks. |
| ↳ `@snapshots` | Btrfs subvolume | `/.snapshots` | Dynamic | Read-only system snapshots managed safely by `nova-updaterd`. |
| **Memory Swap** | `zram` (`zram-generator`) | Kernel RAM swap | Auto (`<= 8 GiB`) | Avoids disk swap wear and leaks across encrypted volumes. |

- **Anaconda Kernel Args:** Bootloader configuration emits `rootflags=subvol=@root` automatically when `@root` is mounted at `/` (`pyanaconda/modules/storage/bootloader/`).
- **TPM2 Auto-Unlock Policy:** Deferred safely to post-install user enrollment via `systemd-cryptenroll --tpm2-device=auto` after passphrase verification (never silently replacing strong LUKS2 recovery keys during install).

### 4.4 Post-Install OOBE Boundary (Anaconda vs Nova Setup Assistant)
- **Handled inside Anaconda (Live session, root install):** Disk selection, encryption passphrase creation, guided/manual partitioning, base OS deployment, initial timezone/keyboard/hostname, bootloader installation, and optional admin user creation.
- **Handled post-reboot inside Nova Setup Assistant (first boot, user session):** Wi-Fi / telemetry-free privacy toggles, appearance theme selection (Nova Light/Dark glass), Nova Backup destination setup, optional TPM2 LUKS enrollment guidance, and Flatpak/DNF5 initial update prompts.

### 4.5 Offline Validation & CI Foundation (`installer/scripts/`, `tests/unit/tst_installer.cpp`)
- `validate-kickstart.sh` validates `.ks` syntax using `ksvalidator` if available or falls back to `python3` (`pykickstart.parser.KickstartParser`), plus static safety checks banning `clearpart --all` and hardcoded `/dev/sda` / `/dev/nvme0n1` device targets.
- `check-installer-dependencies.sh` reports exact host availability for `anaconda`, `anaconda-webui`, `anaconda-tui`, `pykickstart`, `ksvalidator`, `lorax`, `livemedia-creator`, `mkksiso`, `mock`, `btrfs`, `cryptsetup`, and `qemu-system-x86_64`.
- `installer/tests/` provides synthetic non-destructive partition layout JSON fixtures (clean UEFI+LUKS2+Btrfs, dual-boot EFI preservation, and unsafe/insufficient-space rejection) tested by `tst_installer`.

---

## 5. Three Target Storage Workflows

1. **Workflow A — Guided Clean Install (`standard` / `encrypted` profiles):**
   - Inspects selected empty or explicitly user-approved disk.
   - Pre-flight check confirms minimum size (`>= 24 GiB` recommended, hard floor `20 GiB`), UEFI ESP >= `500 MiB` or GPT BIOS boot `2 MiB`, `/boot >= 1024 MiB`, and explicit user confirmation (`"erase_confirmed": true`) in guided/manual flows.
   - Creates GPT + ESP + ext4 `/boot` + optional LUKS2 container + Btrfs pool with `@root`, `@home`, `@var_log`, `@snapshots`.
2. **Workflow B — Dual-Boot / Shared EFI Preservation (`manual` profile):**
   - Detects existing `/boot/efi` (FAT32 ESP with third-party bootloaders such as `\EFI\Microsoft` or `\EFI\fedora`) and preserves the existing ESP **without reformatting it**.
   - Requires existing unallocated space (`>= 20 GiB`) or user-designated target partitions; refuses automatic full-disk wipe if foreign OS bootloaders or mounted partitions exist.
3. **Workflow C — Manual / Custom Partitioning (`manual` / `vm` / `recovery` profiles):**
   - Lets advanced users assign mountpoints manually through Anaconda Web UI's Blivet storage editor while preserving mandatory constraints (`/` present, `/boot` unencrypted ext4 if root is LUKS2, `/boot/efi` untouched unless explicitly scheduled for creation/format by the user, and explicit refusal of encrypted `/boot/efi`).
   - `nova-recovery` live troubleshooting profile opens storage strictly read-only / inspection mode unless explicit recovery actions are chosen.
