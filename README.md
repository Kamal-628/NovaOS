# Nova OS

Nova OS is a publicly downloadable and installable `x86_64` Linux distribution built on **Fedora Linux**, **Wayland + KWin**, **Qt 6 / QML**, **C++20**, and **Rust**, with original Nova branding and a spatial desktop design inspired by macOS Tahoe.

## Repository Overview
- `docs/` — Master architecture, 10-phase roadmap, feature matrix, dependencies, security model, and ADRs.
- `branding/` — Original Nova OS logos, color/typography tokens, and Light/Dark vector wallpapers.
- `design-system/` — `NovaDesignSystem` (`Nova.DesignSystem`) C++20/QML library implementing Nova Glass controls.
- `desktop/` — `nova-shell`, `nova-dock`, `nova-launchpad`, and planned compositor/control-center modules.
- `applications/` — Native desktop applications (`nova-settings` initial working app; planned Finder, Terminal, Store, Quick Look).
- `system/` — Cargo workspace for Rust system/session service foundations (`nova-updater`, `nova-security`, `nova-backup`, `nova-ai`, `nova-network`, `nova-sync`).
- `tests/` — `Qt6::Test`, optional `GTest`, and `Qt6::QuickTest` suites.
- `scripts/` — Local dependency inspection, configure, build, test, and run scripts.

## Quick Start
1. Inspect available dependencies on Fedora:
   ```bash
   ./scripts/check-deps.sh
   ```
2. Configure, build, and run tests:
   ```bash
   ./scripts/build.sh
   ./scripts/test.sh
   ./scripts/run-shell.sh
   ```
