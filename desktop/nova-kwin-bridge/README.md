# Nova KWin & Wayland Bridge (`nova-kwin-bridge`)

Isolation layer separating compositor and Wayland protocol integration from `nova-shell`.

## Inspected Fedora 45 Interfaces & Availability
- **Installed & Used:**
  - `Qt6::WaylandCompositor` & `Qt6::WaylandCompositorXdgShell` (`6.11.2`): `QWaylandQuickCompositor`, `QWaylandQuickOutput`, `QWaylandXdgShell`, `QWaylandXdgToplevel`, `QWaylandXdgDecorationManagerV1`, `QWaylandXdgOutputManagerV1`, `ShellSurfaceItem`.
  - `libwayland-server` (`1.26.0`) & `wayland-scanner`: Hosts `org_kde_kwin_appmenu_manager` from `/usr/share/qt6/wayland/protocols/appmenu/appmenu.xml`.
  - `Qt6::DBus`: Probes `org.kde.KWin` (`/KWin`, `/Effects`, `/VirtualDesktopManager`) and `org.freedesktop.UPower` on D-Bus when available.
  - `QGuiApplication::screens()`: Live multi-monitor geometry, DPI scaling (`devicePixelRatio`), and hot-plug tracking.
- **Not Installed on Host (Documented Limitations):**
  - `kwin_wayland` / `kwin-devel`: Not installed on Fedora 45 GNOME Workstation. `KWinDBusClient` safely degrades when `org.kde.KWin` is absent, and `NovaWaylandServer` provides a real nested `Qt6::WaylandCompositor` backend.
  - `layer-shell-qt` (`wlr-layer-shell-unstable-v1` client integration): Not installed; `nova-shell` renders its own panel, dock, and overlays directly over its embedded compositor workspace and documents `wlr-layer-shell-unstable-v1` for standalone KWin sessions.
