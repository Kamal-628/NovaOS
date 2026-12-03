//! Read-only Btrfs filesystem, subvolume layout, snapshot, and retention inspection.

use std::fs;
use std::path::Path;

use crate::has_sufficient_update_space;
use crate::json_min::{parse_json, JsonValue};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MountEntry {
    pub fstype: String,
    pub source: String,
    pub target: String,
    pub options: String,
    pub subvol: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BtrfsSubvolume {
    pub id: u64,
    pub gen_num: u64,
    pub top_level: u64,
    pub path: String,
    pub is_user_data: bool,
    pub is_snapshot_dir: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ManagedSnapshotEntry {
    pub id: u64,
    pub subvol_path: String,
    pub timestamp: String,
    pub description: String,
    pub tool: String,
    pub healthy: bool,
    pub pinned: bool,
    pub is_active: bool,
    pub protects_user_data: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BtrfsTelemetry {
    pub root_fstype: String,
    pub is_btrfs_root: bool,
    pub btrfs_progs_available: bool,
    pub btrfs_progs_version: String,
    pub snapper_available: bool,
    pub active_booted_subvol: String,
    pub layout_kind: String,
    pub supports_safe_snapshot: bool,
    pub snapshot_readiness_state: String,
    pub snapshot_readiness_detail: String,
    pub root_free_bytes: u64,
    pub root_total_bytes: u64,
    pub has_update_space: bool,
    pub mounts: Vec<MountEntry>,
    pub subvolumes: Vec<BtrfsSubvolume>,
    pub snapshots: Vec<ManagedSnapshotEntry>,
    pub prunable_snapshot_ids: Vec<u64>,
}

pub fn extract_subvol_option(options: &str) -> String {
    for opt in options.split(',') {
        let trimmed = opt.trim();
        if let Some(val) = trimmed.strip_prefix("subvol=") {
            return val.to_string();
        }
    }
    String::new()
}

pub fn parse_findmnt_entries(raw: &str) -> Vec<MountEntry> {
    let mut list = Vec::new();
    for line in raw.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let parts: Vec<&str> = trimmed.splitn(4, char::is_whitespace).collect();
        if parts.len() < 3 {
            continue;
        }
        let fstype = parts[0].trim().to_string();
        let source = parts[1].trim().to_string();
        let target = parts[2].trim().to_string();
        let options = parts.get(3).copied().unwrap_or("").trim().to_string();
        let subvol = extract_subvol_option(&options);
        list.push(MountEntry {
            fstype,
            source,
            target,
            options,
            subvol,
        });
    }
    list
}

pub fn is_user_data_subvolume(path: &str) -> bool {
    let norm = path.trim().trim_start_matches('/').to_ascii_lowercase();
    norm == "home"
        || norm == "@home"
        || norm == "var/home"
        || norm.starts_with("@home/")
        || norm.starts_with("home/")
        || norm.starts_with("var/home/")
}

pub fn parse_btrfs_subvolume_list(raw: &str) -> Vec<BtrfsSubvolume> {
    let mut out = Vec::new();
    for line in raw.lines() {
        let trimmed = line.trim();
        if !trimmed.starts_with("ID ") {
            continue;
        }
        let tokens: Vec<&str> = trimmed.split_whitespace().collect();
        let id = tokens
            .get(1)
            .and_then(|s| s.parse::<u64>().ok())
            .unwrap_or(0);
        let gen_num = tokens
            .iter()
            .position(|&t| t == "gen")
            .and_then(|idx| tokens.get(idx + 1))
            .and_then(|s| s.parse::<u64>().ok())
            .unwrap_or(0);
        let top_level = tokens
            .iter()
            .position(|&t| t == "top" || t == "level")
            .and_then(|idx| {
                if tokens.get(idx) == Some(&"top") && tokens.get(idx + 1) == Some(&"level") {
                    tokens.get(idx + 2).and_then(|s| s.parse::<u64>().ok())
                } else {
                    None
                }
            })
            .unwrap_or(0);
        let path = tokens
            .iter()
            .position(|&t| t == "path")
            .map(|idx| tokens[idx + 1..].join(" "))
            .unwrap_or_default();
        if id == 0 || path.is_empty() {
            continue;
        }
        let is_user_data = is_user_data_subvolume(&path);
        let lower = path.to_ascii_lowercase();
        let is_snapshot_dir = lower.contains("@snapshots") || lower.contains(".snapshots");
        out.push(BtrfsSubvolume {
            id,
            gen_num,
            top_level,
            path,
            is_user_data,
            is_snapshot_dir,
        });
    }
    out
}

pub fn detect_subvolume_layout(
    mounts: &[MountEntry],
    subvolumes: &[BtrfsSubvolume],
    snapper_available: bool,
) -> (String, String, bool, String) {
    let root_mount = mounts.iter().find(|m| m.target == "/");
    let root_fstype = root_mount
        .map(|m| m.fstype.clone())
        .unwrap_or_else(|| "unknown".to_string());
    let btrfs_mounts: Vec<&MountEntry> = mounts.iter().filter(|m| m.fstype == "btrfs").collect();

    if root_fstype != "btrfs" {
        if btrfs_mounts.is_empty() {
            return (
                "NonBtrfs".to_string(),
                String::new(),
                false,
                format!(
                    "Root filesystem is '{root_fstype}'; Btrfs atomic root snapshots require a Btrfs root filesystem."
                ),
            );
        }
        return (
            "ContainerOrMixedBtrfs".to_string(),
            btrfs_mounts
                .iter()
                .map(|m| m.subvol.clone())
                .find(|s| !s.is_empty())
                .unwrap_or_else(|| "/".to_string()),
            false,
            format!(
                "Root filesystem '/' is '{root_fstype}' (container/overlay), while Btrfs host subvolumes are mounted elsewhere; full OS root snapshot unsupported in this environment."
            ),
        );
    }

    let active_subvol = root_mount
        .map(|m| m.subvol.clone())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "/".to_string());

    let has_at_layout = subvolumes
        .iter()
        .any(|s| s.path == "@snapshots" || s.path.starts_with("@snapshots/"))
        || (subvolumes
            .iter()
            .any(|s| s.path == "@" || s.path == "@root")
            && mounts.iter().any(|m| m.subvol.contains("@snapshots")));
    let has_snapper_layout =
        snapper_available || subvolumes.iter().any(|s| s.path.contains(".snapshots"));
    let has_fedora_root_home = subvolumes
        .iter()
        .any(|s| s.path == "root" || s.path == "/root")
        && subvolumes
            .iter()
            .any(|s| s.path == "home" || s.path == "/home");

    if has_at_layout {
        (
            "FlatSubvolAtLayout".to_string(),
            active_subvol,
            true,
            "Flat Btrfs subvolume layout (@ / @home / @snapshots) supports safe atomic pre-update snapshots without snapshotting user data."
                .to_string(),
        )
    } else if has_snapper_layout {
        (
            "SnapperLayout".to_string(),
            active_subvol,
            true,
            "Snapper-compatible Btrfs layout (.snapshots) supports root pre-update snapshots."
                .to_string(),
        )
    } else if has_fedora_root_home {
        (
            "FedoraDefaultRootHome".to_string(),
            active_subvol,
            false,
            "Fedora Btrfs root/home subvolume separation detected without a dedicated @snapshots/.snapshots container subvolume; refusing implicit nested snapshot."
                .to_string(),
        )
    } else if active_subvol == "/" && subvolumes.is_empty() {
        (
            "FlatRootNoSubvolAccess".to_string(),
            active_subvol,
            false,
            "Btrfs root uses default top-level subvolume or subvolume listing requires root privileges; refusing unsafe implicit snapshot."
                .to_string(),
        )
    } else {
        (
            "CustomSubvolumeLayout".to_string(),
            active_subvol,
            false,
            "Custom Btrfs subvolume layout lacks recognized @/@snapshots or snapper hierarchy; manual snapshot path configuration required."
                .to_string(),
        )
    }
}

pub fn parse_snapper_json_list(raw: &str, active_subvol: &str) -> Vec<ManagedSnapshotEntry> {
    let Some(root) = parse_json(raw.trim()) else {
        return Vec::new();
    };
    let arr = root
        .as_object()
        .and_then(|m| m.values().next())
        .and_then(JsonValue::as_array)
        .or_else(|| root.as_array());
    let Some(items) = arr else {
        return Vec::new();
    };
    let mut out = Vec::with_capacity(items.len());
    for item in items {
        let id = item.get("number").and_then(JsonValue::as_u64).unwrap_or(0);
        if id == 0 {
            continue;
        }
        let subvol_path = format!(".snapshots/{id}/snapshot");
        let timestamp = item
            .get("date")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();
        let description = item
            .get("description")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string();
        let cleanup = item
            .get("cleanup")
            .and_then(JsonValue::as_str)
            .unwrap_or("");
        let is_active = item
            .get("active")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false)
            || (!active_subvol.is_empty() && active_subvol == subvol_path);
        let healthy = !description.to_ascii_lowercase().contains("failed");
        out.push(ManagedSnapshotEntry {
            id,
            subvol_path,
            timestamp,
            description,
            tool: "snapper".to_string(),
            healthy,
            pinned: cleanup.is_empty(),
            is_active,
            protects_user_data: false,
        });
    }
    out
}

