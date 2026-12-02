# ADR-0002: Desktop Architecture

- **Status:** Accepted (Planned Implementation)
- **Date:** 2026-12-02
- **Decision Makers:** Nova OS Architecture Team
- **Scope:** Display server, Wayland compositor integration, desktop shell, global menu, window management effects, and gesture routing

## Context

Nova OS requires a responsive, tear-free, hardware-accelerated Wayland desktop capable of reproducing macOS Tahoe-inspired spatial workflows and visual polish:
- Real-time translucent layered surfaces (*Nova Glass* blur, vibrance, and specular border shading)
- Global menu bar synced to the focused application
- Animated Dock with magnification, running indicators, and window previews
- Mission Control (window exposé + virtual desktop strip), Stage Manager (active workspace + left-edge minimized group strip), Launchpad, Spotlight overlay, Control Center, Notification Center, and Widgets
- 1:1 multi-touch trackpad gestures and Hot Corners
- Robust multi-monitor DPI scaling and hot-plug handling

Building a Wayland compositor from scratch (e.g., using `wlroots` or `Smithay`) would require years of low-level DRM/KMS, atomic modesetting, fractional scaling, XWayland, input method, accessibility, and multi-GPU debugging before reaching parity with mature compositors.

## Decision

Nova OS will use **Wayland with KWin (`kwin_wayland`) as the core compositor**, paired with a **custom, standalone Nova Desktop Shell (`nova-shell`) built in C++20/23, Qt 6, and QML**, without running `plasmashell`.

### Compositor & Shell Split

1. **Compositor Layer (`kwin_wayland` + Nova KWin Plugins):**
   - `kwin_wayland` handles DRM/KMS, `libinput`, fractional scaling, XWayland compatibility, color management, and window lifecycle.
   - Custom **Nova KWin C++ Effects & Scripts** (`nova-kwin-plugins`) implement:
     - `nova-effect-glass`: Dual-pass Kawase backdrop blur + tint/specular edge shader for shell surfaces and `NovaKit` windows.
     - `nova-effect-missioncontrol`: Overview/exposé layout + desktop spaces strip.
     - `nova-effect-stagemanager`: Active app grouping, left-edge live thumbnail rail, and animated stage switching.
     - `nova-effect-hotcorners`: Screen-corner pointer dwell/impulse triggers over D-Bus to `nova-shell`.
     - `nova-gestures`: 3-finger / 4-finger `libinput` swipe & pinch gesture forwarding from KWin to Mission Control, Stage Manager, Desktop Spaces, and Launchpad.

2. **Desktop Shell Process (`nova-shell`):**
   - Single coordinated Qt 6 / QML Wayland client (or modular multi-process surfaces for crash isolation) registering layer surfaces via `wlr-layer-shell-unstable-v1` / `org_kde_plasma_shell` protocols.
   - Hosts: `nova-menubar`, `nova-dock`, `nova-launchpad`, `nova-controlcenter`, `nova-notifications`, `nova-spotlight`, and `nova-osd`.
   - Monitors top-level windows via KWin's window management Wayland protocol (`org_kde_plasma_window_management` / `ext-foreign-toplevel-list-v1` as adopted) and receives active window menu trees via `org_kde_kwin_appmenu` + `com.canonical.dbusmenu`.

3. **Session Startup (`nova-session`):**
   - Custom systemd user target (`nova-session.target`) starting `kwin_wayland`, `nova-shell`, `xdg-desktop-portal-nova`, `pipewire`, and core user daemons (`nova-indexd`, `nova-syncd`, `nova-vaultd`).
   - Display manager: SDDM configured with Wayland greeter (`nova-greeter` QML theme running on `kwin_wayland`).

## Alternatives Considered

### 1. Custom Wayland Compositor from Scratch (`wlroots` / `Smithay`)
- **Pros:** Total control over scene graph and protocols.
- **Cons:** Massive maintenance burden (fractional scaling, HDR/color management, tablet/touchpad quirks, XWayland rootless mode, screen sharing portals, multi-GPU). Delays usable desktop by 18–36 months.

### 2. Styling `plasmashell` with KDE Themes and Plasmoids
- **Pros:** Minimal initial code.
- **Cons:** Produces a themed KDE desktop rather than a cohesive, purpose-built operating system; Plasma panel/applet abstractions fight Stage Manager, unified Launchpad, Control Center state model, and Spotlight architecture.

### 3. GNOME Shell / Mutter Fork
- **Pros:** Mature Wayland compositor.
- **Cons:** JavaScript/GJS + GTK/Clutter stack conflicts with the project's C++/Qt 6/QML technical foundation and lacks native KWin appmenu/window-management protocols.

## Consequences

### Positive
- Production-grade Wayland, XWayland, fractional scaling, multi-monitor, and `libinput` support on day one.
- Complete control over the shell UX (`nova-shell`) and application design language (`NovaKit`) without Plasma's visual or structural baggage.
- Direct C++/Qt 6 alignment between KWin plugins, `nova-shell`, and native Nova applications.

### Negative / Risks
- **KWin Private API Churn:** KWin C++ plugin APIs (`libkwin`) are not guaranteed stable across major KDE Plasma/KWin releases (e.g., 6.x minor/major updates).
  - *Mitigation:* Isolate all KWin `libkwin` calls inside a thin adapter library (`nova-kwin-bridge`), prefer stable Wayland/D-Bus protocols wherever possible, and run automated KWin-bump ABI CI checks against Fedora Rawhide/Branched.
- **Global Menu Compatibility for Non-Qt Apps:** GTK4 and Electron apps may not export `DBusMenu` uniformly.
  - *Mitigation:* Enable `appmenu-gtk-module` / `ayatana` bridges where supported and gracefully display a compact fallback application title + standard window controls in `nova-menubar` when an application exports no global menu.

## Related Decisions

- [ADR-0001: Distribution Foundation](ADR-0001-distribution-foundation.md)
- [ADR-0004: Application Framework](ADR-0004-application-framework.md)
