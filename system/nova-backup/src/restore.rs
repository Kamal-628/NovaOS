//! Integrity-verified restore preview, conflict detection, and safe file/directory restoration.

use std::collections::HashMap;
use std::fmt::Write as _;
use std::fs;
use std::io;
use std::os::unix::fs::PermissionsExt;
use std::path::{Component, Path, PathBuf};
use std::time::{Duration, UNIX_EPOCH};

use crate::crypto::{
    decrypt_and_verify_handle, derive_key_pbkdf2, hex_decode, hex_encode, random_bytes,
    sha256_bytes, sha256_file_handle, ZeroizingKey, PBKDF2_ITERS, SALT_LEN,
};
use crate::engine::{
    is_safe_manifest_rel_path, load_manifest_in_repo, open_blob_read_checked,
    verify_backup_in_repo, EntryKind, ManifestEntry, RepoLockGuard,
};
use crate::fd_safe::{
    open_anchored_abs_dir, stat_abs_path_nofollow, DirFd, TargetKind, TargetStat,
};
use crate::is_safe_restore_destination;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RestorePlanItem {
    pub rel_path: String,
    pub target_path: String,
    pub kind: String,
    pub size: u64,
    pub conflict: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RestorePreviewResult {
    pub backup_id: String,
    pub integrity_verified: bool,
    pub item_count: usize,
    pub conflict_count: usize,
    pub conflicts: Vec<String>,
    pub items: Vec<RestorePlanItem>,
    pub preview_token: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RestoreExecuteResult {
    pub backup_id: String,
    pub state: String,
    pub restored_files: u64,
    pub restored_dirs: u64,
    pub verified_bytes: u64,
    pub skipped_conflicts: u64,
    pub detail: String,
}

fn canonical_safe_target(target_dir: &str) -> Result<PathBuf, String> {
    if !is_safe_restore_destination(target_dir) {
        return Err(format!(
            "Unsafe or forbidden restore destination '{target_dir}'"
        ));
    }
    let p = Path::new(target_dir);
    if p.exists() {
        // Anchored from `/` via openat2/O_NOFOLLOW so intermediate ancestor symlinks cannot redirect target.
        let _dir_fd = open_anchored_abs_dir(p, false)?;
        let canon =
            fs::canonicalize(p).map_err(|e| format!("Cannot canonicalize restore target: {e}"))?;
        if !is_safe_restore_destination(&canon.to_string_lossy()) {
            return Err(
                "Canonical restore destination resolves to a protected system directory"
                    .to_string(),
            );
        }
        Ok(canon)
    } else {
        // Validate existing parent chain from anchored `/` without following symlinks
        let mut probe = p.to_path_buf();
        while !probe.exists() {
            let Some(parent) = probe.parent() else {
                return Err("Invalid restore target path".to_string());
            };
            probe = parent.to_path_buf();
        }
        let _anc_fd = open_anchored_abs_dir(&probe, false)?;
        Ok(p.to_path_buf())
    }
}

fn select_matching_entries<'a>(
    entries: &'a [ManifestEntry],
    rel_filter: Option<&str>,
) -> Result<Vec<&'a ManifestEntry>, String> {
    let filter = rel_filter.map(str::trim).unwrap_or("");
    if !filter.is_empty() && !is_safe_manifest_rel_path(filter) {
        return Err(format!("Unsafe relative path selector '{filter}'"));
    }

    let mut matched = Vec::new();
    for entry in entries {
        if !is_safe_manifest_rel_path(&entry.rel_path) {
            return Err(format!(
                "Corrupt manifest relative path '{}'",
                entry.rel_path
            ));
        }
        if filter.is_empty()
            || entry.rel_path == filter
            || entry.rel_path.starts_with(&format!("{filter}/"))
        {
            matched.push(entry);
        }
    }
    if matched.is_empty() {
        return Err("No matching files or directories found in backup snapshot".to_string());
    }
    Ok(matched)
}

