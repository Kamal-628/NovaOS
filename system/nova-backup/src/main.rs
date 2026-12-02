//! Unprivileged/Polkit-delegated `nova-backupd` worker binary speaking bounded JSON lines.

use std::env;
use std::io::{self, BufRead, Read, Write};
use std::path::Path;

use nova_backup::crypto::{store_passphrase_in_keyring, zeroize_bytes};
use nova_backup::engine::{
    discard_interrupted_staging, meta_to_json_str, run_backup, verify_backup, BackupMode,
};
use nova_backup::json_min::{escape_json, parse_json, push_json_str_array, JsonValue};
use nova_backup::restore::execute_restore;
use nova_backup::retention_sched::{
    generate_systemd_timer_units, prune_old_backups, ScheduleConfig,
};
use nova_backup::{dashboard_to_json, execute_restore_to_json, files_to_json, run_preview_restore};

fn read_bounded_request<R: BufRead>(reader: &mut R) -> Option<String> {
    let mut buf = Vec::with_capacity(512);
    let n = reader.take(65536).read_until(b'\n', &mut buf).ok()?;
    if n == 0 {
        return None;
    }
    if !buf.ends_with(b"\n") {
        let mut sink = [0u8; 256];
        while let Ok(read) = reader.read(&mut sink) {
            if read == 0 || sink[..read].contains(&b'\n') {
                break;
            }
        }
        return Some(String::new());
    }
    Some(String::from_utf8_lossy(&buf).trim().to_string())
}

