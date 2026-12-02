# ADR-0004: Application Framework

- **Status:** Accepted (Planned Implementation)
- **Date:** 2026-12-02
- **Decision Makers:** Nova OS Architecture Team
- **Scope:** UI toolkit, design system, desktop application language, system daemon language, and IPC/sandbox boundaries

## Context

Nova OS needs a unified, cohesive native application ecosystem (Files, Settings, Browser, Mail, Calendar, Notes, Photos, Music, Video, Vault, Store, Security, Backup, Assistant) that feels unmistakably native, responds at 60–120+ FPS on Wayland, integrates with the global menu bar and Quick Look, and maintains strict privilege separation between unprivileged GUI apps and privileged system services.

## Decision

Nova OS adopts a **dual-tier language and framework architecture**:

1. **Desktop Shell & Native Applications — C++20/23 + Qt 6 + QML + `NovaKit`:**
   - All native GUI applications and `nova-shell` are written in **C++20/23** (logic, models, native bindings, `QtWebEngine`, `QtMultimedia`, KWin/Wayland integration) and **QML** (declarative UI, fluid spring animations, shaders).
   - A shared design-system library, **`NovaKit` (`libnovakit` + QML module `org.novaos.kit`)**, provides standardized controls, Nova Glass surfaces, unified toolbars, global menu registration (`QMenuBar` / `DBusMenu` bridge), adaptive dark/light themes, keyboard shortcuts, and accessibility (AT-SPI2).

2. **Privileged & Background System Services — Rust (`nova-*d`):**
   - System and security-critical daemons (`nova-updated`, `nova-vaultd`, `nova-backupd`, `nova-indexd`, `nova-syncd`, `nova-aid`, `nova-sandboxd`) are written in **Rust** to eliminate memory-safety vulnerabilities (buffer overflows, use-after-free) in parser-, network-, crypto-, and root-privileged code paths.

3. **Inter-Process Communication (IPC) & Authorization:**
   - **Session & System Bus:** D-Bus (`zbus` in Rust; `QtDBus` in C++) for typed control interfaces, signals, and service activation.
   - **High-Throughput Streaming / Bulk Data:** Unix domain sockets (framed protobuf/CBOR or shared `memfd` buffers) for AI token streaming, Quick Look preview buffers, and local peer transfers (`NovaDrop`).
   - **Sandboxed Application Access:** XDG Desktop Portals (`xdg-desktop-portal-nova`) mediate file pickers, screenshots, screencasts, camera/mic, notifications, and background permissions for Flatpak/confined apps.
   - **Privilege Escalation:** `Polkit` (`polkit-1`) authorizes sensitive actions (`nova-updated`, `nova-security` firewall changes, `nova-backupd` system snapshots, `nova-installer` disk writes). GUI applications never run as `root`.

## Alternatives Considered

### 1. GTK 4 / `libadwaita`
- **Pros:** Strong GNOME ecosystem.
- **Cons:** Weak integration with KWin global menu / plasma-shell Wayland protocols; diverges from the required Qt 6/QML/C++ technical foundation.

### 2. Pure Rust GUI (Iced / Slint / `gtk4-rs`)
- **Pros:** Single language across stack.
- **Cons:** Lack mature Wayland IME, AT-SPI2 accessibility, `QtWebEngine`-grade browser embedding, and KWin C++ plugin interoperability.

### 3. Electron / Web Technologies for Core Apps
- **Pros:** Rapid UI prototyping.
- **Cons:** High memory footprint, poor startup latency, non-native Wayland/global-menu integration, and inconsistent desktop feel.

## Consequences

### Positive
- Memory-safe Rust where privilege, cryptography, network parsing, and filesystem indexing occur; high-velocity Qt 6/QML/C++ where GPU-accelerated desktop UI, KWin integration, and multimedia/web engines excel.
- Consistent UI/UX across every native app via `NovaKit` without duplicating styling code.
- Clean security boundary: GUI crashes cannot corrupt system services, and privileged operations require explicit Polkit or XDG Portal authorization.

### Negative / Risks
- **Cross-Language Tooling Complexity:** Building and packaging both CMake/C++/Qt6 and Cargo/Rust targets inside Fedora RPM (`mock`) requires disciplined spec templates and vendored Rust crate tarballs for offline `mock` builds.
  - *Mitigation:* Standardize RPM macros (`cargo-rpm` / `rust-packaging` + `cmake` macros) and CI workflows early in Phase 1.
- **`QtWebEngine` Security Burden:** `nova-browser` relies on `qt6-qtwebengine` (Chromium-derived), requiring rapid rebuilds/tracking of Fedora's `qt6-qtwebengine` security updates.

## Related Decisions

- [ADR-0002: Desktop Architecture](ADR-0002-desktop-architecture.md)
- [ADR-0003: System Update Strategy](ADR-0003-system-update-strategy.md)
