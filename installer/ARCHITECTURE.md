# Installer Implementation Architecture

See [docs/INSTALLER_ARCHITECTURE.md](../docs/INSTALLER_ARCHITECTURE.md) for the complete architectural design and [docs/INSTALLER_SECURITY.md](../docs/INSTALLER_SECURITY.md) for the storage safety and threat model.

## Integration Mapping (Target LiveOS Rootfs)

| Repository Source | Target LiveOS System Path | Upstream Contract |
| :--- | :--- | :--- |
| `installer/config/nova-installer.conf` | `/etc/anaconda/conf.d/90-nova-installer.conf` | Anaconda `conf.d` INI drop-in overrides |
| `installer/profiles/nova-default.conf` | `/etc/anaconda/profile.d/nova.conf` | Anaconda `profile.d` OS detection & defaults |
| `installer/branding/nova-branding.css` | `/usr/share/cockpit/branding/nova/branding.css` | Cockpit PatternFly v6 branding stylesheet |
| `branding/icons/nova-logo.svg` | `/usr/share/cockpit/branding/nova/logo.svg` | Nova OS badge/wordmark SVG asset |
| `installer/anaconda/nova-webui-opener` | `/usr/libexec/anaconda/nova-webui-opener` | `/usr/libexec/anaconda/webui-desktop` opener executable |
| `installer/kickstart/nova-live.ks` | Lorax / `livemedia-creator` build input | Live ISO composition recipe (Fedora 42+ syntax) |
| `installer/kickstart/nova-install.ks` | Automated VM / guided Kickstart template | Btrfs subvolumes (`@root`, `@home`, `@var_log`, `@snapshots`) + `/boot` ext4 + ESP |

## Why Anaconda Web UI (No Custom Partitioner)

1. `anaconda-webui` + `python3-blivet` + Anaconda DBus modules already implement hardware probing, NVMe/AHCI/MDRAID/LVM, LUKS2 keyslots, GPT/MBR, and UEFI/BLS setup across real hardware.
2. Nova OS avoids fragile custom disk-wiping code and concentrates on clean branding, strict storage defaults (`zstd:1`, Btrfs snapshot subvolume alignment with `nova-updaterd`), post-install OOBE (*Nova Setup Assistant*), and automated validation.