fn handle_json_request(raw: &str, quit_flag: &mut bool) -> String {
    let Some(req) = parse_json(raw) else {
        return "{\"ok\":false,\"error\":\"Invalid JSON request\"}".to_string();
    };
    let op = req.get("op").and_then(JsonValue::as_str).unwrap_or("");
    let dest_dir = req.get("destDir").and_then(JsonValue::as_str).unwrap_or("");
    let backup_id = req
        .get("backupId")
        .and_then(JsonValue::as_str)
        .unwrap_or("");
    let passphrase = req
        .get("passphrase")
        .and_then(JsonValue::as_str)
        .filter(|s| !s.is_empty());

    match op {
        "quit" => {
            *quit_flag = true;
            "{\"ok\":true}".to_string()
        }
        "dashboard" => {
            let cfg = ScheduleConfig {
                frequency: req
                    .get("frequency")
                    .and_then(JsonValue::as_str)
                    .unwrap_or("Manual")
                    .to_string(),
                keep_count: req
                    .get("keepCount")
                    .and_then(JsonValue::as_u64)
                    .unwrap_or(5)
                    .clamp(1, 100) as usize,
                destination_path: dest_dir.to_string(),
                ..ScheduleConfig::default()
            };
            dashboard_to_json(dest_dir, &cfg)
        }
        "list_files" => files_to_json(Path::new(dest_dir), backup_id, passphrase),
        "run_backup" => {
            let sources: Vec<String> = req
                .get("sources")
                .and_then(JsonValue::as_array)
                .map(|a| {
                    a.iter()
                        .filter_map(JsonValue::as_str)
                        .map(str::to_string)
                        .collect()
                })
                .unwrap_or_default();
            let mode = match req.get("mode").and_then(JsonValue::as_str) {
                Some("Full") => BackupMode::Full,
                _ => BackupMode::Incremental,
            };
            match run_backup(&sources, Path::new(dest_dir), mode, passphrase, None) {
                Ok(res) => format!(
                    "{{\"ok\":true,\"meta\":{},\"reusedFiles\":{},\"copiedFiles\":{},\"skippedSymlinks\":{}}}",
                    meta_to_json_str(&res.meta),
                    res.reused_files,
                    res.copied_files,
                    res.skipped_symlinks
                ),
                Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
            }
        }
        "verify_backup" => {
            let v = verify_backup(Path::new(dest_dir), backup_id, passphrase);
            let mut j = format!(
                "{{\"ok\":true,\"backupId\":\"{}\",\"valid\":{},\"state\":\"{}\",\"checkedFiles\":{},\"detail\":\"{}\",\"failedFiles\":",
                escape_json(&v.backup_id),
                v.valid,
                escape_json(&v.state),
                v.checked_files,
                escape_json(&v.detail),
            );
            push_json_str_array(&mut j, &v.failed_files);
            j.push('}');
            j
        }
        "preview_restore" => {
            let filter = req.get("filter").and_then(JsonValue::as_str);
            let target_dir = req.get("targetDir").and_then(JsonValue::as_str);
            run_preview_restore(
                Path::new(dest_dir),
                backup_id,
                filter,
                target_dir,
                passphrase,
            )
        }
        "execute_restore" => {
            let filter = req.get("filter").and_then(JsonValue::as_str);
            let target_dir = req.get("targetDir").and_then(JsonValue::as_str);
            let confirm = req
                .get("confirmOverwrite")
                .and_then(JsonValue::as_bool)
                .unwrap_or(false);
            execute_restore_to_json(execute_restore(
                Path::new(dest_dir),
                backup_id,
                filter,
                target_dir,
                passphrase,
                confirm,
            ))
        }
        "prune_backups" => {
            let keep = req
                .get("keepCount")
                .and_then(JsonValue::as_u64)
                .unwrap_or(5)
                .clamp(1, 100) as usize;
            match prune_old_backups(Path::new(dest_dir), keep, passphrase) {
                Ok(removed) => {
                    let mut j = "{\"ok\":true,\"removed\":".to_string();
                    push_json_str_array(&mut j, &removed);
                    j.push('}');
                    j
                }
                Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
            }
        }
        "discard_staging" => match discard_interrupted_staging(Path::new(dest_dir), backup_id) {
            Ok(()) => "{\"ok\":true}".to_string(),
            Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
        },
        "systemd_preview" => {
            let cfg = ScheduleConfig {
                frequency: req
                    .get("frequency")
                    .and_then(JsonValue::as_str)
                    .unwrap_or("Daily")
                    .to_string(),
                custom_hours: req
                    .get("customHours")
                    .and_then(JsonValue::as_u64)
                    .unwrap_or(24),
                keep_count: req
                    .get("keepCount")
                    .and_then(JsonValue::as_u64)
                    .unwrap_or(5) as usize,
                ..ScheduleConfig::default()
            };
            let (svc, tmr) = generate_systemd_timer_units(&cfg);
            format!(
                "{{\"ok\":true,\"serviceUnit\":\"{}\",\"timerUnit\":\"{}\"}}",
                escape_json(&svc),
                escape_json(&tmr)
            )
        }
        "keyring_store" => {
            let prof = req
                .get("profileId")
                .and_then(JsonValue::as_str)
                .unwrap_or("");
            match passphrase {
                Some(p) => match store_passphrase_in_keyring(prof, p) {
                    Ok(()) => "{\"ok\":true}".to_string(),
                    Err(e) => format!("{{\"ok\":false,\"error\":\"{}\"}}", escape_json(&e)),
                },
                None => "{\"ok\":false,\"error\":\"Passphrase required\"}".to_string(),
            }
        }
        "keyring_lookup" => "{\"ok\":false,\"error\":\"Plaintext keyring passphrase lookup over worker IPC is restricted\"}".to_string(),
        _ => "{\"ok\":false,\"error\":\"Unsupported operation\"}".to_string(),
    }
}

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() >= 2 && args[1] == "--interactive" {
        let stdin = io::stdin();
        let mut locked = stdin.lock();
        let mut stdout = io::stdout();
        let mut quit_flag = false;
        while let Some(mut line) = read_bounded_request(&mut locked) {
            if line.is_empty() {
                let _ = writeln!(
                    stdout,
                    "{{\"ok\":false,\"error\":\"Request exceeded 64 KiB bound\"}}"
                );
                let _ = stdout.flush();
                continue;
            }
            let resp = handle_json_request(&line, &mut quit_flag);
            zeroize_bytes(unsafe { line.as_bytes_mut() });
            let _ = writeln!(stdout, "{resp}");
            let _ = stdout.flush();
            if quit_flag {
                break;
            }
        }
        return;
    }

    let dest = args.get(1).map(String::as_str).unwrap_or("");
    println!("{}", dashboard_to_json(dest, &ScheduleConfig::default()));
}
