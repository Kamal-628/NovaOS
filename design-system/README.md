# Nova Design System (`NovaDesignSystem`)

The foundational C++20 and QML UI library (`Nova.DesignSystem`) implementing the **Nova Glass** visual language across `nova-shell` and all native Nova OS applications.

## Features
- `NovaTheme` singleton with reactive Light/Dark mode switching, adjustable glass opacity, and semantic color/geometry tokens.
- `NovaGlassSurface`: Translucent layered backdrop with subtle specular border and animated transitions.
- `NovaWindowFrame`: Unified toolbar/titlebar frame with traffic-light window controls.
- `NovaButton`, `NovaCard`, `NovaTextField`, `NovaMenuBarItem`: Reusable animated controls.

## Status
- **Phase:** Phase 1 / Phase 2 foundation (`In development`).
- **KWin Blur Integration:** Currently renders QML translucent layered fills; Phase 3 will bind `KWin::Effects` dual-pass Kawase backdrop blur behind top-level surfaces via `nova-kwin-bridge`.
