# Nova OS Installer Foundation (`installer/`)

**Status:** Architecture, Anaconda Integration Config & Non-Destructive Validation Foundation
**Reference Docs:** [INSTALLER_ARCHITECTURE.md](../docs/INSTALLER_ARCHITECTURE.md) | [INSTALLER_SECURITY.md](../docs/INSTALLER_SECURITY.md)

This directory holds Nova OS's integration artifacts for Fedora's native installation stack (**Anaconda**, **Anaconda Web UI**, **Blivet**, **Kickstart**, and **Lorax**).

## Directory Layout

- `ARCHITECTURE.md` — Component map and Anaconda/Web UI integration contracts.
- `config/nova-installer.conf` — Anaconda configuration drop-in (`/etc/anaconda/conf.d/90-nova-installer.conf`).
- `profiles/nova-default.conf` — Anaconda OS profile (`/etc/anaconda/profile.d/nova.conf`) extending `fedora`.
- `profiles/install-profiles.json` — Structured Nova installation profile definitions and storage safety floors (`standard`, `encrypted`, `manual`, `vm-test`, `recovery`).
- `branding/nova-branding.css` — PatternFly v6 Cockpit CSS theme (`/usr/share/cockpit/branding/nova/branding.css`) for `anaconda-webui`.
- `anaconda/nova-webui-opener` — Safe `anaconda-webui-opener` executable validating localhost-only Web UI URLs.
- `kickstart/nova-live.ks` — Base Live ISO Kickstart definition (no hardcoded disks, no `clearpart --all`).
- `kickstart/nova-install.ks` — Target installation Kickstart defining `@root`, `@home`, `@var_log`, and `@snapshots` Btrfs subvolumes cleanly.
- `scripts/check-installer-dependencies.sh` — Audits host availability of Anaconda, `pykickstart`, `ksvalidator`, Lorax, `livemedia-creator`, `mkksiso`, `mock`, and QEMU tools.
- `scripts/validate-kickstart.sh` — Non-destructive Kickstart syntax and safety policy validator.
- `tests/` — Synthetic non-destructive storage layout fixtures for unit testing (`tst_installer`).

## Quick Validation

```bash
./installer/scripts/check-installer-dependencies.sh
./installer/scripts/validate-kickstart.sh
./scripts/validate-staging.sh
```

> **Staging Status (Phase 8.2A):** C++ binaries, QML modules, `.desktop` launchers, icons, wallpapers, docs, and offline Rust release daemons (`scripts/stage-rust-daemons.sh`) now install cleanly into a `DESTDIR` staging directory with relocatable runtime path resolution (`-DNOVA_USE_BUILD_TREE_PATHS=OFF`).
>
> **Remaining Integration Work (Phase 8.2B+):** System-level RPM `.spec` files, D-Bus `.service` files, Polkit `.policy` rules, Wayland session `.desktop` registration, Anaconda `installer/` file install rules, `livesys` startup hooks, and Live ISO creation (`livemedia-creator` / `lorax` / `mock`) plus QEMU/OVMF installation boots remain pending before ISO builds. Do **not** run installation tools directly against host disks.
