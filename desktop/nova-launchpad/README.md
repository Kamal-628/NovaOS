# Nova Launchpad (`NovaLaunchpad`)

Modular application launcher overlay (`Nova.Launchpad`) linked into `nova-shell`.

## Implemented Scope (Development Prototype)
- `LauncherModel`: Filtered application catalog model with category labels and query filtering.
- `LaunchpadOverlay.qml`: Translucent fullscreen-style launcher overlay with live `NovaTextField` search and animated open/close transitions.

## Remaining Work
- XDG `.desktop` file indexing (`$XDG_DATA_DIRS/applications`).
- Multi-page pagination and drag-to-group application folders.
