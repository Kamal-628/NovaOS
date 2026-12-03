# Nova OS Packaging (`packages/`)

Modular Fedora Linux (`x86_64`) RPM specifications and Flatpak/repository scaffolding:

- `rpm/novaos.spec` — Modular RPM spec separating `nova-design-system`, `nova-shell`, `nova-apps`, `nova-daemons`, `nova-selinux`, `nova-installer-config`, and umbrella `novaos`.
- `rpm/nova-release.spec` — Standalone release metadata and systemd user preset defaults (`os-release.d`, `80-nova-session.preset`).
- `rpm/mock/nova-x86_64.cfg` — `mock` chroot configuration for clean offline/isolated RPM builds.
- `rpm/validate-specs.sh` — Non-destructive validator running `rpmspec -P`, `rpmbuild -bs` in a temporary `/tmp` topdir, and `rpmlint` if available.
- `flatpak/` — Reserved for `NovaHub` Flatpak app manifests.
