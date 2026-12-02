# Nova Dock (`NovaDock`)

Modular floating dock library (`Nova.Dock`) for `nova-shell`.

## Implemented Scope (Development Prototype)
- `DockModel` (`QAbstractListModel`): Manages pinned/running applications, active state, and launch signals.
- `FloatingDock.qml`: Translucent `NovaGlassSurface` dock with hover scale animations, running dot indicators, and Launchpad trigger.

## Remaining Work
- KWin Wayland layer-shell anchoring (`wlr-layer-shell-unstable-v1`).
- Live minimized window thumbnails via `org_kde_plasma_window_management`.
- Folder Stacks and drag-to-reorder persistence.
