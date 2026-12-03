//! Rollback eligibility, recovery environment inspection, and safe restore planning.

use std::fs;
use std::path::Path;

use crate::btrfs::{check_boot_entries_directory, parse_cmdline_root_subvol, BtrfsTelemetry};
use crate::dnf5::DnfTelemetry;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecoveryTelemetry {
    pub recovery_environment_state: String,
    pub recovery_environment_detail: String,
    pub boot_mode: String,
    pub boot_entries_state: String,
    pub boot_entries_detail: String,
    pub active_booted_system: String,
    pub rollback_status: String,
    pub rollback_eligible: bool,
    pub rollback_candidate_id: u64,
    pub rollback_explanation: String,
    pub recovery_instructions: Vec<String>,
    pub implemented_capabilities: Vec<String>,
    pub planned_capabilities: Vec<String>,
}

pub fn evaluate_rollback_eligibility(
    btrfs: &BtrfsTelemetry,
    dnf: &DnfTelemetry,
) -> (String, bool, u64, String) {
    if !btrfs.is_btrfs_root {
        return (
            "Unsupported".to_string(),
            false,
            0,
            format!(
                "Snapshot rollback is unavailable because root filesystem is '{}' rather than Btrfs.",
                btrfs.root_fstype
            ),
        );
    }
    if !btrfs.supports_safe_snapshot {
        return (
            "Unsupported".to_string(),
            false,
            0,
            format!(
                "Btrfs layout '{}' does not expose an atomic @/@snapshots or snapper rollback tree.",
                btrfs.layout_kind
            ),
        );
    }

    let candidate = btrfs
        .snapshots
        .iter()
        .rev()
        .find(|s| s.healthy && !s.is_active && !s.protects_user_data);

    let Some(prev_good) = candidate else {
        return (
            "NoKnownGoodSnapshot".to_string(),
            false,
            0,
            "No prior non-active healthy root snapshot exists to roll back to yet.".to_string(),
        );
    };

    let interruption_note = if dnf.interrupted_transactions > 0 {
        format!(
            " ({} interrupted/failed DNF5 transaction(s) detected in history.)",
            dnf.interrupted_transactions
        )
    } else {
        String::new()
    };

    (
        "PlanReady".to_string(),
        true,
        prev_good.id,
        format!(
            "Known-good snapshot #{} ({}) verified; automated bootloader switching remains planned for Phase 5/7 while restore plan & Polkit gating are active.{}",
            prev_good.id, prev_good.subvol_path, interruption_note
        ),
    )
}

pub fn build_restore_plan(
    btrfs: &BtrfsTelemetry,
    target_snapshot_id: u64,
) -> Result<Vec<String>, String> {
    if !btrfs.is_btrfs_root || !btrfs.supports_safe_snapshot {
        return Err(
            "Host root filesystem layout does not support Btrfs snapshot rollback.".to_string(),
        );
    }
    let Some(target) = btrfs.snapshots.iter().find(|s| s.id == target_snapshot_id) else {
        return Err(format!("Snapshot #{target_snapshot_id} not found."));
    };
    if target.is_active {
        return Err("Refusing rollback plan to the currently booted active subvolume.".to_string());
    }
    if target.protects_user_data {
        return Err("Refusing system rollback targeting a user data subvolume.".to_string());
    }
    if !target.healthy {
        return Err(
            "Refusing rollback targeting an unhealthy or failed update snapshot.".to_string(),
        );
    }

    Ok(vec![
        format!("1. Verify Polkit authorization (org.novaos.updater.rollback) and keep currently booted subvolume '{}' read-only as fallback.", btrfs.active_booted_subvol),
        "2. Preserve @home / user data subvolumes untouched (no user data overwrite).".to_string(),
        format!("3. Target known-good root snapshot #{} ({}).", target.id, target.subvol_path),
        "4. Update BLS boot entry / default snapshot subvolume at reboot (planned privileged root executor in Phase 7) and verify post-boot health via nova-healthcheck.service.".to_string(),
    ])
}

