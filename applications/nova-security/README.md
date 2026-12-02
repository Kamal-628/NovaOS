# Nova Security Center (`nova-security`)

Real, read-only Linux security inspection application for Nova OS built on Fedora security infrastructure.

## Architecture

1. **Rust Security Assessment Backend (`system/nova-security` / `nova-securityd`)**
   - Unprivileged zero-dependency Rust inspection (`--assess` or interactive `ASSESS\n` / `QUIT\n`).
   - Collects SELinux mode/policy/AVC audit status, `firewall-cmd` fallback telemetry, `lsblk` LUKS/dm-crypt device mapping (never inspecting keys or passphrases), UEFI `efivarfs`/`mokutil` Secure Boot state, TPM (`/sys/class/tpm/tpm0`, `/dev/tpmrm0`), `/proc/cmdline` boot flags, `dnf5 -C check-upgrade` cached security update status, and Flatpak/Bubblewrap/Firejail availability.
   - Reports explicit states (`Enabled`, `Disabled`, `Warning`, `Unsupported`, `Unavailable`, `Permission denied`) and detection sources for every check.
2. **Qt6/D-Bus Service (`org.novaos.Security1` at `/org/novaos/Security`)**
   - Backed by `nova-security-daemon` and `SecurityService`.
   - Overlays live `org.fedoraproject.FirewallD1` system D-Bus zones/rules and `org.freedesktop.portal.Desktop` session portal presence.
   - Computes transparent check rollup (passed / warning / disabled / unavailable counts) and last successful assessment timestamp.
   - Reuses `nova::appkit::PolkitHelper` (`org.freedesktop.PolicyKit1`) for capability inspection and Polkit-gated `PrepareSecurityAction` read-only authorization checks.
3. **Unprivileged Qt 6 / QML Client (`nova-security`)**
   - Communicates exclusively over session D-Bus via non-blocking `QDBusInterface::asyncCall`.
   - Supports on-demand Refresh, explicit check status badges, detection sources, failure explanations, firewall zones/rules, disk encryption inventory, and sandboxing limitations.