fn compute_alt_sub_rel(entry: &ManifestEntry, rel_filter: Option<&str>) -> Result<String, String> {
    let filter = rel_filter.map(str::trim).unwrap_or("");
    let sub_rel = if !filter.is_empty() {
        if entry.rel_path == filter {
            Path::new(filter)
                .file_name()
                .map(|n| n.to_string_lossy().to_string())
                .unwrap_or_else(|| entry.rel_path.clone())
        } else {
            let prefix = format!("{filter}/");
            let root_name = Path::new(filter)
                .file_name()
                .map(|n| n.to_string_lossy().to_string())
                .unwrap_or_default();
            let tail = entry
                .rel_path
                .strip_prefix(&prefix)
                .unwrap_or(&entry.rel_path);
            if root_name.is_empty() {
                tail.to_string()
            } else {
                format!("{root_name}/{tail}")
            }
        }
    } else {
        entry.rel_path.clone()
    };
    if !is_safe_manifest_rel_path(&sub_rel) {
        return Err("Resolved restore relative path failed containment check".to_string());
    }
    Ok(sub_rel)
}

fn resolve_target_path(
    entry: &ManifestEntry,
    alt_target_dir: Option<&str>,
    rel_filter: Option<&str>,
) -> Result<PathBuf, String> {
    if let Some(alt_dir) = alt_target_dir.filter(|s| !s.trim().is_empty()) {
        let base = canonical_safe_target(alt_dir)?;
        let sub_rel = compute_alt_sub_rel(entry, rel_filter)?;
        Ok(base.join(&sub_rel))
    } else {
        if entry.original_path.is_empty() || !is_safe_restore_destination(&entry.original_path) {
            return Err(format!(
                "Refusing original-path restore to forbidden/empty path '{}'",
                entry.original_path
            ));
        }
        Ok(PathBuf::from(&entry.original_path))
    }
}

pub fn list_backup_files(
    dest_dir: &Path,
    backup_id: &str,
    passphrase: Option<&str>,
) -> Result<Vec<ManifestEntry>, String> {
    let manifest = crate::engine::load_manifest(dest_dir, backup_id, passphrase)?;
    Ok(manifest.entries)
}

pub fn preview_restore(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
) -> Result<RestorePreviewResult, String> {
    let shared_lock = RepoLockGuard::acquire_shared_if_exists(dest_dir)?;
    let Some(guard) = shared_lock else {
        return Err(format!("Backup snapshot '{backup_id}' does not exist"));
    };
    let (preview, _) = preview_restore_in_repo(
        guard.repo_fd(),
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
    )?;
    Ok(preview)
}

fn preview_restore_in_repo(
    repo_fd: &DirFd,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
) -> Result<(RestorePreviewResult, HashMap<String, TargetStat>), String> {
    let verify = verify_backup_in_repo(repo_fd, backup_id, passphrase);
    if !verify.valid {
        return Err(format!(
            "Backup failed integrity verification ({}): {}",
            verify.state, verify.detail
        ));
    }

    let manifest = load_manifest_in_repo(repo_fd, backup_id, passphrase)?;
    let selected = select_matching_entries(&manifest.entries, rel_filter)?;

    let mut items = Vec::with_capacity(selected.len());
    let mut conflicts = Vec::new();
    let mut baselines = HashMap::with_capacity(selected.len());
    let mut token_input = String::with_capacity(1024);
    let norm_alt = alt_target_dir
        .map(str::trim)
        .map(|s| {
            if s.is_empty() {
                ""
            } else {
                let no_trail = s.trim_end_matches('/');
                if no_trail.is_empty() {
                    "/"
                } else {
                    no_trail
                }
            }
        })
        .unwrap_or("");
    let _ = writeln!(
        token_input,
        "NVBK-PREVIEW:{}|{}|{}",
        backup_id,
        rel_filter.map(str::trim).unwrap_or(""),
        norm_alt
    );

    for entry in selected {
        let target = resolve_target_path(entry, alt_target_dir, rel_filter)?;
        let target_stat = stat_abs_path_nofollow(&target)?;
        let conflict = target_stat.exists()
            && (entry.kind != EntryKind::Directory || target_stat.kind != TargetKind::Directory);
        if conflict {
            conflicts.push(target.to_string_lossy().to_string());
        }
        let target_str = target.to_string_lossy().to_string();
        let _ = writeln!(
            token_input,
            "{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}",
            entry.rel_path,
            entry.kind.as_str(),
            target_str,
            target_stat.kind.as_str(),
            target_stat.dev,
            target_stat.ino,
            target_stat.mode,
            target_stat.size,
            target_stat.mtime_sec,
            target_stat.mtime_nsec,
            target_stat.ctime_sec,
            target_stat.ctime_nsec
        );
        baselines.insert(entry.rel_path.clone(), target_stat);
        items.push(RestorePlanItem {
            rel_path: entry.rel_path.clone(),
            target_path: target_str,
            kind: entry.kind.as_str().to_string(),
            size: entry.size,
            conflict,
        });
    }
    let preview_token = sha256_bytes(token_input.as_bytes())?;

    Ok((
        RestorePreviewResult {
            backup_id: backup_id.to_string(),
            integrity_verified: true,
            item_count: items.len(),
            conflict_count: conflicts.len(),
            conflicts,
            items,
            preview_token,
        },
        baselines,
    ))
}

