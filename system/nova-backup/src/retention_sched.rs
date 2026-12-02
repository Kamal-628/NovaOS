//! Backup retention policy (never deletes the sole valid backup) + systemd user timer preview.

use std::collections::HashSet;
use std::fs;
use std::path::Path;
use std::process::Command;

use crate::destinations::probe_destination_connectivity;
use crate::engine::{
    blobs_dir, is_valid_backup_id, list_backups_unlocked, load_manifest_unlocked, snapshots_dir,
    BackupMeta, EntryKind, RepoLockGuard,
};
use crate::fd_safe::DirFd;
use crate::json_min::{escape_json, parse_json, push_json_str_array, JsonValue};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ScheduleConfig {
    pub frequency: String,
    pub custom_hours: u64,
    pub keep_count: usize,
    pub auto_detect_destination: bool,
    pub destination_path: String,
    pub sources: Vec<String>,
    pub pause_requested: bool,
}

impl Default for ScheduleConfig {
    fn default() -> Self {
        Self {
            frequency: "Manual".to_string(),
            custom_hours: 24,
            keep_count: 5,
            auto_detect_destination: true,
            destination_path: String::new(),
            sources: Vec::new(),
            pause_requested: false,
        }
    }
}

/// Returns backup IDs eligible for retention removal while preserving at least `keep_count`
/// valid backups and NEVER deleting the sole remaining valid backup.
pub fn select_prunable_backup_ids(backups: &[BackupMeta], keep_count: usize) -> Vec<String> {
    let min_keep = keep_count.max(1);
    let valid: Vec<&BackupMeta> = backups
        .iter()
        .filter(|b| b.status == "Completed" && b.integrity_state != "Corrupted")
        .collect();

    if valid.len() <= 1 || valid.len() <= min_keep {
        return Vec::new();
    }

    // `backups` is sorted newest-first; keep newest `min_keep` valid snapshots.
    valid[min_keep..].iter().map(|b| b.id.clone()).collect()
}

pub fn prune_old_backups(
    dest_dir: &Path,
    keep_count: usize,
    passphrase: Option<&str>,
) -> Result<Vec<String>, String> {
    let dest_str = dest_dir.to_string_lossy().to_string();
    let (connected, writable, _, _, detail) = probe_destination_connectivity(&dest_str);
    if !connected || !writable {
        return Err(detail);
    }

    let _repo_lock = RepoLockGuard::acquire(dest_dir)?;
    let backups = list_backups_unlocked(dest_dir);
    if backups.is_empty() {
        return Ok(Vec::new());
    }
    let prunable = select_prunable_backup_ids(&backups, keep_count);

    let snaps = snapshots_dir(dest_dir);
    let snaps_fd = DirFd::open_root(&snaps)?;
    let mut removed = Vec::new();
    for id in &prunable {
        if !is_valid_backup_id(id) {
            continue;
        }
        let target = snaps.join(id);
        if fs::symlink_metadata(&target)
            .map(|m| m.is_dir())
            .unwrap_or(false)
        {
            let snap_fd = snaps_fd.open_subdir_nofollow(id)?;
            if let Ok(entries) = fs::read_dir(&target) {
                for f in entries.filter_map(Result::ok) {
                    let fname = f.file_name().to_string_lossy().to_string();
                    snap_fd.unlink_file(&fname)?;
                }
            }
            drop(snap_fd);
            snaps_fd.unlink_empty_subdir(id)?;
            removed.push(id.clone());
        }
    }
    if !removed.is_empty() {
        let _ = snaps_fd.sync_dir();
    }

    // Reclaim unreferenced blobs ONLY if all remaining manifests can be inspected cleanly.
    let remaining = list_backups_unlocked(dest_dir);
    let mut live_blobs: HashSet<String> = HashSet::new();
    let mut all_manifests_readable = true;
    for meta in &remaining {
        if meta.status != "Completed" {
            all_manifests_readable = false;
            continue;
        }
        match load_manifest_unlocked(dest_dir, &meta.id, passphrase) {
            Ok(m) => {
                for entry in m.entries {
                    if entry.kind == EntryKind::File && !entry.blob_rel.is_empty() {
                        live_blobs.insert(entry.blob_rel);
                    }
                }
            }
            Err(_) => {
                // Fail closed: never delete blobs if an encrypted/locked manifest cannot be read!
                all_manifests_readable = false;
            }
        }
    }

    if all_manifests_readable {
        let bdir = blobs_dir(dest_dir);
        let blobs_root_fd = DirFd::open_root(&bdir)?;
        let prefixes = fs::read_dir(&bdir)
            .map_err(|e| format!("read blob repository root {} failed: {e}", bdir.display()))?;
        for pre_entry in prefixes.filter_map(Result::ok) {
            let pre_name = pre_entry.file_name().to_string_lossy().to_string();
            let ft = pre_entry
                .file_type()
                .map_err(|e| format!("inspect blob prefix '{pre_name}' failed: {e}"))?;
            if ft.is_symlink() {
                return Err(format!(
                    "Security error: malicious symlink '{pre_name}' inside blob repository"
                ));
            }
            if !ft.is_dir() {
                continue;
            }
            let prefix_fd = blobs_root_fd.open_subdir_nofollow(&pre_name)?;
            let pre_path = pre_entry.path();
            let files = fs::read_dir(&pre_path)
                .map_err(|e| format!("read blob prefix '{pre_name}' failed: {e}"))?;
            for f in files.filter_map(Result::ok) {
                let fname = f.file_name().to_string_lossy().to_string();
                let fft = f
                    .file_type()
                    .map_err(|e| format!("inspect blob '{pre_name}/{fname}' failed: {e}"))?;
                if fft.is_symlink() {
                    return Err(format!(
                        "Security error: malicious symlinked blob '{pre_name}/{fname}'"
                    ));
                }
                if !fft.is_file() || fname.starts_with(".tmp-") {
                    continue;
                }
                let rel = format!("{pre_name}/{fname}");
                if !live_blobs.contains(&rel) {
                    // Unlink strictly relative to verified prefix_fd so deletion cannot escape repo
                    prefix_fd.unlink_file(&fname)?;
                }
            }
            let _ = prefix_fd.sync_dir();
        }
    }

    Ok(removed)
}