/// Safe retention filter: never prunes active, pinned, user-data, or the sole working system snapshot.
pub fn select_safe_prunable_snapshot_ids(
    snapshots: &[ManagedSnapshotEntry],
    keep_healthy: usize,
) -> Vec<u64> {
    let working_system_count = snapshots
        .iter()
        .filter(|s| s.healthy && !s.protects_user_data)
        .count();
    let active_id = snapshots
        .iter()
        .find(|s| s.is_active)
        .map(|s| s.id)
        .unwrap_or(0);
    let mut healthy_kept = 0usize;
    let mut prunable = Vec::new();

    for snap in snapshots.iter().rev() {
        if snap.protects_user_data {
            continue;
        }
        if snap.id == active_id || snap.pinned || snap.is_active {
            if snap.healthy {
                healthy_kept += 1;
            }
            continue;
        }
        // Never delete the last remaining working system snapshot on the host.
        if snap.healthy && (working_system_count <= 1 || healthy_kept < keep_healthy) {
            healthy_kept += 1;
            continue;
        }
        prunable.push(snap.id);
    }
    prunable.reverse();
    prunable
}

pub fn evaluate_pre_update_snapshot_readiness(
    is_btrfs_root: bool,
    supports_safe_snapshot: bool,
    free_bytes: u64,
    total_bytes: u64,
) -> (&'static str, String) {
    if !is_btrfs_root {
        return (
            "Unsupported",
            "Pre-update snapshots disabled: root filesystem is not Btrfs.".to_string(),
        );
    }
    if !supports_safe_snapshot {
        return (
            "Unsupported",
            "Pre-update snapshots skipped: active Btrfs subvolume layout cannot be safely snapshotted without explicit configuration.".to_string(),
        );
    }
    if total_bytes == 0 || free_bytes > total_bytes {
        return (
            "Unavailable",
            "Pre-update snapshot blocked: root filesystem free-space metrics unavailable or invalid."
                .to_string(),
        );
    }
    if !has_sufficient_update_space(free_bytes, total_bytes) {
        return (
            "InsufficientSpace",
            "Pre-update snapshot blocked: less than 15% free root space available.".to_string(),
        );
    }
    (
        "Ready",
        "Pre-update root snapshot layout validated (>=15% free space; user data subvolumes isolated)."
            .to_string(),
    )
}

