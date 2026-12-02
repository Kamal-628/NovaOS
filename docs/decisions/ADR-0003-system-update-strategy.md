# ADR-0003: System Update Strategy

- **Status:** Accepted (Planned Implementation)
- **Date:** 2026-12-02
- **Decision Makers:** Nova OS Architecture Team
- **Scope:** OS package updates, automatic background staging, atomic-like rollback, and application update separation

## Context

Nova OS relies on Fedora RPM packages and DNF5 (`ADR-0001`), while also requiring macOS-grade reliability:
- Automatic, non-disruptive system updates
- Safe reboot-and-apply installation for kernel/compositor/system updates
- Deterministic one-click or boot-menu rollback if an update introduces regressions or boot failures
- Clear separation between base OS updates and user-installed GUI applications

Live-mutating a running desktop's Qt/KWin/Mesa libraries via `dnf upgrade` risks session crashes and half-upgraded states if power is lost mid-transaction.

## Decision

Nova OS will implement a **Transactional Offline DNF5 + Btrfs Snapshot Update Strategy**, managed by a Rust system daemon (`nova-updated`).

### Update Pipeline

1. **System Packages (RPM / DNF5 + Btrfs Snapshots):**
   - `nova-updated` periodically checks signed Nova/Fedora DNF repositories (`libdnf5` / `dnf5`) and downloads RPM payloads in the background without mutating `/usr` or `/etc`.
   - User-space notifications prompt for restart (or schedule during configured maintenance windows).
   - On reboot into `systemd` `system-update.target` (offline update mode):
     1. A **pre-update read-only Btrfs snapshot** of `@root` (and `/etc`) is created under `@snapshots/<id>/snapshot`.
     2. `dnf5 offline` applies the RPM transaction atomically in minimal early-userspace.
     3. A **post-update Btrfs snapshot** is recorded, and a Boot Loader Specification (BLS) entry is registered for the previous known-good snapshot (`Nova OS Rollback - <version>`) in GRUB2/systemd-boot.
     4. On next boot, `nova-healthcheck.service` verifies that `kwin_wayland` and critical system units reach `graphical.target` cleanly before marking the deployment healthy (clearing the automatic boot-counter fallback).

2. **Rollback Mechanism:**
   - **Automatic Fallback:** If boot fails `N` times (default: 2) before `nova-healthcheck.service` marks success, the bootloader automatically selects the previous snapshot BLS entry.
   - **Manual Rollback:** Users can trigger rollback from **Nova Settings → Updates → Recovery** (via `nova-updated` + Polkit) or from the boot menu.

3. **Third-Party GUI Applications (Flatpak):**
   - Desktop applications installed through `Nova Store` from Flatpak remotes update independently in user/system Flatpak ostree storage without requiring system reboots.

## Alternatives Considered

### 1. `bootc` / `rpm-ostree` Image-Based OS
- **Pros:** Strongest immutability guarantees and single-artifact OS testing.
- **Cons:** Replaces standard DNF/RPM package installation workflows and alters Kickstart/Lorax expectations; complicates local developer `dnf` package iteration during early OS bring-up. Could be re-evaluated for a future Nova OS "Immutable Edition" once the core desktop stabilizes.

### 2. Live Online `dnf upgrade` Without Snapshots
- **Pros:** Zero custom update daemon needed.
- **Cons:** High risk of mid-session KWin/Qt crashes, broken ABI during upgrades, and no trivial OS rollback.

## Consequences

### Positive
- Preserves 100% compatibility with Fedora RPMs, DNF5, Kickstart, and Lorax.
- Eliminates mid-session desktop corruption during system upgrades.
- Provides fast, near-zero-overhead Btrfs Copy-on-Write rollback for OS regressions.

### Negative / Risks
- **Mutable `/var` and `/home` State:** Btrfs rollback of `@root` does not automatically downgrade user configs or databases in `@home` or `/var/lib`.
  - *Mitigation:* Keep `@home` and `@var/log` on separate subvolumes so user data is never lost on OS rollback; version user schema migrations forward-compatibly in `NovaKit` and system daemons.
- **Disk Space Exhaustion from Snapshots:** Accumulating Btrfs snapshots can fill smaller SSDs.
  - *Mitigation:* `nova-updated` enforces a strict retention policy (keep last 3 healthy snapshots, auto-prune oldest when free space drops below 15%) and disables updates until sufficient space is available.

## Related Decisions

- [ADR-0001: Distribution Foundation](ADR-0001-distribution-foundation.md)
- [ADR-0005: ISO Build System](ADR-0005-iso-build-system.md)
