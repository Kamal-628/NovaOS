# Nova OS Graphical Installer (`installer/`)

**Status:** Planned (Phase 8 — see [ADR-0005](../docs/decisions/ADR-0005-iso-build-system.md)).

Will host `nova-installer` (Qt 6/QML + `Nova.DesignSystem`) driving LUKS2 FDE, Btrfs subvolume provisioning (`@root`, `@home`, `@var_log`, `@snapshots`), and BLS bootloader setup.