fn query_root_statvfs() -> (u64, u64) {
    let Ok(mut cmd) = crate::safe_cmd::trusted_command("df") else {
        return (0, 0);
    };
    let Ok(out) = cmd.args(["-B1", "--output=avail,size", "/"]).output() else {
        return (0, 0);
    };
    if !out.status.success() {
        return (0, 0);
    }
    let text = String::from_utf8_lossy(&out.stdout);
    let Some(data_line) = text.lines().nth(1) else {
        return (0, 0);
    };
    let mut nums = data_line.split_whitespace();
    let free = nums.next().and_then(|s| s.parse::<u64>().ok()).unwrap_or(0);
    let total = nums.next().and_then(|s| s.parse::<u64>().ok()).unwrap_or(0);
    (free, total)
}

pub fn collect_btrfs_telemetry() -> BtrfsTelemetry {
    let mounts = crate::safe_cmd::trusted_command("findmnt")
        .ok()
        .and_then(|mut c| {
            c.args(["-rn", "-o", "FSTYPE,SOURCE,TARGET,OPTIONS"])
                .output()
                .ok()
        })
        .filter(|o| o.status.success())
        .map(|o| parse_findmnt_entries(&String::from_utf8_lossy(&o.stdout)))
        .unwrap_or_default();

    let (btrfs_progs_available, btrfs_progs_version) =
        match crate::safe_cmd::trusted_command("btrfs")
            .and_then(|mut c| c.arg("--version").output().map_err(|e| e.to_string()))
        {
            Ok(o) if o.status.success() => (
                true,
                String::from_utf8_lossy(&o.stdout)
                    .lines()
                    .next()
                    .unwrap_or("")
                    .trim()
                    .to_string(),
            ),
            _ => (false, String::new()),
        };

    let snapper_available = crate::safe_cmd::trusted_command("snapper")
        .and_then(|mut c| c.arg("--version").output().map_err(|e| e.to_string()))
        .map(|o| o.status.success())
        .unwrap_or(false);

    let subvolumes = if btrfs_progs_available {
        // Unprivileged callers generally receive EPERM unless delegated; handle honestly.
        let try_paths = ["/", "/var", "/home"];
        let mut found = Vec::new();
        for p in try_paths {
            if let Ok(mut cmd) = crate::safe_cmd::trusted_command("btrfs") {
                if let Ok(o) = cmd.args(["subvolume", "list", p]).output() {
                    if o.status.success() {
                        let parsed =
                            parse_btrfs_subvolume_list(&String::from_utf8_lossy(&o.stdout));
                        if !parsed.is_empty() {
                            found = parsed;
                            break;
                        }
                    }
                }
            }
        }
        found
    } else {
        Vec::new()
    };

    let (layout_kind, active_booted_subvol, supports_safe_snapshot, layout_detail) =
        detect_subvolume_layout(&mounts, &subvolumes, snapper_available);

    let root_fstype = mounts
        .iter()
        .find(|m| m.target == "/")
        .map(|m| m.fstype.clone())
        .unwrap_or_else(|| "unknown".to_string());
    let is_btrfs_root = root_fstype == "btrfs";
    let (root_free_bytes, root_total_bytes) = query_root_statvfs();
    let has_update_space = has_sufficient_update_space(root_free_bytes, root_total_bytes);

    let (snap_state, snap_detail) = evaluate_pre_update_snapshot_readiness(
        is_btrfs_root,
        supports_safe_snapshot,
        root_free_bytes,
        root_total_bytes,
    );

    let mut snapshots = if snapper_available {
        crate::safe_cmd::trusted_command("snapper")
            .ok()
            .and_then(|mut c| c.args(["--jsonout", "list"]).output().ok())
            .filter(|o| o.status.success())
            .map(|o| {
                parse_snapper_json_list(&String::from_utf8_lossy(&o.stdout), &active_booted_subvol)
            })
            .unwrap_or_default()
    } else {
        Vec::new()
    };

    if snapshots.is_empty() {
        for sv in subvolumes
            .iter()
            .filter(|s| s.is_snapshot_dir && !s.is_user_data)
        {
            let is_active = !active_booted_subvol.is_empty() && sv.path == active_booted_subvol;
            snapshots.push(ManagedSnapshotEntry {
                id: sv.id,
                subvol_path: sv.path.clone(),
                timestamp: String::new(),
                description: format!("Btrfs subvolume id {} (top level {})", sv.id, sv.top_level),
                tool: "btrfs-progs".to_string(),
                healthy: true,
                pinned: false,
                is_active,
                protects_user_data: sv.is_user_data,
            });
        }
    }

    let prunable_snapshot_ids = select_safe_prunable_snapshot_ids(&snapshots, 3);
    let combined_detail = if supports_safe_snapshot {
        snap_detail
    } else {
        format!("{snap_detail} ({layout_detail})")
    };

    BtrfsTelemetry {
        root_fstype,
        is_btrfs_root,
        btrfs_progs_available,
        btrfs_progs_version,
        snapper_available,
        active_booted_subvol,
        layout_kind,
        supports_safe_snapshot,
        snapshot_readiness_state: snap_state.to_string(),
        snapshot_readiness_detail: combined_detail,
        root_free_bytes,
        root_total_bytes,
        has_update_space,
        mounts,
        subvolumes,
        snapshots,
        prunable_snapshot_ids,
    }
}

/// Ensures Btrfs telemetry ignores empty paths cleanly; keeps `/proc/cmdline` readable safely.
pub fn parse_cmdline_root_subvol(cmdline: &str) -> String {
    for token in cmdline.split_whitespace() {
        if let Some(rest) = token.strip_prefix("rootflags=") {
            let sub = extract_subvol_option(rest);
            if !sub.is_empty() {
                return sub;
            }
        }
    }
    String::new()
}

pub fn check_boot_entries_directory(dir: &Path) -> (String, String) {
    match fs::read_dir(dir) {
        Ok(entries) => {
            let count = entries
                .filter_map(Result::ok)
                .filter(|e| e.file_name().to_string_lossy().ends_with(".conf"))
                .count();
            (
                "Readable".to_string(),
                format!(
                    "{count} BLS bootloader entry file(s) visible in {}",
                    dir.display()
                ),
            )
        }
        Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied => (
            "PermissionDenied".to_string(),
            format!(
                "{} exists (listing requires root privileges)",
                dir.display()
            ),
        ),
        Err(_) => (
            "Unavailable".to_string(),
            format!("{} absent in this environment", dir.display()),
        ),
    }
}
