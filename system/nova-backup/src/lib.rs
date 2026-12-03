//! Real backup, authenticated encryption (`AES-256-GCM`), integrity verification,
//! destination discovery, scheduling, retention, and conflict-safe restore for `nova-backup`.

pub mod crypto;
pub mod destinations;
pub mod engine;
pub mod fd_safe;
pub mod json_min;
pub mod restore;
pub mod retention_sched;
#[path = "../../common/safe_cmd.rs"]
pub mod safe_cmd;

use std::fmt::Write as _;
use std::path::Path;

use destinations::{discover_destinations, probe_destination_connectivity};
use engine::{list_backups, meta_to_json_str};
use json_min::escape_json;
use restore::{list_backup_files, preview_restore, RestoreExecuteResult, RestorePreviewResult};
use retention_sched::{probe_systemd_timer_status, ScheduleConfig};

pub fn is_safe_restore_destination(path: &str) -> bool {
    if !path.starts_with('/') || path.contains('\0') {
        return false;
    }
    if path.split('/').any(|seg| seg == "..") {
        return false;
    }
    let trimmed = path.trim_end_matches('/');
    let norm = if trimmed.is_empty() { "/" } else { trimmed };
    if matches!(
        norm,
        "/" | "/boot"
            | "/usr"
            | "/etc"
            | "/proc"
            | "/sys"
            | "/dev"
            | "/run"
            | "/var/lib"
            | "/bin"
            | "/sbin"
            | "/lib"
            | "/lib64"
    ) {
        return false;
    }
    const FORBIDDEN_PREFIXES: &[&str] = &[
        "/boot/",
        "/usr/",
        "/etc/",
        "/proc/",
        "/sys/",
        "/dev/",
        "/var/lib/",
        "/bin/",
        "/sbin/",
        "/lib/",
        "/lib64/",
    ];
    !FORBIDDEN_PREFIXES.iter().any(|p| norm.starts_with(p))
}

pub fn dashboard_to_json(dest_dir: &str, cfg: &ScheduleConfig) -> String {
    let mut local_hints = Vec::new();
    if !dest_dir.is_empty() {
        local_hints.push(dest_dir.to_string());
    }
    if let Ok(home) = std::env::var("HOME") {
        let candidate = format!("{home}/Backups");
        if Path::new(&candidate).is_dir() && !local_hints.contains(&candidate) {
            local_hints.push(candidate);
        }
    }

    let dests = discover_destinations(&local_hints);
    let backups = if !dest_dir.is_empty() && probe_destination_connectivity(dest_dir).0 {
        list_backups(Path::new(dest_dir))
    } else {
        Vec::new()
    };

    let (conn, writ, free_b, total_b, dest_detail) = if !dest_dir.is_empty() {
        probe_destination_connectivity(dest_dir)
    } else {
        (
            false,
            false,
            0,
            0,
            "No backup destination selected".to_string(),
        )
    };

    let mut j = String::with_capacity(4096);
    let _ = write!(
        j,
        "{{\"ok\":true,\"cryptoSummary\":\"{}\",\"keyringAvailable\":{},\"systemdTimerState\":\"{}\",\"activeDestination\":{{\"path\":\"{}\",\"connected\":{},\"writable\":{},\"freeBytes\":{},\"totalBytes\":{},\"detail\":\"{}\"}},\"schedule\":{},\"destinations\":[",
        escape_json(&crypto::crypto_backend_summary()),
        crypto::secret_tool_available(),
        escape_json(&probe_systemd_timer_status()),
        escape_json(dest_dir),
        conn,
        writ,
        free_b,
        total_b,
        escape_json(&dest_detail),
        retention_sched::schedule_to_json(cfg),
    );

    for (idx, d) in dests.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"id\":\"{}\",\"label\":\"{}\",\"path\":\"{}\",\"kind\":\"{}\",\"fstype\":\"{}\",\"connected\":{},\"writable\":{},\"freeBytes\":{},\"totalBytes\":{},\"detail\":\"{}\"}}",
            escape_json(&d.id),
            escape_json(&d.label),
            escape_json(&d.path),
            escape_json(&d.kind),
            escape_json(&d.fstype),
            d.connected,
            d.writable,
            d.free_bytes,
            d.total_bytes,
            escape_json(&d.detail),
        );
    }

    j.push_str("],\"backups\":[");
    for (idx, b) in backups.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        j.push_str(&meta_to_json_str(b));
    }
    j.push_str("]}");
    j
}

pub fn files_to_json(dest_dir: &Path, backup_id: &str, passphrase: Option<&str>) -> String {
    match list_backup_files(dest_dir, backup_id, passphrase) {
        Ok(entries) => {
            let mut j = String::with_capacity(2048);
            let _ = write!(
                j,
                "{{\"ok\":true,\"backupId\":\"{}\",\"files\":[",
                escape_json(backup_id)
            );
            for (idx, e) in entries.iter().take(500).enumerate() {
                if idx > 0 {
                    j.push(',');
                }
                let _ = write!(
                    j,
                    "{{\"relPath\":\"{}\",\"originalPath\":\"{}\",\"kind\":\"{}\",\"size\":{},\"mode\":{},\"mtimeSecs\":{},\"sha256\":\"{}\"}}",
                    escape_json(&e.rel_path),
                    escape_json(&e.original_path),
                    escape_json(e.kind.as_str()),
                    e.size,
                    e.mode,
                    e.mtime_secs,
                    escape_json(&e.sha256),
                );
            }
            j.push_str("]}");
            j
        }
        Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
    }
}

pub fn preview_restore_to_json(res: Result<RestorePreviewResult, String>) -> String {
    match res {
        Ok(p) => {
            let mut j = String::with_capacity(1024);
            let _ = write!(
                j,
                "{{\"ok\":true,\"backupId\":\"{}\",\"integrityVerified\":{},\"itemCount\":{},\"conflictCount\":{},\"previewToken\":\"{}\",\"conflicts\":",
                escape_json(&p.backup_id),
                p.integrity_verified,
                p.item_count,
                p.conflict_count,
                escape_json(&p.preview_token),
            );
            json_min::push_json_str_array(&mut j, &p.conflicts);
            j.push('}');
            j
        }
        Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
    }
}

pub fn execute_restore_to_json(res: Result<RestoreExecuteResult, String>) -> String {
    match res {
        Ok(r) => format!(
            "{{\"ok\":true,\"backupId\":\"{}\",\"state\":\"{}\",\"restoredFiles\":{},\"restoredDirs\":{},\"verifiedBytes\":{},\"detail\":\"{}\"}}",
            escape_json(&r.backup_id),
            escape_json(&r.state),
            r.restored_files,
            r.restored_dirs,
            r.verified_bytes,
            escape_json(&r.detail),
        ),
        Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
    }
}