fn validate_target_for_overwrite(
    live_stat: &TargetStat,
    baseline: &TargetStat,
    target: &Path,
    confirm_overwrite: bool,
) -> Result<(), String> {
    if live_stat != baseline {
        return Err(format!(
            "ConflictConfirmationRequired: Destination state changed since preview at '{}' ({} -> {}); fresh preview and confirmation required",
            target.display(),
            baseline.kind.as_str(),
            live_stat.kind.as_str()
        ));
    }
    match live_stat.kind {
        TargetKind::Missing => Ok(()),
        TargetKind::Directory => Err(format!(
            "ConflictConfirmationRequired: Refusing to overwrite directory '{}' with restored item",
            target.display()
        )),
        TargetKind::Special => Err(format!(
            "ConflictConfirmationRequired: Refusing restore onto special/device file '{}'",
            target.display()
        )),
        TargetKind::RegularFile | TargetKind::Symlink => {
            if !confirm_overwrite {
                Err(format!(
                    "ConflictConfirmationRequired: Existing destination '{}' requires overwrite confirmation",
                    target.display()
                ))
            } else {
                Ok(())
            }
        }
    }
}

fn commit_staged_entry(
    parent_fd: &DirFd,
    tmp_name: &str,
    fname: &str,
    target: &Path,
    baseline: &TargetStat,
    confirm_overwrite: bool,
) -> Result<(), String> {
    if !baseline.exists() {
        match parent_fd.rename_file_raw(tmp_name, fname, false) {
            Ok(()) => return Ok(()),
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {
                let _ = parent_fd.unlink_file(tmp_name);
                return Err(format!(
                    "ConflictConfirmationRequired: Destination '{}' was concurrently created after preview; fresh preview and confirmation required",
                    target.display()
                ));
            }
            Err(e) => {
                let _ = parent_fd.unlink_file(tmp_name);
                return Err(format!("atomic rename '{fname}' failed: {e}"));
            }
        }
    }

    if !confirm_overwrite {
        let _ = parent_fd.unlink_file(tmp_name);
        return Err(format!(
            "ConflictConfirmationRequired: Overwrite not confirmed for '{}'",
            target.display()
        ));
    }

    match parent_fd.rename_exchange(tmp_name, fname) {
        Ok(()) => {
            let swapped_old = parent_fd.stat_at_nofollow(tmp_name)?;
            if !swapped_old.matches_post_exchange(baseline) {
                // Target changed in the microsecond before renameat2(RENAME_EXCHANGE): swap back immediately.
                let _ = parent_fd.rename_exchange(fname, tmp_name);
                let _ = parent_fd.unlink_file(tmp_name);
                return Err(format!(
                    "ConflictConfirmationRequired: Destination '{}' changed concurrently during overwrite; restored prior entry and aborted",
                    target.display()
                ));
            }
            parent_fd.unlink_file(tmp_name)?;
            Ok(())
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => {
            let _ = parent_fd.unlink_file(tmp_name);
            Err(format!(
                "ConflictConfirmationRequired: Destination '{}' disappeared after preview; fresh preview required",
                target.display()
            ))
        }
        Err(e)
            if matches!(
                e.raw_os_error(),
                Some(22 /* EINVAL */ | 38 /* ENOSYS */ | 95 /* EOPNOTSUPP */)
            ) =>
        {
            // Fallback for filesystems that do not support RENAME_EXCHANGE (e.g. exFAT/vfat).
            let live = parent_fd.stat_at_nofollow(fname)?;
            if &live != baseline {
                let _ = parent_fd.unlink_file(tmp_name);
                return Err(format!(
                    "ConflictConfirmationRequired: Destination '{}' changed after preview; fresh preview required",
                    target.display()
                ));
            }
            if let Err(re) = parent_fd.rename_file(tmp_name, fname, true) {
                let _ = parent_fd.unlink_file(tmp_name);
                return Err(re);
            }
            Ok(())
        }
        Err(e) => {
            let _ = parent_fd.unlink_file(tmp_name);
            if e.raw_os_error() == Some(21 /* EISDIR */) {
                Err(format!(
                    "ConflictConfirmationRequired: Destination '{}' is a directory; refusing overwrite",
                    target.display()
                ))
            } else {
                Err(format!("atomic overwrite '{fname}' failed: {e}"))
            }
        }
    }
}

fn is_safe_relative_symlink(link_target: &str) -> bool {
    !link_target.is_empty()
        && !link_target.starts_with('/')
        && !link_target.contains('\0')
        && !Path::new(link_target)
            .components()
            .any(|c| matches!(c, Component::ParentDir))
}

fn is_valid_preview_token_hex(token: &str) -> bool {
    token.len() == 64
        && token
            .bytes()
            .all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f'))
}

#[cfg(test)]
pub fn execute_restore(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
) -> Result<RestoreExecuteResult, String> {
    execute_restore_internal(
        dest_dir,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
        confirm_overwrite,
        None,
        None,
        None,
        true,
    )
}

pub fn execute_restore_with_preview(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
    expected_preview_token: Option<&str>,
) -> Result<RestoreExecuteResult, String> {
    execute_restore_internal(
        dest_dir,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
        confirm_overwrite,
        expected_preview_token,
        None,
        None,
        false,
    )
}

#[cfg(test)]
pub fn execute_restore_with_limit(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
    simulate_interrupt_after_files: Option<usize>,
) -> Result<RestoreExecuteResult, String> {
    execute_restore_internal(
        dest_dir,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
        confirm_overwrite,
        None,
        simulate_interrupt_after_files,
        None,
        true,
    )
}

#[cfg(test)]
#[allow(clippy::too_many_arguments)]
pub fn execute_restore_with_hooks(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
    simulate_interrupt_after_files: Option<usize>,
    pre_file_hook: Option<&dyn Fn(usize)>,
) -> Result<RestoreExecuteResult, String> {
    execute_restore_internal(
        dest_dir,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
        confirm_overwrite,
        None,
        simulate_interrupt_after_files,
        pre_file_hook,
        true,
    )
}

#[cfg(test)]
#[allow(clippy::too_many_arguments)]
pub fn execute_restore_with_preview_and_hooks(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
    expected_preview_token: Option<&str>,
    pre_file_hook: Option<&dyn Fn(usize)>,
) -> Result<RestoreExecuteResult, String> {
    execute_restore_internal(
        dest_dir,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
        confirm_overwrite,
        expected_preview_token,
        None,
        pre_file_hook,
        false,
    )
}

#[allow(clippy::too_many_arguments)]
fn execute_restore_internal(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target_dir: Option<&str>,
    passphrase: Option<&str>,
    confirm_overwrite: bool,
    expected_preview_token: Option<&str>,
    simulate_interrupt_after_files: Option<usize>,
    pre_file_hook: Option<&dyn Fn(usize)>,
    allow_unpreviewed_for_test: bool,
) -> Result<RestoreExecuteResult, String> {
    if confirm_overwrite && !allow_unpreviewed_for_test {
        let valid_tok = expected_preview_token
            .map(str::trim)
            .filter(|t| is_valid_preview_token_hex(t));
        if valid_tok.is_none() {
            return Err(
                "ConflictConfirmationRequired: Valid PreviewRestore token required; run Preview Restore before confirming overwrite"
                    .to_string(),
            );
        }
    }

    let shared_lock = RepoLockGuard::acquire_shared_if_exists(dest_dir)?;
    let Some(guard) = shared_lock else {
        return Err(format!("Backup snapshot '{backup_id}' does not exist"));
    };
    let repo_fd = guard.repo_fd();

    let (preview, baselines) = match preview_restore_in_repo(
        repo_fd,
        backup_id,
        rel_filter,
        alt_target_dir,
        passphrase,
    ) {
        Ok(v) => v,
        Err(e) => {
            if expected_preview_token.is_some()
                && (e.contains("Refusing intermediate symlink")
                    || e.contains("is not a directory")
                    || e.contains("possible symlink race"))
            {
                return Err(format!(
                        "ConflictConfirmationRequired: Destination state changed since preview ({e}); run Preview Restore again before executing restore"
                    ));
            }
            return Err(e);
        }
    };
    if let Some(expected_token) = expected_preview_token {
        if expected_token.trim().is_empty() || preview.preview_token != expected_token {
            return Err(
                "ConflictConfirmationRequired: Destination state changed since preview; run Preview Restore again before executing restore"
                    .to_string(),
            );
        }
    }
    if preview.conflict_count > 0 && !confirm_overwrite {
        return Err(format!(
            "ConflictConfirmationRequired: {} existing file(s) would be overwritten (example: {})",
            preview.conflict_count,
            preview.conflicts.first().map(String::as_str).unwrap_or("")
        ));
    }

    let manifest = load_manifest_in_repo(repo_fd, backup_id, passphrase)?;
    let selected = select_matching_entries(&manifest.entries, rel_filter)?;
    let blobs_root_fd = repo_fd.open_subdir_nofollow("blobs")?;

    let key_and_salt: Option<(ZeroizingKey, [u8; SALT_LEN])> = if manifest.meta.encrypted {
        let pass = passphrase
            .filter(|p| !p.is_empty())
            .ok_or_else(|| "Passphrase required for encrypted restore".to_string())?;
        let salt_vec = hex_decode(&manifest.meta.salt_hex)
            .filter(|v| v.len() == SALT_LEN)
            .ok_or_else(|| "Corrupt encryption salt".to_string())?;
        let mut salt = [0u8; SALT_LEN];
        salt.copy_from_slice(&salt_vec);
        Some((derive_key_pbkdf2(pass, &salt, PBKDF2_ITERS)?, salt))
    } else {
        None
    };

    let stop_root = alt_target_dir
        .filter(|s| !s.trim().is_empty())
        .map(canonical_safe_target)
        .transpose()?;
    let base_fd = if let Some(ref base) = stop_root {
        Some(open_anchored_abs_dir(base, true)?)
    } else {
        None
    };

    let mut restored_files = 0u64;
    let mut restored_dirs = 0u64;
    let mut verified_bytes = 0u64;

    // 1. Create directories safely using anchored `/` traversal + mkdirat + O_DIRECTORY|O_NOFOLLOW
    for entry in selected.iter().filter(|e| e.kind == EntryKind::Directory) {
        let target = resolve_target_path(entry, alt_target_dir, rel_filter)?;
        let dir_res = if let Some(ref root_fd) = base_fd {
            let sub_rel = compute_alt_sub_rel(entry, rel_filter)?;
            let comps: Vec<&str> = sub_rel.split('/').collect();
            root_fd.walk_dirs_nofollow(&comps, true)
        } else {
            open_anchored_abs_dir(&target, true)
        };
        let dir_fd = match dir_res {
            Ok(fd) => fd,
            Err(e) => {
                return Err(format!(
                    "ConflictConfirmationRequired: Refusing directory restore at '{}' ({e})",
                    target.display()
                ));
            }
        };
        let _ = dir_fd.set_permissions(entry.mode);
        let _ = dir_fd.sync_dir();
        restored_dirs += 1;
    }

    // Helper returning verified parent DirFd + basename via anchored `/` or base_fd without symlinks.
    let open_target_parent = |entry: &ManifestEntry| -> Result<(DirFd, String, PathBuf), String> {
        let target = resolve_target_path(entry, alt_target_dir, rel_filter)?;
        if let Some(ref root_fd) = base_fd {
            let sub_rel = compute_alt_sub_rel(entry, rel_filter)?;
            let comps: Vec<&str> = sub_rel.split('/').collect();
            let (parent_comps, fname) = match comps.split_last() {
                Some((last, rest)) => (rest, (*last).to_string()),
                None => return Err("Empty relative restore filename".to_string()),
            };
            let parent_fd = root_fd.walk_dirs_nofollow(parent_comps, true)?;
            Ok((parent_fd, fname, target))
        } else {
            let parent = target
                .parent()
                .ok_or_else(|| format!("Invalid restore path '{}'", target.display()))?;
            let fname = target
                .file_name()
                .map(|s| s.to_string_lossy().to_string())
                .ok_or_else(|| format!("Invalid restore filename '{}'", target.display()))?;
            let parent_fd = open_anchored_abs_dir(parent, true)?;
            Ok((parent_fd, fname, target))
        }
    };

    // 2. Restore files atomically (openat O_CREAT|O_EXCL|O_NOFOLLOW + RENAME_NOREPLACE / RENAME_EXCHANGE identity check)
    for (idx, entry) in selected
        .iter()
        .filter(|e| e.kind == EntryKind::File)
        .enumerate()
    {
        if let Some(limit) = simulate_interrupt_after_files {
            if idx >= limit {
                return Err(format!(
                    "Restore interrupted after {restored_files} verified file(s); partial targets untouched"
                ));
            }
        }
        if let Some(hook) = pre_file_hook {
            hook(idx);
        }
        let (parent_fd, fname, target) = open_target_parent(entry)?;
        let baseline = baselines
            .get(&entry.rel_path)
            .cloned()
            .unwrap_or_else(TargetStat::missing);
        let live_stat = parent_fd.stat_at_nofollow(&fname)?;
        validate_target_for_overwrite(&live_stat, &baseline, &target, confirm_overwrite)?;

        let mut rnd = [0u8; 4];
        random_bytes(&mut rnd)?;
        let tmp_name = format!(
            ".nova-restore-tmp-{}-{}",
            std::process::id(),
            hex_encode(&rnd)
        );
        let mut out_file = parent_fd.open_file_create_excl(&tmp_name, 0o600)?;

        let mut blob_fh = match open_blob_read_checked(&blobs_root_fd, &entry.blob_rel) {
            Ok(fh) => fh,
            Err(e) => {
                drop(out_file);
                let _ = parent_fd.unlink_file(&tmp_name);
                return Err(e);
            }
        };

        if let Some((ref k, ref salt)) = key_and_salt {
            let aad_ctx = format!("NVBK-BLOB:{}", entry.sha256);
            let dec = decrypt_and_verify_handle(
                &mut blob_fh,
                Some(&mut out_file),
                k,
                salt,
                aad_ctx.as_bytes(),
            );
            let (dec_hash, dec_len) = match dec {
                Ok(v) => v,
                Err(e) => {
                    drop(out_file);
                    let _ = parent_fd.unlink_file(&tmp_name);
                    return Err(e);
                }
            };
            if dec_hash != entry.sha256 || dec_len != entry.size {
                drop(out_file);
                let _ = parent_fd.unlink_file(&tmp_name);
                return Err(format!(
                    "Integrity check failed restoring '{}'",
                    entry.rel_path
                ));
            }
        } else if let Err(e) = io::copy(&mut blob_fh, &mut out_file) {
            drop(out_file);
            let _ = parent_fd.unlink_file(&tmp_name);
            return Err(format!("copy restored file failed: {e}"));
        }

        let _ = out_file.set_permissions(fs::Permissions::from_mode(entry.mode & 0o0777));
        if entry.mtime_secs > 0 {
            let _ = out_file.set_modified(UNIX_EPOCH + Duration::from_secs(entry.mtime_secs));
        }
        if let Err(e) = out_file.sync_all() {
            drop(out_file);
            let _ = parent_fd.unlink_file(&tmp_name);
            return Err(format!("sync restored file failed: {e}"));
        }
        drop(out_file);

        // Post-write SHA-256 verification via descriptor-opened read before atomic commit
        let mut verify_fh = match parent_fd.open_file_read_nofollow(&tmp_name) {
            Ok(fh) => fh,
            Err(e) => {
                let _ = parent_fd.unlink_file(&tmp_name);
                return Err(e);
            }
        };
        let (written_hash, written_len) = match sha256_file_handle(&mut verify_fh, &target) {
            Ok(v) => v,
            Err(e) => {
                drop(verify_fh);
                let _ = parent_fd.unlink_file(&tmp_name);
                return Err(e);
            }
        };
        drop(verify_fh);
        if written_hash != entry.sha256 || written_len != entry.size {
            let _ = parent_fd.unlink_file(&tmp_name);
            return Err(format!(
                "Restored file content digest mismatch for '{}'",
                entry.rel_path
            ));
        }

        commit_staged_entry(
            &parent_fd,
            &tmp_name,
            &fname,
            &target,
            &baseline,
            confirm_overwrite,
        )?;
        let _ = parent_fd.sync_dir();
        restored_files += 1;
        verified_bytes = verified_bytes.saturating_add(written_len);
    }

    // 3. Restore safe intra-scope relative symlinks using descriptor-relative symlinkat + atomic exchange
    for entry in selected.iter().filter(|e| e.kind == EntryKind::Symlink) {
        if !is_safe_relative_symlink(&entry.link_target) {
            continue;
        }
        let (parent_fd, fname, target) = open_target_parent(entry)?;
        let baseline = baselines
            .get(&entry.rel_path)
            .cloned()
            .unwrap_or_else(TargetStat::missing);
        let live_stat = parent_fd.stat_at_nofollow(&fname)?;
        validate_target_for_overwrite(&live_stat, &baseline, &target, confirm_overwrite)?;

        if !baseline.exists() {
            if let Err(e) = parent_fd.symlink_at_raw(&entry.link_target, &fname) {
                if e.kind() == io::ErrorKind::AlreadyExists {
                    return Err(format!(
                        "ConflictConfirmationRequired: Destination '{}' was concurrently created before symlink restore; fresh preview required",
                        target.display()
                    ));
                }
                return Err(format!("symlinkat '{fname}' failed: {e}"));
            }
        } else {
            let mut rnd = [0u8; 4];
            random_bytes(&mut rnd)?;
            let tmp_link = format!(
                ".nova-restore-sym-{}-{}",
                std::process::id(),
                hex_encode(&rnd)
            );
            parent_fd.symlink_at(&entry.link_target, &tmp_link)?;
            commit_staged_entry(
                &parent_fd,
                &tmp_link,
                &fname,
                &target,
                &baseline,
                confirm_overwrite,
            )?;
        }
        let _ = parent_fd.sync_dir();
    }

    Ok(RestoreExecuteResult {
        backup_id: backup_id.to_string(),
        state: "Completed".to_string(),
        restored_files,
        restored_dirs,
        verified_bytes,
        skipped_conflicts: 0,
        detail: format!(
            "Restored and SHA-256 verified {restored_files} file(s) and {restored_dirs} folder(s)"
        ),
    })
}
