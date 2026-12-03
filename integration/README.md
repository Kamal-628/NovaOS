# System Integration (`integration/`)

Phase 8.2B-2 OS integration assets for Nova OS on Fedora Linux (`x86_64`):

- `dbus-1/services/`: D-Bus session activation `.service` descriptors matching `org.novaos.{Backup1,Performance1,Security1,Updater1,Shell1,Settings1}`.
- `dbus-1/session.d/` & `dbus-1/system.d/`: Session bus access rules and system-bus `org.novaos` name reservation guard.
- `polkit-1/actions/`: Polkit `.policy` action definitions matching the exact action IDs enforced in `BackupService`, `PerformanceService`, `SecurityService`, and `UpdaterService`.
- `systemd/user/`: User session units (`nova-*-daemon.service`, `nova-kwin-wayland.service`, `nova-shell.service`, `nova-session.target`).
- `session/` & `sddm/`: Wayland session `.desktop` (`/usr/share/wayland-sessions/nova-wayland.desktop`), `/usr/bin/nova-wayland-session` launcher, and SDDM Wayland drop-in (`90-nova-wayland.conf`).
- `tmpfiles.d/`: System runtime directory permissions (`/run/novaos`, `/var/lib/novaos`, `/var/log/novaos`).
- `selinux/`: Modular SELinux policy (`nova_os.te`, `nova_os.fc`, built as `nova_os.pp` when `checkmodule`/`semodule_package` are installed).
