# Nova Shell (`nova-shell`)

Primary desktop shell prototype built with C++20, Qt 6, QML, `Nova.DesignSystem`, `Nova.Dock`, and `Nova.Launchpad`.

## Implemented Prototype Features
- Dynamic Light/Dark aurora desktop backdrop
- Global Menu Bar synced to the active application context
- Integrated `NovaWindowFrame` workspace card documenting the KWin decoration and protocol integration plan
- Floating Dock (`Nova.Dock`) with animated hover magnification and running state indicators
- Launchpad application launcher overlay (`Nova.Launchpad`) with live filtering
- Launches the sibling `nova-settings` application when built alongside `nova-shell`

## Remaining Work
- Wayland layer-shell anchoring (`wlr-layer-shell-unstable-v1` / `org_kde_plasma_shell`)
- Live `org_kde_kwin_appmenu` + `DBusMenu` global menu ingestion
- Integration with `nova-kwin-plugins`, `nova-control-center`, `nova-notifications`, and `nova-indexd`
