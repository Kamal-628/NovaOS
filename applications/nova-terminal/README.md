# Nova Terminal (`nova-terminal`)

Single-window multi-tab terminal emulator built with C++20, Linux PTYs (`<pty.h>`), Qt 6, QML, `Nova.DesignSystem`, and `Nova.AppKit`.

## Implemented Scope
- **Single Application Window Architecture:** Runs inside `nova-shell`'s single compositor-decorated `NovaWindowFrame` (`NOVA_COMPOSITOR_DECORATED=1`) or a single frameless `NovaAppWindow` frame when standalone, never spawning separate PTY child windows or nested duplicate title bars.
- **Embedded Multi-Tab PTY Sessions:** Each tab directly below the title bar owns an independent real `<pty.h>` (`openpty()` / `fork()` / `setsid()` / `TIOCSCTTY`) child shell process (`$SHELL` / `/bin/bash`) preserving separate working directories and output buffers.
- **Lifecycle & Resize Management:** Graceful per-tab `SIGHUP` -> `SIGTERM` -> `SIGKILL` process-group termination on tab close or window quit (`closeAllTabs`), plus live `TIOCSWINSZ` resize propagation (`SIGWINCH`).
- **Stream & TUI Support:** Stateful ANSI CSI/OSC/CR/BS parsing plus alternate screen buffer switching (`?1049h`/`?1049l`), DECSET `?2004` bracketed paste tracking, copy (`Ctrl+Shift+C`), paste (`Ctrl+Shift+V`, `Shift+Insert`, toolbar **Paste**, and right-click **Copy** / **Paste** context menu), multiline CRLF normalization, non-blocking PTY write retry loop, search (`Ctrl+Shift+F`), font scaling (`Ctrl+=`/`Ctrl+-`), and persisted theme/font preferences via `NovaPreferences`.
- **QEMU Host/Guest Clipboard Note:** Intra-VM Wayland clipboard copy/paste uses `QGuiApplication::clipboard()` (`wl_data_device`). Host-to-guest clipboard sharing additionally requires launching QEMU with SPICE (`-spice ...`, `virtserialport` `com.redhat.spice.0`, `vdagent` chardev) and running `spice-vdagent` inside the guest image (not currently installed in `nova-live.ks` or enabled in `iso/scripts/test-iso-qemu.sh`).
- **Current Limitation:** Terminal output renders in a monotonic text viewport without a full-color 2D SGR cell-grid renderer.
