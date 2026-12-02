# Nova OS System Services (Rust Workspace)

Workspace for Nova OS background and privileged system daemons (`nova-*d`).

## Status
Core domain models, policy validators, and unit tests are implemented here as Phase 5/6 foundations (`In development`). D-Bus (`zbus`), Polkit, `libdnf5`, and systemd unit activation will be wired during Phases 5–6 per `docs/ARCHITECTURE.md`.

## Crates
- `nova-security` — Sandbox & portal permission policy models
- `nova-network` — Network & firewall zone state models
- `nova-updater` — Offline `dnf5` + Btrfs snapshot retention & rollback state machine
- `nova-backup` — Snapshot rotation & destination validation
- `nova-ai` — Action-confirmation gate preventing unapproved tool/shell execution
- `nova-sync` — `NovaDrop` peer transfer & SAS pairing validation