pub fn run_preview_restore(
    dest_dir: &Path,
    backup_id: &str,
    rel_filter: Option<&str>,
    alt_target: Option<&str>,
    passphrase: Option<&str>,
) -> String {
    preview_restore_to_json(preview_restore(
        dest_dir, backup_id, rel_filter, alt_target, passphrase,
    ))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::os::unix::fs::symlink;
    use std::path::PathBuf;

    fn temp_workspace(tag: &str) -> PathBuf {
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!("nova_backup_test_{tag}_{nanos}"));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn rejects_traversal_and_system_roots() {
        assert!(!is_safe_restore_destination("/"));
        assert!(!is_safe_restore_destination("/usr"));
        assert!(!is_safe_restore_destination("/home/user/../etc"));
        assert!(!is_safe_restore_destination("relative/path"));
        assert!(is_safe_restore_destination("/home/user/Documents"));
    }

    #[test]
    fn full_incremental_changes_deletions_and_restore_conflicts() {
        let root = temp_workspace("full_inc");
        let src = root.join("src");
        let dest = root.join("dest");
        let restore_dir = root.join("restore_alt");
        fs::create_dir_all(src.join("docs")).unwrap();
        fs::create_dir_all(&dest).unwrap();

        fs::write(src.join("docs/alpha.txt"), b"alpha v1").unwrap();
        fs::write(src.join("docs/beta.txt"), b"beta unchanged").unwrap();

        // 1. Full unencrypted backup
        let full = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        assert_eq!(full.meta.file_count, 2);
        assert_eq!(full.copied_files, 2);
        assert_eq!(full.reused_files, 0);

        // 2. Modify alpha, delete beta -> incremental reuses beta or tracks changes cleanly
        fs::write(src.join("docs/alpha.txt"), b"alpha v2 updated content").unwrap();
        fs::remove_file(src.join("docs/beta.txt")).unwrap();
        fs::write(src.join("docs/gamma.txt"), b"new file gamma").unwrap();

        let inc = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Incremental,
            None,
            None,
        )
        .unwrap();
        assert_eq!(inc.meta.parent_id, full.meta.id);
        assert_eq!(inc.meta.file_count, 2); // alpha v2 + gamma (beta deleted)

        // Old snapshot STILL preserves deleted beta.txt and original alpha v1!
        let old_files = restore::list_backup_files(&dest, &full.meta.id, None).unwrap();
        assert!(old_files
            .iter()
            .any(|e| e.rel_path.ends_with("docs/beta.txt")));

        // Restore deleted beta.txt from full backup to alternative directory
        let beta_rel = old_files
            .iter()
            .find(|e| e.rel_path.ends_with("docs/beta.txt"))
            .unwrap()
            .rel_path
            .clone();
        let res_beta = restore::execute_restore(
            &dest,
            &full.meta.id,
            Some(&beta_rel),
            Some(restore_dir.to_str().unwrap()),
            None,
            false,
        )
        .unwrap();
        assert_eq!(res_beta.restored_files, 1);
        assert_eq!(
            fs::read(restore_dir.join("beta.txt")).unwrap(),
            b"beta unchanged"
        );

        // Re-restoring without overwrite confirmation triggers conflict block!
        let conflict = restore::execute_restore(
            &dest,
            &full.meta.id,
            Some(&beta_rel),
            Some(restore_dir.to_str().unwrap()),
            None,
            false,
        );
        assert!(conflict
            .unwrap_err()
            .contains("ConflictConfirmationRequired"));

        // Overwrite with confirmation succeeds
        let ok_over = restore::execute_restore(
            &dest,
            &full.meta.id,
            Some(&beta_rel),
            Some(restore_dir.to_str().unwrap()),
            None,
            true,
        )
        .unwrap();
        assert_eq!(ok_over.restored_files, 1);

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn handles_large_files_and_aes256_gcm_encryption_tamper_detection() {
        let root = temp_workspace("crypto_large");
        let src = root.join("src");
        let dest = root.join("dest");
        let restore_dir = root.join("out");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        // > 2.5 MiB binary file exercises multi-chunk streaming AEAD encryption (1 MiB chunks)
        let mut big = vec![0x5Au8; 2_600_000];
        big[0] = 0x11;
        big[1_500_000] = 0x22;
        big[2_599_999] = 0x33;
        fs::write(src.join("archive.bin"), &big).unwrap();

        let pass = "NovaOS-Test-Passphrase!987";
        let run = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();
        assert!(run.meta.encrypted);

        // Wrong passphrase must fail manifest authentication
        assert!(engine::load_manifest(&dest, &run.meta.id, Some("WrongPass")).is_err());

        // Valid passphrase verifies & restores exact >2.5 MiB payload
        let v = engine::verify_backup(&dest, &run.meta.id, Some(pass));
        assert!(v.valid, "{}", v.detail);

        restore::execute_restore(
            &dest,
            &run.meta.id,
            None,
            Some(restore_dir.to_str().unwrap()),
            Some(pass),
            false,
        )
        .unwrap();
        assert_eq!(fs::read(restore_dir.join("src/archive.bin")).unwrap(), big);

        // Tamper 1 byte inside an encrypted blob -> GCM tag verification MUST fail!
        let manifest = engine::load_manifest(&dest, &run.meta.id, Some(pass)).unwrap();
        let entry = manifest
            .entries
            .iter()
            .find(|e| e.kind == engine::EntryKind::File)
            .unwrap();
        let blob_path = engine::blobs_dir(&dest).join(&entry.blob_rel);
        let mut blob_bytes = fs::read(&blob_path).unwrap();
        let last = blob_bytes.len() - 1;
        blob_bytes[last] ^= 0xFF;
        fs::write(&blob_path, &blob_bytes).unwrap();

        let tampered = engine::verify_backup(&dest, &run.meta.id, Some(pass));
        assert!(!tampered.valid);
        assert_eq!(tampered.state, "Corrupted");

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn enforces_symlink_containment_traversal_corrupt_manifest_and_interrupted_recovery() {
        let root = temp_workspace("sec");
        let src = root.join("src");
        let outside = root.join("outside_secret.txt");
        let dest = root.join("dest");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::write(&outside, b"TOP_SECRET_OUTSIDE_DATA").unwrap();
        fs::write(src.join("inside.txt"), b"ok").unwrap();
        symlink(&outside, src.join("escape_link")).unwrap();

        // Symlink escaping backup scope must be skipped, NEVER followed or copied
        let run = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        assert_eq!(run.skipped_symlinks, 1);
        let entries = restore::list_backup_files(&dest, &run.meta.id, None).unwrap();
        assert!(entries.iter().all(|e| !e.rel_path.contains("escape_link")));

        // Corrupt manifest SHA-256 detection & tamper check
        let man_path = engine::snapshots_dir(&dest)
            .join(&run.meta.id)
            .join("manifest.json");
        let mut man_txt = fs::read_to_string(&man_path).unwrap();
        man_txt.push(' ');
        fs::write(&man_path, man_txt).unwrap();
        let corrupt_v = engine::verify_backup(&dest, &run.meta.id, None);
        assert!(!corrupt_v.valid);
        assert!(corrupt_v.detail.contains("mismatch"));

        // Path traversal inside manifest payload rejected cleanly
        let evil_manifest = format!(
            "{{\"meta\":{{\"id\":\"{}\",\"timestamp\":1,\"mode\":\"Full\",\"status\":\"Completed\",\"integrityState\":\"Verified\",\"encrypted\":false,\"saltHex\":\"\",\"fileCount\":1,\"totalBytes\":1,\"storedNewBytes\":1,\"reusedBytes\":0,\"parentId\":\"\",\"sourceRoots\":[]}},\"entries\":[{{\"relPath\":\"../../etc/passwd\",\"originalPath\":\"/etc/passwd\",\"kind\":\"file\",\"size\":1,\"mode\":420,\"mtimeSecs\":1,\"sha256\":\"aa\",\"blobRel\":\"aa/aa\",\"linkTarget\":\"\"}}]}}",
            run.meta.id
        );
        assert!(engine::parse_manifest_json(&evil_manifest).is_err());

        // Interrupted backup staging & disconnection checks
        let int_err = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            Some(1),
        );
        assert!(int_err.unwrap_err().contains("interrupted"));
        let list = engine::list_backups(&dest);
        assert!(list.iter().any(|m| m.status == "Interrupted"));

        let missing_dest = root.join("unplugged_usb");
        let disc = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &missing_dest,
            engine::BackupMode::Full,
            None,
            None,
        );
        assert!(disc.unwrap_err().contains("disconnected"));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn enforces_retention_never_deleting_sole_valid_backup_and_gc() {
        let root = temp_workspace("retention");
        let src = root.join("src");
        let dest = root.join("dest");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        fs::write(src.join("f1.txt"), b"v1").unwrap();
        let b1 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        // Only 1 valid backup exists -> even keep_count=0 must retain it!
        assert!(retention_sched::prune_old_backups(&dest, 0, None)
            .unwrap()
            .is_empty());

        std::thread::sleep(std::time::Duration::from_millis(20));
        fs::write(src.join("f1.txt"), b"v2").unwrap();
        let b2 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        let pruned = retention_sched::prune_old_backups(&dest, 1, None).unwrap();
        assert_eq!(pruned, vec![b1.meta.id]);
        let remaining = engine::list_backups(&dest);
        assert_eq!(remaining.len(), 1);
        assert_eq!(remaining[0].id, b2.meta.id);

        // Schedule unit preview sanity
        let cfg = ScheduleConfig {
            frequency: "Daily".into(),
            keep_count: 5,
            ..ScheduleConfig::default()
        };
        let (svc, tmr) = retention_sched::generate_systemd_timer_units(&cfg);
        assert!(svc.contains("nova-backup-daemon"));
        assert!(tmr.contains("OnCalendar=daily"));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn audit_regression_aead_reorder_truncate_tag_wrong_pass_and_manifest_downgrade() {
        let root = temp_workspace("audit_crypto");
        let src = root.join("src");
        let dest = root.join("dest");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        // > 1.2 MiB guarantees at least 2 chunks under 1 MiB STREAM_CHUNK_SIZE
        let mut payload = vec![0x33u8; 1_200_000];
        payload[0] = 0xAA;
        payload[1_100_000] = 0xBB;
        fs::write(src.join("multi.bin"), &payload).unwrap();

        let pass = "StrongAuditPass#42";
        let run = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();

        let manifest = engine::load_manifest(&dest, &run.meta.id, Some(pass)).unwrap();
        let blob_path = engine::blobs_dir(&dest).join(&manifest.entries[1].blob_rel);
        let original_blob = fs::read(&blob_path).unwrap();

        // Parse 2-chunk layout after header (5 magic + 16 salt = 21 bytes)
        let hdr_len = 5 + crypto::SALT_LEN;
        let chunk0_ct_len = u32::from_le_bytes(
            original_blob[hdr_len + 13..hdr_len + 17]
                .try_into()
                .unwrap(),
        ) as usize;
        let chunk0_end = hdr_len + 1 + crypto::IV_LEN + 4 + chunk0_ct_len + crypto::TAG_LEN;
        assert!(chunk0_end < original_blob.len());

        // 1. Chunk reordering attack (swap chunk 0 and chunk 1)
        let mut reordered = Vec::with_capacity(original_blob.len());
        reordered.extend_from_slice(&original_blob[..hdr_len]);
        reordered.extend_from_slice(&original_blob[chunk0_end..]);
        reordered.extend_from_slice(&original_blob[hdr_len..chunk0_end]);
        fs::write(&blob_path, &reordered).unwrap();
        assert!(!engine::verify_backup(&dest, &run.meta.id, Some(pass)).valid);

        // 2. Modified authentication tag (last 16 bytes of chunk 1)
        let mut bad_tag = original_blob.clone();
        let t_idx = bad_tag.len() - 5;
        bad_tag[t_idx] ^= 0x01;
        fs::write(&blob_path, &bad_tag).unwrap();
        assert!(!engine::verify_backup(&dest, &run.meta.id, Some(pass)).valid);

        // 3. Truncated ciphertext (drop final chunk)
        fs::write(&blob_path, &original_blob[..chunk0_end]).unwrap();
        assert!(!engine::verify_backup(&dest, &run.meta.id, Some(pass)).valid);

        // Restore valid blob, then test wrong passphrase & manifest tampering / downgrade
        fs::write(&blob_path, &original_blob).unwrap();
        assert!(engine::verify_backup(&dest, &run.meta.id, Some(pass)).valid);
        assert!(engine::load_manifest(&dest, &run.meta.id, Some("WrongPass!")).is_err());

        // Manifest ciphertext tamper
        let snap = engine::snapshots_dir(&dest).join(&run.meta.id);
        let enc_man_path = snap.join("manifest.enc");
        let enc_man_orig = fs::read(&enc_man_path).unwrap();
        let mut enc_man_bad = enc_man_orig.clone();
        enc_man_bad[60] ^= 0x80;
        fs::write(&enc_man_path, &enc_man_bad).unwrap();
        assert!(engine::load_manifest(&dest, &run.meta.id, Some(pass)).is_err());
        fs::write(&enc_man_path, &enc_man_orig).unwrap();

        // Downgrade confusion attack: claim encrypted=false in backup.meta.json while manifest.enc exists
        let meta_path = snap.join("backup.meta.json");
        let meta_orig = fs::read_to_string(&meta_path).unwrap();
        let meta_downgrade = meta_orig.replace("\"encrypted\":true", "\"encrypted\":false");
        fs::write(&meta_path, &meta_downgrade).unwrap();
        assert!(engine::load_manifest(&dest, &run.meta.id, Some(pass)).is_err());
        let listed = engine::list_backups(&dest);
        assert_eq!(listed[0].integrity_state, "Corrupted");

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn audit_regression_source_change_symlink_race_and_interrupted_restore() {
        let root = temp_workspace("audit_race");
        let src = root.join("src");
        let dest = root.join("dest");
        let restore_alt = root.join("restore_alt");
        let outside = root.join("outside_secret");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(&restore_alt).unwrap();
        fs::write(&outside, b"OUTSIDE").unwrap();

        // Protected subpath checks
        assert!(!is_safe_restore_destination("/etc/cron.d"));
        assert!(!is_safe_restore_destination("/usr/local/bin"));
        assert!(destinations::is_forbidden_backup_path("/boot/efi"));
        assert!(destinations::is_forbidden_backup_path("/var/lib/dpkg"));

        // Source file modified right between hash scan and encrypted copy -> MUST fail cleanly!
        let mut_file = src.join("changing.txt");
        fs::write(&mut_file, b"initial content before read").unwrap();
        let raced = engine::run_backup_with_hook(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some("AuditRacePass"),
            None,
            Some(&|p: &Path| {
                let _ = fs::write(p, b"MODIFIED CONCURRENTLY MID BACKUP!");
            }),
        );
        assert!(raced.is_err());
        // Interrupted staging exists, NO completed snapshot was committed!
        assert!(engine::list_backups(&dest)
            .iter()
            .all(|m| m.status == "Interrupted"));

        // Clean valid 2-file backup for restore race & interrupt checks
        let _ = fs::remove_file(&mut_file);
        let _ = fs::remove_dir_all(&dest);
        fs::create_dir_all(&dest).unwrap();
        fs::write(src.join("a.txt"), b"file alpha").unwrap();
        fs::write(src.join("b.txt"), b"file beta").unwrap();
        let pass = "RestorePass#1";
        let ok_bk = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();

        // Symlink race at restore destination ancestor MUST be rejected!
        symlink(&outside, restore_alt.join("src")).unwrap();
        let sym_race = restore::execute_restore(
            &dest,
            &ok_bk.meta.id,
            None,
            Some(restore_alt.to_str().unwrap()),
            Some(pass),
            false,
        );
        assert!(sym_race.is_err());
        let _ = fs::remove_file(restore_alt.join("src"));

        // Interrupted restore after 1 file leaves pre-existing conflicting file untouched & recoverable
        fs::create_dir_all(restore_alt.join("src")).unwrap();
        fs::write(restore_alt.join("src/b.txt"), b"DO_NOT_CORRUPT").unwrap();
        let int_res = restore::execute_restore_with_limit(
            &dest,
            &ok_bk.meta.id,
            None,
            Some(restore_alt.to_str().unwrap()),
            Some(pass),
            true,
            Some(1),
        );
        assert!(int_res.unwrap_err().contains("interrupted"));
        assert_eq!(
            fs::read(restore_alt.join("src/a.txt")).unwrap(),
            b"file alpha"
        );
        assert_eq!(
            fs::read(restore_alt.join("src/b.txt")).unwrap(),
            b"DO_NOT_CORRUPT"
        );
        // Completing retry restores b.txt cleanly
        let fin_res = restore::execute_restore(
            &dest,
            &ok_bk.meta.id,
            None,
            Some(restore_alt.to_str().unwrap()),
            Some(pass),
            true,
        )
        .unwrap();
        assert_eq!(fin_res.restored_files, 2);
        assert_eq!(
            fs::read(restore_alt.join("src/b.txt")).unwrap(),
            b"file beta"
        );

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn audit_regression_shared_blob_retention_concurrent_backups_and_disconnect() {
        let root = temp_workspace("audit_conc_ret");
        let src = root.join("src");
        let dest = root.join("dest");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        fs::write(src.join("shared.txt"), b"shared across snapshots").unwrap();
        fs::write(src.join("var.txt"), b"version_one_unique").unwrap();
        let b1 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        let shared_sha = crypto::sha256_bytes(b"shared across snapshots").unwrap();
        let unique_v1_sha = crypto::sha256_bytes(b"version_one_unique").unwrap();

        std::thread::sleep(std::time::Duration::from_millis(20));
        fs::write(src.join("var.txt"), b"version_two_unique").unwrap();
        let b2 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Incremental,
            None,
            None,
        )
        .unwrap();

        // Add an interrupted staging dir; retention must NOT count it as valid nor delete blobs blindly
        let _ = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            Some(1),
        );
        // Removing b1 leaves sole valid b2 (+1 interrupted): b2 must be protected!
        let pruned = retention_sched::prune_old_backups(&dest, 0, None).unwrap();
        assert_eq!(pruned, vec![b1.meta.id]);
        // Clear interrupted staging so GC can reclaim unreferenced unique_v1 while keeping shared_sha
        for m in engine::list_backups(&dest) {
            if m.status == "Interrupted" {
                engine::discard_interrupted_staging(&dest, &m.id).unwrap();
            }
        }
        let pruned2 = retention_sched::prune_old_backups(&dest, 1, None).unwrap();
        assert!(pruned2.is_empty());
        assert!(engine::verify_backup(&dest, &b2.meta.id, None).valid);
        assert!(engine::blobs_dir(&dest)
            .join(&shared_sha[..2])
            .join(&shared_sha)
            .is_file());
        assert!(!engine::blobs_dir(&dest)
            .join(&unique_v1_sha[..2])
            .join(&unique_v1_sha)
            .exists());

        // Concurrent backup execution must serialize safely without repo corruption
        let src_a = root.join("src_a");
        let src_b = root.join("src_b");
        fs::create_dir_all(&src_a).unwrap();
        fs::create_dir_all(&src_b).unwrap();
        fs::write(src_a.join("f.bin"), vec![0x12u8; 500_000]).unwrap();
        fs::write(src_b.join("f.bin"), vec![0x34u8; 500_000]).unwrap();

        let dest1 = dest.clone();
        let dest2 = dest.clone();
        let s1 = src_a.to_string_lossy().to_string();
        let s2 = src_b.to_string_lossy().to_string();
        let h1 = std::thread::spawn(move || {
            engine::run_backup(&[s1], &dest1, engine::BackupMode::Full, None, None)
        });
        let h2 = std::thread::spawn(move || {
            engine::run_backup(&[s2], &dest2, engine::BackupMode::Full, None, None)
        });
        let r1 = h1.join().unwrap().unwrap();
        let r2 = h2.join().unwrap().unwrap();
        assert!(engine::verify_backup(&dest, &r1.meta.id, None).valid);
        assert!(engine::verify_backup(&dest, &r2.meta.id, None).valid);

        // Destination disconnection fails cleanly without corrupting completed backup
        fs::remove_dir_all(&dest).unwrap();
        assert!(engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None
        )
        .is_err());

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn audit_regression_intermediate_dir_symlink_swap_and_cross_process_flock() {
        let root = temp_workspace("audit_fd_flock");
        let src = root.join("src");
        let sub = src.join("sub");
        let outside = root.join("outside_dir");
        let dest = root.join("dest");
        let restore_alt = root.join("restore_alt");
        fs::create_dir_all(&sub).unwrap();
        fs::create_dir_all(&outside).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(&restore_alt).unwrap();
        fs::write(sub.join("target.txt"), b"inside regular file").unwrap();
        fs::write(outside.join("target.txt"), b"SECRET OUTSIDE DATA").unwrap();

        // 1. Intermediate directory symlink swap during backup MUST be rejected by descriptor traversal
        let sub_for_hook = sub.clone();
        let outside_for_hook = outside.clone();
        let swapped = std::sync::atomic::AtomicBool::new(false);
        let dir_swap_err = engine::run_backup_with_hook(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some("FdRacePass#1"),
            None,
            Some(&|_p: &Path| {
                if !swapped.swap(true, std::sync::atomic::Ordering::SeqCst) {
                    let _ = fs::remove_dir_all(&sub_for_hook);
                    let _ = symlink(&outside_for_hook, &sub_for_hook);
                }
            }),
        );
        assert!(
            dir_swap_err.is_err(),
            "Intermediate directory symlink swap must be rejected"
        );
        assert!(engine::list_backups(&dest)
            .iter()
            .all(|m| m.status == "Interrupted"));

        // 2. Clean repo & test real cross-process OS `flock` serialization
        let _ = fs::remove_dir_all(&sub);
        let _ = fs::remove_dir_all(&dest);
        fs::create_dir_all(&sub).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::write(sub.join("target.txt"), b"clean payload").unwrap();

        let repo_root = engine::store_root(&dest);
        fs::create_dir_all(&repo_root).unwrap();
        let lock_file = repo_root.join(".nova-backup.lock");
        let lock_marker = root.join("flock_done");

        let mut child = crate::safe_cmd::trusted_command("flock")
            .expect("flock command available")
            .arg("-x")
            .arg(&lock_file)
            .arg(crate::safe_cmd::resolve_trusted_binary("sh").expect("sh available"))
            .arg("-c")
            .arg(format!("sleep 0.35; touch '{}'", lock_marker.display()))
            .spawn()
            .expect("flock command available");

        std::thread::sleep(std::time::Duration::from_millis(80));
        let run = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some("CrossProcPass"),
            None,
        )
        .unwrap();
        assert!(
            lock_marker.exists(),
            "run_backup must wait until separate process releases OS flock"
        );
        assert!(child.wait().unwrap().success());
        assert!(engine::verify_backup(&dest, &run.meta.id, Some("CrossProcPass")).valid);

        // 3. Intermediate symlink placed in restore target parent MUST be rejected cleanly
        symlink(&outside, restore_alt.join("src")).unwrap();
        let sym_restore = restore::execute_restore(
            &dest,
            &run.meta.id,
            None,
            Some(restore_alt.to_str().unwrap()),
            Some("CrossProcPass"),
            true,
        );
        assert!(sym_restore.is_err());

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn concurrent_restore_and_retention_locked_safely() {
        let root = temp_workspace("conc_restore_ret");
        let src = root.join("src");
        let dest = root.join("dest");
        let out_b1 = root.join("out_b1");
        let out_after = root.join("out_after");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        fs::write(src.join("a.bin"), vec![0x41u8; 64_000]).unwrap();
        fs::write(src.join("b.bin"), b"b1 unique payload").unwrap();
        let pass = "LockOrderPass#9";
        let b1 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();

        std::thread::sleep(std::time::Duration::from_millis(20));
        fs::write(src.join("b.bin"), b"b2 newer payload").unwrap();
        let b2 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();

        // Start restoring b1; inside pre_file_hook (while execute_restore holds LOCK_SH), spawn
        // retention prune(keep=1) which wants LOCK_EX to delete b1!
        let prune_finished = std::sync::Arc::new(std::sync::atomic::AtomicBool::new(false));
        let prune_finished_flag = prune_finished.clone();
        let prune_handle: std::sync::Mutex<Option<std::thread::JoinHandle<Vec<String>>>> =
            std::sync::Mutex::new(None);
        let saw_prune_blocked = std::sync::atomic::AtomicBool::new(false);

        let dest_for_prune = dest.clone();
        let pass_owned = pass.to_string();
        let res = restore::execute_restore_with_hooks(
            &dest,
            &b1.meta.id,
            None,
            Some(out_b1.to_str().unwrap()),
            Some(pass),
            true,
            None,
            Some(&|idx: usize| {
                if idx == 0 {
                    let d = dest_for_prune.clone();
                    let p = pass_owned.clone();
                    let pf = prune_finished_flag.clone();
                    let h = std::thread::spawn(move || {
                        let out = retention_sched::prune_old_backups(&d, 1, Some(&p)).unwrap();
                        pf.store(true, std::sync::atomic::Ordering::SeqCst);
                        out
                    });
                    *prune_handle.lock().unwrap() = Some(h);
                    std::thread::sleep(std::time::Duration::from_millis(120));
                    // Prune MUST still be blocked waiting on LOCK_SH while restore owns the repo!
                    if !prune_finished.load(std::sync::atomic::Ordering::SeqCst) {
                        saw_prune_blocked.store(true, std::sync::atomic::Ordering::SeqCst);
                    }
                }
            }),
        )
        .unwrap();

        assert_eq!(res.restored_files, 2);
        assert!(
            saw_prune_blocked.load(std::sync::atomic::Ordering::SeqCst),
            "retention must block until shared restore lock releases"
        );
        assert_eq!(
            fs::read(out_b1.join("src/b.bin")).unwrap(),
            b"b1 unique payload"
        );

        let pruned = prune_handle.into_inner().unwrap().unwrap().join().unwrap();
        assert_eq!(pruned, vec![b1.meta.id.clone()]);
        assert!(engine::verify_backup(&dest, &b2.meta.id, Some(pass)).valid);

        // Restoring already-pruned b1 afterwards fails cleanly with zero partial/corrupt files written
        let post_err = restore::execute_restore(
            &dest,
            &b1.meta.id,
            None,
            Some(out_after.to_str().unwrap()),
            Some(pass),
            false,
        );
        assert!(post_err.is_err());
        assert!(!out_after.join("src/a.bin").exists());

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn rejects_malicious_blob_prefix_and_blob_file_symlinks() {
        let root = temp_workspace("blob_symlinks");
        let src = root.join("src");
        let dest = root.join("dest");
        let out = root.join("out");
        let outside_dir = root.join("outside_dir");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(&outside_dir).unwrap();
        fs::write(outside_dir.join("precious.txt"), b"DO NOT DELETE OR READ").unwrap();
        fs::write(src.join("one.txt"), b"sample content one").unwrap();

        let b1 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        let man1 = engine::load_manifest(&dest, &b1.meta.id, None).unwrap();
        let entry = man1
            .entries
            .iter()
            .find(|e| e.kind == engine::EntryKind::File)
            .unwrap();
        let (prefix, fname) = engine::split_blob_rel(&entry.blob_rel).unwrap();
        let prefix_dir = engine::blobs_dir(&dest).join(prefix);
        let blob_path = prefix_dir.join(fname);

        // 1. Replace final blob file with symlink -> outside precious.txt
        let orig_blob = fs::read(&blob_path).unwrap();
        fs::remove_file(&blob_path).unwrap();
        symlink(outside_dir.join("precious.txt"), &blob_path).unwrap();

        assert!(!engine::verify_backup(&dest, &b1.meta.id, None).valid);
        assert!(restore::execute_restore(
            &dest,
            &b1.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true
        )
        .is_err());

        // Create second backup & run prune: symlinked blob in GC must reject cleanly and NOT delete target
        fs::write(src.join("one.txt"), b"updated v2 content").unwrap();
        let _b2 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        assert!(retention_sched::prune_old_backups(&dest, 1, None).is_err());
        assert_eq!(
            fs::read(outside_dir.join("precious.txt")).unwrap(),
            b"DO NOT DELETE OR READ"
        );

        // Restore regular blob so prefix symlink test starts cleanly, then swap prefix dir to symlink
        fs::remove_file(&blob_path).unwrap();
        fs::write(&blob_path, &orig_blob).unwrap();
        fs::remove_dir_all(&prefix_dir).unwrap();
        symlink(&outside_dir, &prefix_dir).unwrap();

        // Malicious symlinked blob prefix directory must fail verify, restore, and GC without escaping
        assert!(!engine::verify_backup(&dest, &b1.meta.id, None).valid);
        assert!(restore::execute_restore(
            &dest,
            &b1.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true
        )
        .is_err());
        assert!(retention_sched::prune_old_backups(&dest, 1, None).is_err());
        assert_eq!(
            fs::read(outside_dir.join("precious.txt")).unwrap(),
            b"DO NOT DELETE OR READ"
        );

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn rejects_intermediate_restore_ancestor_symlink_replacement() {
        let root = temp_workspace("restore_anc_race");
        let src = root.join("src");
        let dest = root.join("dest");
        let outside_dir = root.join("outside_escape");
        let anc_dir = root.join("anc");
        fs::create_dir_all(src.join("deep")).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(&outside_dir).unwrap();
        fs::write(src.join("deep/f1.txt"), b"first file").unwrap();
        fs::write(src.join("deep/f2.txt"), b"second file").unwrap();

        let b1 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        // A. Pre-existing intermediate ancestor symlink above target_dir rejected by anchored `/` walk
        symlink(&outside_dir, &anc_dir).unwrap();
        let target_via_anc_symlink = anc_dir.join("nested_restore");
        let pre_err = restore::execute_restore(
            &dest,
            &b1.meta.id,
            None,
            Some(target_via_anc_symlink.to_str().unwrap()),
            None,
            true,
        );
        assert!(pre_err.is_err());
        assert!(!outside_dir.join("nested_restore").exists());

        // B. Dynamic replacement of intermediate restore directory mid-restore rejected cleanly
        fs::remove_file(&anc_dir).unwrap();
        fs::create_dir_all(anc_dir.join("sub")).unwrap();
        let swapped = std::sync::atomic::AtomicBool::new(false);
        let sub_path = anc_dir.join("sub");
        let outside_clone = outside_dir.clone();
        let mid_err = restore::execute_restore_with_hooks(
            &dest,
            &b1.meta.id,
            None,
            Some(sub_path.to_str().unwrap()),
            None,
            true,
            None,
            Some(&|idx: usize| {
                if idx == 1 && !swapped.swap(true, std::sync::atomic::Ordering::SeqCst) {
                    let src_sub = sub_path.join("src");
                    let _ = fs::remove_dir_all(&src_sub);
                    let _ = symlink(&outside_clone, &src_sub);
                }
            }),
        );
        assert!(
            mid_err.is_err(),
            "Replacing intermediate restore directory with symlink must fail"
        );
        assert!(!outside_dir.join("deep/f2.txt").exists());

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn encrypted_incremental_reuses_unchanged_blobs_and_verifies_and_restores() {
        let root = temp_workspace("enc_inc_reuse");
        let src = root.join("src");
        let dest = root.join("dest");
        let out_inc = root.join("out_inc");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();

        fs::write(src.join("unchanged.txt"), b"static encrypted payload").unwrap();
        fs::write(src.join("changing.txt"), b"version 1").unwrap();

        let pass = "EncIncPass#2026";
        let full = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            Some(pass),
            None,
        )
        .unwrap();
        assert!(full.meta.encrypted);

        std::thread::sleep(std::time::Duration::from_millis(20));
        fs::write(src.join("changing.txt"), b"version 2 updated").unwrap();

        let inc = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Incremental,
            Some(pass),
            None,
        )
        .unwrap();
        assert_eq!(inc.reused_files, 1);
        assert_eq!(inc.copied_files, 1);
        assert_eq!(inc.meta.parent_id, full.meta.id);

        let verify = engine::verify_backup(&dest, &inc.meta.id, Some(pass));
        assert!(
            verify.valid,
            "Incremental verification failed: {}",
            verify.detail
        );

        let restored = restore::execute_restore(
            &dest,
            &inc.meta.id,
            None,
            Some(out_inc.to_str().unwrap()),
            Some(pass),
            true,
        )
        .unwrap();
        assert_eq!(restored.restored_files, 2);
        assert_eq!(
            fs::read(out_inc.join("src/unchanged.txt")).unwrap(),
            b"static encrypted payload"
        );
        assert_eq!(
            fs::read(out_inc.join("src/changing.txt")).unwrap(),
            b"version 2 updated"
        );

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn hardens_json_zeroization_and_rejects_ancestor_symlink_toctou() {
        let mut parsed =
            crate::json_min::parse_json("{\"op\":\"run_backup\",\"passphrase\":\"top-secret-42\"}")
                .unwrap();
        crate::json_min::zeroize_json_value(&mut parsed);
        assert!(parsed.get("passphrase").is_none());

        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0);
        let root =
            std::env::temp_dir().join(format!("nova-bk-toctou-{}-{}", std::process::id(), nanos));
        let _ = fs::remove_dir_all(&root);
        let real_dir = root.join("real");
        let link_alias = root.join("alias");
        let sub_inside_real = real_dir.join("nested");
        fs::create_dir_all(&sub_inside_real).unwrap();
        std::os::unix::fs::symlink(&real_dir, &link_alias).unwrap();

        let src_ok = root.join("src");
        fs::create_dir_all(&src_ok).unwrap();
        fs::write(src_ok.join("doc.txt"), b"hello").unwrap();

        let via_ancestor_link = link_alias.join("nested");
        let bad_dest = engine::run_backup(
            &[src_ok.to_string_lossy().to_string()],
            &via_ancestor_link,
            engine::BackupMode::Full,
            None,
            None,
        );
        assert!(bad_dest.is_err());

        let bad_src = engine::run_backup(
            &[via_ancestor_link.to_string_lossy().to_string()],
            &real_dir,
            engine::BackupMode::Full,
            None,
            None,
        );
        assert!(bad_src.is_err());

        // Symlinked nova-backups/snapshots inside dest must fail closed via openat(O_NOFOLLOW).
        let dest_sym = root.join("dest-sym-snap");
        let decoy_snaps = root.join("decoy-snaps");
        fs::create_dir_all(&decoy_snaps).unwrap();
        let sym_repo = dest_sym.join("nova-backups");
        fs::create_dir_all(&sym_repo).unwrap();
        std::os::unix::fs::symlink(&decoy_snaps, sym_repo.join("snapshots")).unwrap();
        let bad_repo_sym = engine::run_backup(
            &[src_ok.to_string_lossy().to_string()],
            &dest_sym,
            engine::BackupMode::Full,
            None,
            None,
        );
        assert!(bad_repo_sym.is_err());

        // Real backup & space/df query work with special characters and leading '-' directories.
        let special_root = root.join("-O'Brien (v1) [x86_64] & café");
        let special_src = special_root.join("src");
        let special_dest = special_root.join("dest");
        fs::create_dir_all(&special_src).unwrap();
        fs::create_dir_all(&special_dest).unwrap();
        fs::write(special_src.join("data & 'quote'.txt"), b"ok").unwrap();
        let special_ok = engine::run_backup(
            &[special_src.to_string_lossy().to_string()],
            &special_dest,
            engine::BackupMode::Full,
            None,
            None,
        );
        assert!(special_ok.is_ok());

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn rejects_restore_overwrite_races_creation_replacement_symlink_and_dir_sub() {
        let root = temp_workspace("restore_race_matrix");
        let src = root.join("src");
        let dest = root.join("dest");
        let out = root.join("out");
        let outside = root.join("outside_precious.txt");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(out.join("src")).unwrap();
        fs::write(&outside, b"OUTSIDE_KEEP").unwrap();
        fs::write(src.join("a.txt"), b"backup a").unwrap();
        fs::write(src.join("b.txt"), b"backup b").unwrap();

        let bk = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        let target_a = out.join("src/a.txt");
        let target_b = out.join("src/b.txt");

        // A1. Preview sees a.txt conflicting & b.txt missing; concurrent creation of b.txt after preview must fail even with confirmOverwrite=true.
        fs::write(&target_a, b"existing a v1").unwrap();
        let p1 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        assert_eq!(p1.conflict_count, 1);
        assert!(!p1.preview_token.is_empty());

        fs::write(&target_b, b"created after preview").unwrap();
        let err_a1 = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p1.preview_token),
        )
        .unwrap_err();
        assert!(err_a1.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&target_b).unwrap(), b"created after preview");

        // A2. Fresh preview includes both; content/inode replacement after preview must fail.
        let p2 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        assert_eq!(p2.conflict_count, 2);
        std::thread::sleep(std::time::Duration::from_millis(5));
        fs::write(&target_a, b"replaced after p2 with longer body").unwrap();
        let err_a2 = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p2.preview_token),
        )
        .unwrap_err();
        assert!(err_a2.contains("ConflictConfirmationRequired"));
        assert_eq!(
            fs::read(&target_a).unwrap(),
            b"replaced after p2 with longer body"
        );

        // A3. Symlink substitution after preview must fail and leave external target intact.
        let p3 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        fs::remove_file(&target_a).unwrap();
        symlink(&outside, &target_a).unwrap();
        let err_a3 = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p3.preview_token),
        )
        .unwrap_err();
        assert!(err_a3.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&outside).unwrap(), b"OUTSIDE_KEEP");

        // A4. Directory substitution after preview must fail and preserve directory contents.
        fs::remove_file(&target_a).unwrap();
        fs::write(&target_a, b"regular again").unwrap();
        let p4 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        fs::remove_file(&target_a).unwrap();
        fs::create_dir_all(&target_a).unwrap();
        fs::write(target_a.join("keep_dir_child.txt"), b"dir child").unwrap();
        let err_a4 = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p4.preview_token),
        )
        .unwrap_err();
        assert!(err_a4.contains("ConflictConfirmationRequired"));
        assert_eq!(
            fs::read(target_a.join("keep_dir_child.txt")).unwrap(),
            b"dir child"
        );

        // B1. Mid-execution concurrent creation race of missing file b.txt while confirmOverwrite=true.
        fs::remove_dir_all(&target_a).unwrap();
        fs::remove_file(&target_b).unwrap();
        fs::write(&target_a, b"a confirmed").unwrap();
        let err_b1 = restore::execute_restore_with_hooks(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            None,
            Some(&|idx: usize| {
                if idx == 1 {
                    let _ = fs::write(&target_b, b"mid-flight created b");
                }
            }),
        )
        .unwrap_err();
        assert!(err_b1.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&target_b).unwrap(), b"mid-flight created b");

        // B2. Mid-execution replacement of confirmed file a.txt.
        let err_b2 = restore::execute_restore_with_hooks(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            None,
            Some(&|idx: usize| {
                if idx == 0 {
                    let _ = fs::write(&target_a, b"mid-flight swapped content");
                }
            }),
        )
        .unwrap_err();
        assert!(err_b2.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&target_a).unwrap(), b"mid-flight swapped content");

        // B3. Mid-execution symlink substitution on confirmed target.
        let err_b3 = restore::execute_restore_with_hooks(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            None,
            Some(&|idx: usize| {
                if idx == 0 {
                    let _ = fs::remove_file(&target_a);
                    let _ = symlink(&outside, &target_a);
                }
            }),
        )
        .unwrap_err();
        assert!(err_b3.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&outside).unwrap(), b"OUTSIDE_KEEP");

        // B4. Mid-execution directory substitution on confirmed target.
        fs::remove_file(&target_a).unwrap();
        fs::write(&target_a, b"confirmed regular before dir sub").unwrap();
        let err_b4 = restore::execute_restore_with_hooks(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            None,
            Some(&|idx: usize| {
                if idx == 0 {
                    let _ = fs::remove_file(&target_a);
                    let _ = fs::create_dir_all(&target_a);
                    let _ = fs::write(target_a.join("nested.txt"), b"keep");
                }
            }),
        )
        .unwrap_err();
        assert!(err_b4.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(target_a.join("nested.txt")).unwrap(), b"keep");

        // Fresh preview + execute with zero changes succeeds cleanly.
        fs::remove_dir_all(&target_a).unwrap();
        let p_final =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        assert_eq!(p_final.conflict_count, 1);
        let ok = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p_final.preview_token),
        )
        .unwrap();
        assert_eq!(ok.restored_files, 2);
        assert_eq!(fs::read(&target_a).unwrap(), b"backup a");
        assert_eq!(fs::read(&target_b).unwrap(), b"backup b");

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn enforces_anchored_repo_manifest_and_source_reads_while_preserving_intra_symlinks() {
        let root = temp_workspace("anchored_reads");
        let src = root.join("src");
        let dest = root.join("dest");
        let restore_out = root.join("restored");
        let outside_secret = root.join("outside_secret.json");
        fs::create_dir_all(src.join("sub")).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::write(&outside_secret, b"{\"secret\":\"do-not-read\"}").unwrap();
        fs::write(src.join("sub/target.txt"), b"intra target content").unwrap();
        symlink("sub/target.txt", src.join("link_ok")).unwrap();
        symlink(&outside_secret, src.join("link_escape")).unwrap();

        let bk = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        assert_eq!(bk.skipped_symlinks, 1);

        // Intra-scope relative symlink must be preserved as metadata & restored as relative symlink.
        let loaded = engine::load_manifest(&dest, &bk.meta.id, None).unwrap();
        assert!(loaded.entries.iter().any(|e| {
            e.kind == engine::EntryKind::Symlink
                && e.rel_path.ends_with("link_ok")
                && e.link_target == "sub/target.txt"
        }));
        restore::execute_restore(
            &dest,
            &bk.meta.id,
            None,
            Some(restore_out.to_str().unwrap()),
            None,
            false,
        )
        .unwrap();
        assert_eq!(
            fs::read_link(restore_out.join("src/link_ok")).unwrap(),
            PathBuf::from("sub/target.txt")
        );

        // Traversal backup ID rejected cleanly.
        assert!(engine::load_manifest(&dest, "../etc", None).is_err());

        // Manifest symlink attack: replacing manifest.json with symlink must fail load & verify,
        // and mark snapshot Corrupted in list_backups.
        let snap_dir = engine::snapshots_dir(&dest).join(&bk.meta.id);
        let man_json = snap_dir.join("manifest.json");
        let orig_man = fs::read(&man_json).unwrap();
        fs::remove_file(&man_json).unwrap();
        symlink(&outside_secret, &man_json).unwrap();

        assert!(engine::load_manifest(&dest, &bk.meta.id, None).is_err());
        assert!(!engine::verify_backup(&dest, &bk.meta.id, None).valid);
        let listed = engine::list_backups(&dest);
        assert_eq!(listed[0].integrity_state, "Corrupted");

        // Restore regular manifest.json, then replace backup.meta.json with symlink -> must also fail O_NOFOLLOW.
        fs::remove_file(&man_json).unwrap();
        fs::write(&man_json, &orig_man).unwrap();
        let meta_json = snap_dir.join("backup.meta.json");
        let orig_meta = fs::read(&meta_json).unwrap();
        fs::remove_file(&meta_json).unwrap();
        symlink(&outside_secret, &meta_json).unwrap();
        assert!(engine::load_manifest(&dest, &bk.meta.id, None).is_err());

        // Restore backup.meta.json; test locked repo_fd pinning against repository directory replacement.
        fs::remove_file(&meta_json).unwrap();
        fs::write(&meta_json, &orig_meta).unwrap();

        let shared_lock = engine::RepoLockGuard::acquire_shared_if_exists(&dest)
            .unwrap()
            .unwrap();
        let moved_repo = root.join("moved_repo");
        fs::rename(engine::store_root(&dest), &moved_repo).unwrap();
        let decoy_repo = root.join("decoy_repo");
        fs::create_dir_all(&decoy_repo).unwrap();
        symlink(&decoy_repo, engine::store_root(&dest)).unwrap();

        // Reads using held repo_fd stay pinned to the original repository inode while path-based
        // open rejects the swapped symlinked nova-backups directory!
        assert!(engine::verify_backup_in_repo(shared_lock.repo_fd(), &bk.meta.id, None).valid);
        assert!(engine::load_manifest_unlocked(&dest, &bk.meta.id, None).is_err());
        assert!(engine::list_backups_unlocked(&dest).is_empty());
        drop(shared_lock);

        // Restore real repo, then test FIFO (special file), symlinked manifest.sha256,
        // snapshot ID mismatch, and nested intra-scope relative + directory symlinks.
        fs::remove_file(engine::store_root(&dest)).unwrap();
        fs::rename(&moved_repo, engine::store_root(&dest)).unwrap();
        assert!(engine::verify_backup_unlocked(&dest, &bk.meta.id, None).valid);
        assert_eq!(engine::list_backups_unlocked(&dest).len(), 1);

        // Symlinked manifest.sha256 must fail unlocked load & verify without following outside target.
        let man_sha = snap_dir.join("manifest.sha256");
        let orig_sha = fs::read(&man_sha).unwrap();
        fs::remove_file(&man_sha).unwrap();
        symlink(&outside_secret, &man_sha).unwrap();
        assert!(engine::load_manifest_unlocked(&dest, &bk.meta.id, None).is_err());
        assert!(!engine::verify_backup_unlocked(&dest, &bk.meta.id, None).valid);
        assert_eq!(
            engine::list_backups_unlocked(&dest)[0].integrity_state,
            "Corrupted"
        );
        fs::remove_file(&man_sha).unwrap();
        fs::write(&man_sha, &orig_sha).unwrap();

        // FIFO (special file) replacing manifest.json must NOT hang and must fail closed as non-regular!
        extern "C" {
            fn mkfifo(pathname: *const std::ffi::c_char, mode: u32) -> std::ffi::c_int;
        }
        fs::remove_file(&man_json).unwrap();
        let fifo_c = std::ffi::CString::new(man_json.to_str().unwrap()).unwrap();
        assert_eq!(unsafe { mkfifo(fifo_c.as_ptr(), 0o600) }, 0);
        assert!(engine::load_manifest_unlocked(&dest, &bk.meta.id, None).is_err());
        assert!(!engine::verify_backup_unlocked(&dest, &bk.meta.id, None).valid);
        fs::remove_file(&man_json).unwrap();
        fs::write(&man_json, &orig_man).unwrap();

        // Snapshot ID spoofing (copying valid snapshot into another directory name) must be rejected.
        let spoof_dir = engine::snapshots_dir(&dest).join("bk-spoofed-9999");
        fs::create_dir_all(&spoof_dir).unwrap();
        fs::write(spoof_dir.join("backup.meta.json"), &orig_meta).unwrap();
        fs::write(spoof_dir.join("manifest.json"), &orig_man).unwrap();
        fs::write(spoof_dir.join("manifest.sha256"), &orig_sha).unwrap();
        assert!(engine::load_manifest_unlocked(&dest, "bk-spoofed-9999", None).is_err());
        assert!(!engine::verify_backup_unlocked(&dest, "bk-spoofed-9999", None).valid);
        let _ = fs::remove_dir_all(&spoof_dir);

        // Nested intra-scope relative symlink (`../sub/target.txt`) and intra-scope directory symlink
        // must preserve symlink metadata without duplicating or escaping.
        fs::create_dir_all(src.join("nested")).unwrap();
        symlink("../sub/target.txt", src.join("nested/rel_up")).unwrap();
        symlink("sub", src.join("dir_link")).unwrap();
        let bk2 = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();
        assert_eq!(bk2.skipped_symlinks, 1);
        let man2 = engine::load_manifest_unlocked(&dest, &bk2.meta.id, None).unwrap();
        assert!(man2.entries.iter().any(|e| {
            e.kind == engine::EntryKind::Symlink
                && e.rel_path.ends_with("nested/rel_up")
                && e.link_target == "../sub/target.txt"
        }));
        assert!(man2.entries.iter().any(|e| {
            e.kind == engine::EntryKind::Symlink
                && e.rel_path.ends_with("dir_link")
                && e.link_target == "sub"
        }));
        // Directory symlink must NOT be traversed as a duplicated directory tree!
        assert!(!man2
            .entries
            .iter()
            .any(|e| e.rel_path.contains("dir_link/target.txt")));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn concurrent_thread_restore_race_creation_and_replacement_returns_conflict() {
        let root = temp_workspace("restore_thread_race");
        let src = root.join("src");
        let dest = root.join("dest");
        let out = root.join("out");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(out.join("src")).unwrap();

        let big_payload = vec![0x77u8; 512_000];
        fs::write(src.join("first.bin"), &big_payload).unwrap();
        fs::write(src.join("second.bin"), b"second payload").unwrap();

        let bk = engine::run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            engine::BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        let p1 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        assert_eq!(p1.conflict_count, 0);

        // Spawn a real concurrent writer thread triggered right as restore begins file 0.
        let target_second = out.join("src/second.bin");
        let racer_handle = std::sync::Mutex::new(None);
        let err = restore::execute_restore_with_preview_and_hooks(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p1.preview_token),
            Some(&|idx: usize| {
                if idx == 0 {
                    let t = target_second.clone();
                    let h = std::thread::spawn(move || {
                        let _ = fs::write(&t, b"concurrently created by another thread");
                    });
                    *racer_handle.lock().unwrap() = Some(h);
                    std::thread::sleep(std::time::Duration::from_millis(25));
                }
            }),
        )
        .unwrap_err();
        if let Some(h) = racer_handle.into_inner().unwrap() {
            h.join().unwrap();
        }
        assert!(err.contains("ConflictConfirmationRequired"));
        assert_eq!(
            fs::read(&target_second).unwrap(),
            b"concurrently created by another thread"
        );

        // Directory entry substituted by symlink after preview must also fail with ConflictConfirmationRequired.
        let dir_sub_out = root.join("dir_sub_out");
        let outside_dir = root.join("outside_dir");
        fs::create_dir_all(&dir_sub_out).unwrap();
        fs::create_dir_all(&outside_dir).unwrap();
        let p_dir = restore::preview_restore(
            &dest,
            &bk.meta.id,
            None,
            Some(dir_sub_out.to_str().unwrap()),
            None,
        )
        .unwrap();
        symlink(&outside_dir, dir_sub_out.join("src")).unwrap();
        let err_dir = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(dir_sub_out.to_str().unwrap()),
            None,
            true,
            Some(&p_dir.preview_token),
        )
        .unwrap_err();
        assert!(err_dir.contains("ConflictConfirmationRequired"));
        assert!(!outside_dir.join("first.bin").exists());

        // Authoritative restore boundary: execute_restore_with_preview(confirm_overwrite=true)
        // MUST reject missing or invalid preview tokens even when called directly in Rust!
        fs::write(out.join("src/second.bin"), b"existing second").unwrap();
        let missing_tok_err = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            None,
        )
        .unwrap_err();
        assert!(missing_tok_err.contains("ConflictConfirmationRequired"));

        let invalid_tok_err = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some("not-a-valid-token"),
        )
        .unwrap_err();
        assert!(invalid_tok_err.contains("ConflictConfirmationRequired"));

        // ctime detection: in-place overwrite preserving exact length and mtime must still trigger ConflictConfirmationRequired!
        let ctime_target = out.join("src/first.bin");
        fs::write(&ctime_target, b"12345678").unwrap();
        let saved_mtime = fs::metadata(&ctime_target).unwrap().modified().unwrap();
        let p_ctime =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        std::thread::sleep(std::time::Duration::from_millis(20));
        {
            use std::io::Write as _;
            let mut f = fs::OpenOptions::new()
                .write(true)
                .truncate(false)
                .open(&ctime_target)
                .unwrap();
            f.write_all(b"MUTATED!").unwrap();
            f.sync_all().unwrap();
            f.set_modified(saved_mtime).unwrap();
        }
        let ctime_err = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p_ctime.preview_token),
        )
        .unwrap_err();
        assert!(ctime_err.contains("ConflictConfirmationRequired"));
        assert_eq!(fs::read(&ctime_target).unwrap(), b"MUTATED!");

        // Fresh preview after ctime mismatch succeeds cleanly even though RENAME_EXCHANGE updates ctime.
        let p_ctime2 =
            restore::preview_restore(&dest, &bk.meta.id, None, Some(out.to_str().unwrap()), None)
                .unwrap();
        let ok_after = restore::execute_restore_with_preview(
            &dest,
            &bk.meta.id,
            None,
            Some(out.to_str().unwrap()),
            None,
            true,
            Some(&p_ctime2.preview_token),
        )
        .unwrap();
        assert_eq!(ok_after.state, "Completed");

        let _ = fs::remove_dir_all(&root);
    }
}
