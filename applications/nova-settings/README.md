# Nova System Settings (`nova-settings`)

Initial working native desktop application built with C++20, Qt 6, QML, and `Nova.DesignSystem`.

## Implemented Scope
- **Appearance:** Live Light/Dark theme toggling, glass opacity presets, and accent color selection via `NovaTheme`.
- **About System:** Real host introspection via `SystemInfoProvider` (reads `/etc/os-release`, kernel version, CPU architecture, Qt runtime version, and hostname).
- **Window Chrome:** Uses `NovaWindowFrame` unified toolbar and traffic-light controls.

## Remaining Work
- Network (`NetworkManager` D-Bus), Bluetooth (`BlueZ` D-Bus), Displays (`kwin_wayland` OutputManagement), Updates (`nova-updated`), and Privacy/Security (`nova-security`) panes.