pub fn collect_recovery_telemetry(btrfs: &BtrfsTelemetry, dnf: &DnfTelemetry) -> RecoveryTelemetry {
    let efi_exists = Path::new("/sys/firmware/efi").exists();
    let boot_mode = if efi_exists {
        "UEFI".to_string()
    } else {
        "BIOS or Container".to_string()
    };
    let (boot_entries_state, boot_entries_detail) =
        check_boot_entries_directory(Path::new("/boot/loader/entries"));

    let cmdline_subvol = fs::read_to_string("/proc/cmdline")
        .ok()
        .map(|c| parse_cmdline_root_subvol(&c))
        .unwrap_or_default();
    let active_booted_system = if !cmdline_subvol.is_empty() {
        format!(
            "fstype={}, kernel subvol={}, mount subvol={}",
            btrfs.root_fstype, cmdline_subvol, btrfs.active_booted_subvol
        )
    } else {
        format!(
            "fstype={}, root subvol={}",
            btrfs.root_fstype,
            if btrfs.active_booted_subvol.is_empty() {
                "/"
            } else {
                btrfs.active_booted_subvol.as_str()
            }
        )
    };

    let rescue_entries = Path::new("/boot").exists()
        && fs::read_dir("/boot")
            .ok()
            .map(|d| {
                d.filter_map(Result::ok)
                    .any(|e| e.file_name().to_string_lossy().contains("rescue"))
            })
            .unwrap_or(false);

    let grubby_present = crate::safe_cmd::trusted_command("grubby")
        .and_then(|mut c| c.arg("--version").output().map_err(|e| e.to_string()))
        .map(|o| o.status.success())
        .unwrap_or(false);

    let (recovery_environment_state, recovery_environment_detail) = if !btrfs.is_btrfs_root {
        (
            "Limited".to_string(),
            format!(
                "Container or non-Btrfs root ({}); rescue kernel and live ISO recovery depend on booted hardware.",
                btrfs.root_fstype
            ),
        )
    } else if btrfs.supports_safe_snapshot || rescue_entries {
        (
            "Available".to_string(),
            format!(
                "Btrfs root layout ({}) active; BLS entries: {}, grubby: {}.",
                btrfs.layout_kind,
                boot_entries_state,
                if grubby_present { "present" } else { "absent" }
            ),
        )
    } else {
        (
            "Partial".to_string(),
            format!(
                "Btrfs root present ({}), no automated snapshot recovery container configured.",
                btrfs.layout_kind
            ),
        )
    };

    let (rollback_status, rollback_eligible, rollback_candidate_id, rollback_explanation) =
        evaluate_rollback_eligibility(btrfs, dnf);

    let mut recovery_instructions = vec![
        "Verify repository trust and RPM OpenPGP signatures before staging any update transaction."
            .to_string(),
        "If an offline or system update was interrupted (`Error` status in DNF5 history), resolve incomplete transactions cleanly before rebooting."
            .to_string(),
        "Never delete the active booted root subvolume or user data subvolumes (`@home` / `/home`)."
            .to_string(),
    ];
    if !btrfs.is_btrfs_root {
        recovery_instructions.push(
            "On live hardware without Btrfs snapshots, boot the Nova OS Live ISO or rescue entry to chroot and run `dnf5 history undo`."
                .to_string(),
        );
    } else {
        recovery_instructions.push(
            "Use boot menu BLS snapshot entry or rescue kernel to boot prior known-good subvolume while preserving `@home` data."
                .to_string(),
        );
    }

    let implemented_capabilities = vec![
        "DNF5 version, repository config, GPG check, and missing key inspection (`dnf5 -C repo info --json`)".to_string(),
        "Available updates & security advisory correlation (`dnf5 check-upgrade --json`, `advisory list --updates --json`)".to_string(),
        "Transaction history & interrupted/failed update detection (`dnf5 history list --json`)".to_string(),
        "RPM OpenPGP key inventory and package signature verification (`rpm -qa gpg-pubkey`, `rpmkeys -K`)".to_string(),
        "Btrfs mount, subvolume layout, active booted root identification, and retention safety filtering".to_string(),
        "Polkit-gated rollback restore-plan verification (`org.novaos.Updater1`)".to_string(),
    ];

    let planned_capabilities = vec![
        "Automated root-privileged `nova-updated` transaction staging & `dnf5 offline` reboot execution".to_string(),
        "Atomic `@snapshots` root subvolume snapshot creation & BLS entry insertion on Btrfs root".to_string(),
        "Boot-time `nova-healthcheck.service` failure counter & unattended BLS snapshot rollback".to_string(),
    ];

    RecoveryTelemetry {
        recovery_environment_state,
        recovery_environment_detail,
        boot_mode,
        boot_entries_state,
        boot_entries_detail,
        active_booted_system,
        rollback_status,
        rollback_eligible,
        rollback_candidate_id,
        rollback_explanation,
        recovery_instructions,
        implemented_capabilities,
        planned_capabilities,
    }
}
