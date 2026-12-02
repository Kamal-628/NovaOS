# Nova Finder (`nova-finder`)

Functional graphical file manager built with C++20, Qt 6, QML, `Nova.DesignSystem`, and `Nova.AppKit`.

## Implemented Scope
- Directory browsing with Back/Forward history, Up navigation, and path entry.
- Sidebar quick locations (`Home`, `Desktop`, `Documents`, `Downloads`, `Pictures`) and mounted volumes via `QStorageInfo` + `gio`/`udisksctl` unmount support.
- List, Grid, and Column (Miller columns) views.
- Safe filesystem operations: create folder/file, rename, copy/cut/paste (including recursive directory copy), recursive search, hidden-file toggle, Trash (`QFile::moveToTrash`), and confirmed permanent deletion (`NovaConfirmDialog`).
- File properties inspector (`QMimeDatabase`, permissions, owner, timestamps) and Spacebar Quick Look handoff to `nova-preview`.