pub fn generate_systemd_timer_units(cfg: &ScheduleConfig) -> (String, String) {
    let on_calendar = match cfg.frequency.to_ascii_lowercase().as_str() {
        "daily" => "OnCalendar=daily\nRandomizedDelaySec=15m".to_string(),
        "weekly" => "OnCalendar=weekly\nRandomizedDelaySec=1h".to_string(),
        "custom" => format!("OnUnitActiveSec={}h", cfg.custom_hours.clamp(1, 720)),
        _ => "# Manual backups only (timer inactive)".to_string(),
    };

    let service_unit = "[Unit]\n\
Description=Nova Backup Scheduled Snapshot Service\n\
After=local-fs.target\n\
\n\
[Service]\n\
Type=oneshot\n\
ExecStart=/usr/bin/nova-backup-daemon --run-scheduled\n\
IOSchedulingClass=idle\n\
Nice=15\n"
        .to_string();

    let timer_unit = format!(
        "[Unit]\n\
Description=Nova Backup Schedule ({})\n\
\n\
[Timer]\n\
{}\n\
Persistent=true\n\
\n\
[Install]\n\
WantedBy=timers.target\n",
        cfg.frequency, on_calendar
    );

    (service_unit, timer_unit)
}

pub fn probe_systemd_timer_status() -> String {
    match Command::new("systemctl")
        .args(["--user", "is-active", "nova-backup.timer"])
        .output()
    {
        Ok(o) => {
            let txt = String::from_utf8_lossy(&o.stdout).trim().to_string();
            if txt.is_empty() {
                String::from_utf8_lossy(&o.stderr).trim().to_string()
            } else {
                txt
            }
        }
        Err(_) => "systemd --user unavailable".to_string(),
    }
}

pub fn save_schedule_config(config_path: &Path, cfg: &ScheduleConfig) -> Result<(), String> {
    if let Some(parent) = config_path.parent() {
        fs::create_dir_all(parent).map_err(|e| format!("mkdir schedule config failed: {e}"))?;
    }
    let json = schedule_to_json(cfg);
    fs::write(config_path, json.as_bytes())
        .map_err(|e| format!("write schedule config failed: {e}"))
}

pub fn load_schedule_config(config_path: &Path) -> ScheduleConfig {
    let Ok(raw) = fs::read_to_string(config_path) else {
        return ScheduleConfig::default();
    };
    let Some(val) = parse_json(raw.trim()) else {
        return ScheduleConfig::default();
    };
    ScheduleConfig {
        frequency: val
            .get("frequency")
            .and_then(JsonValue::as_str)
            .unwrap_or("Manual")
            .to_string(),
        custom_hours: val
            .get("customHours")
            .and_then(JsonValue::as_u64)
            .unwrap_or(24)
            .clamp(1, 720),
        keep_count: val
            .get("keepCount")
            .and_then(JsonValue::as_u64)
            .unwrap_or(5)
            .clamp(1, 100) as usize,
        auto_detect_destination: val
            .get("autoDetectDestination")
            .and_then(JsonValue::as_bool)
            .unwrap_or(true),
        destination_path: val
            .get("destinationPath")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .to_string(),
        sources: val
            .get("sources")
            .and_then(JsonValue::as_array)
            .map(|a| {
                a.iter()
                    .filter_map(JsonValue::as_str)
                    .map(str::to_string)
                    .collect()
            })
            .unwrap_or_default(),
        pause_requested: val
            .get("pauseRequested")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false),
    }
}

pub fn schedule_to_json(cfg: &ScheduleConfig) -> String {
    use std::fmt::Write as _;
    let mut s = String::with_capacity(256);
    let _ = write!(
        s,
        "{{\"frequency\":\"{}\",\"customHours\":{},\"keepCount\":{},\"autoDetectDestination\":{},\"destinationPath\":\"{}\",\"pauseRequested\":{},\"sources\":",
        escape_json(&cfg.frequency),
        cfg.custom_hours,
        cfg.keep_count,
        cfg.auto_detect_destination,
        escape_json(&cfg.destination_path),
        cfg.pause_requested,
    );
    push_json_str_array(&mut s, &cfg.sources);
    s.push('}');
    s
}
