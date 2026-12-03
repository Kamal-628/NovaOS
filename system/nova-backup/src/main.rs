//! Unprivileged/Polkit-delegated `nova-backupd` worker binary speaking bounded JSON lines.

use std::collections::{HashMap, HashSet, VecDeque};
use std::env;
use std::io::{self, BufRead, Read, Write};
use std::path::Path;
use std::time::{Duration, Instant};

use nova_backup::crypto::{store_passphrase_in_keyring, zeroize_bytes};
use nova_backup::engine::{
    discard_interrupted_staging, meta_to_json_str, run_backup, verify_backup, BackupMode,
};
use nova_backup::json_min::{
    escape_json, parse_json, push_json_str_array, zeroize_json_value, JsonValue,
};
use nova_backup::restore::{execute_restore_with_preview, preview_restore};
use nova_backup::retention_sched::{
    generate_systemd_timer_units, prune_old_backups, ScheduleConfig,
};
use nova_backup::{
    dashboard_to_json, execute_restore_to_json, files_to_json, preview_restore_to_json,
};

type PreviewKey = (String, String, String, String);

fn normalize_path_key(raw: &str) -> String {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return String::new();
    }
    let no_trail = trimmed.trim_end_matches('/');
    if no_trail.is_empty() {
        "/".to_string()
    } else {
        no_trail.to_string()
    }
}

fn make_preview_key(
    dest_dir: &str,
    backup_id: &str,
    filter: Option<&str>,
    target_dir: Option<&str>,
) -> PreviewKey {
    (
        normalize_path_key(dest_dir),
        backup_id.to_string(),
        filter.map(str::trim).unwrap_or("").to_string(),
        target_dir.map(normalize_path_key).unwrap_or_default(),
    )
}

struct WorkerState {
    preview_ttl: Duration,
    preview_max_entries: usize,
    issued_tokens: HashMap<PreviewKey, (String, Instant)>,
    token_order: VecDeque<PreviewKey>,
    requires_fresh_preview: HashSet<PreviewKey>,
}

impl WorkerState {
    fn new() -> Self {
        Self {
            preview_ttl: Duration::from_secs(300),
            preview_max_entries: 64,
            issued_tokens: HashMap::new(),
            token_order: VecDeque::new(),
            requires_fresh_preview: HashSet::new(),
        }
    }

    fn record_preview(&mut self, key: PreviewKey, token: String) {
        self.token_order.retain(|k| k != &key);
        self.token_order.push_back(key.clone());
        self.issued_tokens
            .insert(key.clone(), (token, Instant::now()));
        self.requires_fresh_preview.remove(&key);
        while self.issued_tokens.len() > self.preview_max_entries {
            if let Some(evicted) = self.token_order.pop_front() {
                self.issued_tokens.remove(&evicted);
            } else {
                break;
            }
        }
    }

    fn clear_preview(&mut self, key: &PreviewKey) {
        self.issued_tokens.remove(key);
        self.token_order.retain(|k| k != key);
    }

    fn mark_requires_fresh(&mut self, key: PreviewKey) {
        self.clear_preview(&key);
        if self.requires_fresh_preview.len() >= 128 {
            self.requires_fresh_preview.clear();
        }
        self.requires_fresh_preview.insert(key);
    }
}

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

fn handle_json_request(raw: &str, state: &mut WorkerState, quit_flag: &mut bool) -> String {
    let Some(mut req) = parse_json(raw) else {
        return "{\"ok\":false,\"error\":\"Invalid JSON request\"}".to_string();
    };
    let resp = dispatch_json_request(&req, state, quit_flag);
    zeroize_json_value(&mut req);
    resp
}

fn dispatch_json_request(req: &JsonValue, state: &mut WorkerState, quit_flag: &mut bool) -> String {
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
            let key = make_preview_key(dest_dir, backup_id, filter, target_dir);
            let res = preview_restore(
                Path::new(dest_dir),
                backup_id,
                filter,
                target_dir,
                passphrase,
            );
            match &res {
                Ok(p) => state.record_preview(key, p.preview_token.clone()),
                Err(_) => state.clear_preview(&key),
            }
            preview_restore_to_json(res)
        }
        "execute_restore" => {
            let filter = req.get("filter").and_then(JsonValue::as_str);
            let target_dir = req.get("targetDir").and_then(JsonValue::as_str);
            let confirm = req
                .get("confirmOverwrite")
                .and_then(JsonValue::as_bool)
                .unwrap_or(false);
            let preview_token = req
                .get("previewToken")
                .and_then(JsonValue::as_str)
                .map(str::trim)
                .filter(|s| !s.is_empty());
            let key = make_preview_key(dest_dir, backup_id, filter, target_dir);

            if state.requires_fresh_preview.contains(&key) {
                return "{\"ok\":false,\"error\":\"ConflictConfirmationRequired: Destination state changed since preview; run preview_restore again before executing restore\"}".to_string();
            }

            let mut expired = false;
            let mut active_token: Option<String> = None;
            if let Some((issued_tok, issued_at)) = state.issued_tokens.get(&key) {
                if issued_at.elapsed() > state.preview_ttl {
                    expired = true;
                } else {
                    active_token = Some(issued_tok.clone());
                }
            }
            if expired {
                state.mark_requires_fresh(key);
                return "{\"ok\":false,\"error\":\"ConflictConfirmationRequired: PreviewRestore token expired; run preview_restore again before executing restore\"}".to_string();
            }

            if confirm {
                match (preview_token, active_token.as_deref()) {
                    (Some(provided), Some(expected)) if provided == expected => {}
                    _ => {
                        return "{\"ok\":false,\"error\":\"ConflictConfirmationRequired: Valid preview_restore authorization required before confirming overwrite\"}".to_string();
                    }
                }
            }

            let effective_token = preview_token.or(active_token.as_deref());
            let res = execute_restore_with_preview(
                Path::new(dest_dir),
                backup_id,
                filter,
                target_dir,
                passphrase,
                confirm,
                effective_token,
            );
            match &res {
                Ok(_) => {
                    state.clear_preview(&key);
                    state.requires_fresh_preview.remove(&key);
                }
                Err(e) => {
                    let is_simple_prompt = e.contains("would be overwritten")
                        || e.contains("requires overwrite confirmation");
                    if confirm || (e.contains("ConflictConfirmationRequired") && !is_simple_prompt) {
                        state.mark_requires_fresh(key);
                    }
                }
            }
            execute_restore_to_json(res)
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
        let mut state = WorkerState::new();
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
            let resp = handle_json_request(&line, &mut state, &mut quit_flag);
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

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::path::PathBuf;

    fn temp_dir(tag: &str) -> PathBuf {
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let dir = std::env::temp_dir().join(format!("nova_backupd_ipc_{tag}_{nanos}"));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn daemon_ipc_boundary_requires_valid_issued_preview_token_for_overwrite() {
        let root = temp_dir("auth");
        let src = root.join("src");
        let dest = root.join("dest");
        let out = root.join("out");
        let out2 = root.join("out2");
        let out3 = root.join("out3");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(&dest).unwrap();
        fs::create_dir_all(out.join("src")).unwrap();
        fs::create_dir_all(out2.join("src")).unwrap();
        fs::create_dir_all(out3.join("src")).unwrap();
        fs::write(src.join("file.txt"), b"backup payload").unwrap();
        fs::write(out.join("src/file.txt"), b"existing payload").unwrap();

        let bk = run_backup(
            &[src.to_string_lossy().to_string()],
            &dest,
            BackupMode::Full,
            None,
            None,
        )
        .unwrap();

        let mut state = WorkerState::new();
        let mut quit = false;

        // 1. Direct execute_restore with confirmOverwrite=true and NO previewToken MUST be rejected.
        let req_no_tok = format!(
            "{{\"op\":\"execute_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\",\"confirmOverwrite\":true}}",
            escape_json(&dest.to_string_lossy()),
            escape_json(&bk.meta.id),
            escape_json(&out.to_string_lossy()),
        );
        let resp_no_tok = handle_json_request(&req_no_tok, &mut state, &mut quit);
        assert!(resp_no_tok.contains("\"ok\":false"));
        assert!(resp_no_tok.contains("ConflictConfirmationRequired"));
        assert_eq!(
            fs::read(out.join("src/file.txt")).unwrap(),
            b"existing payload"
        );

        // 2. Direct execute_restore with forged/unissued previewToken MUST be rejected even if it guesses the hash!
        let real_preview =
            preview_restore(&dest, &bk.meta.id, None, Some(&out.to_string_lossy()), None).unwrap();
        let req_forged = format!(
            "{{\"op\":\"execute_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\",\"confirmOverwrite\":true,\"previewToken\":\"{}\"}}",
            escape_json(&dest.to_string_lossy()),
            escape_json(&bk.meta.id),
            escape_json(&out.to_string_lossy()),
            escape_json(&real_preview.preview_token),
        );
        let resp_forged = handle_json_request(&req_forged, &mut state, &mut quit);
        assert!(resp_forged.contains("\"ok\":false"));
        assert!(resp_forged.contains("ConflictConfirmationRequired"));
        assert_eq!(
            fs::read(out.join("src/file.txt")).unwrap(),
            b"existing payload"
        );

        // 3. Valid preview_restore -> execute_restore succeeds once, then replay fails closed.
        let req_prev = format!(
            "{{\"op\":\"preview_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\"}}",
            escape_json(&dest.to_string_lossy()),
            escape_json(&bk.meta.id),
            escape_json(&out.to_string_lossy()),
        );
        let resp_prev = handle_json_request(&req_prev, &mut state, &mut quit);
        let prev_json = parse_json(&resp_prev).unwrap();
        let tok = prev_json
            .get("previewToken")
            .and_then(JsonValue::as_str)
            .unwrap()
            .to_string();

        let req_exec = format!(
            "{{\"op\":\"execute_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\",\"confirmOverwrite\":true,\"previewToken\":\"{}\"}}",
            escape_json(&dest.to_string_lossy()),
            escape_json(&bk.meta.id),
            escape_json(&out.to_string_lossy()),
            escape_json(&tok),
        );
        let resp_exec = handle_json_request(&req_exec, &mut state, &mut quit);
        assert!(resp_exec.contains("\"ok\":true"), "{resp_exec}");
        assert_eq!(
            fs::read(out.join("src/file.txt")).unwrap(),
            b"backup payload"
        );

        let resp_replay = handle_json_request(&req_exec, &mut state, &mut quit);
        assert!(resp_replay.contains("\"ok\":false"));
        assert!(resp_replay.contains("ConflictConfirmationRequired"));

        // 4. Eviction fails closed and TTL expiry fails closed.
        state.preview_max_entries = 2;
        for td in [&out, &out2, &out3] {
            let p = format!(
                "{{\"op\":\"preview_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\"}}",
                escape_json(&dest.to_string_lossy()),
                escape_json(&bk.meta.id),
                escape_json(&td.to_string_lossy()),
            );
            assert!(handle_json_request(&p, &mut state, &mut quit).contains("\"ok\":true"));
        }
        let resp_evicted = handle_json_request(&req_exec, &mut state, &mut quit);
        assert!(resp_evicted.contains("\"ok\":false"));
        assert!(resp_evicted.contains("ConflictConfirmationRequired"));

        state.preview_ttl = Duration::from_millis(15);
        let p_exp = handle_json_request(&req_prev, &mut state, &mut quit);
        let exp_tok = parse_json(&p_exp)
            .unwrap()
            .get("previewToken")
            .and_then(JsonValue::as_str)
            .unwrap()
            .to_string();
        std::thread::sleep(Duration::from_millis(30));
        let req_exp = format!(
            "{{\"op\":\"execute_restore\",\"destDir\":\"{}\",\"backupId\":\"{}\",\"targetDir\":\"{}\",\"confirmOverwrite\":true,\"previewToken\":\"{}\"}}",
            escape_json(&dest.to_string_lossy()),
            escape_json(&bk.meta.id),
            escape_json(&out.to_string_lossy()),
            escape_json(&exp_tok),
        );
        let resp_exp = handle_json_request(&req_exp, &mut state, &mut quit);
        assert!(resp_exp.contains("\"ok\":false"));
        assert!(resp_exp.contains("ConflictConfirmationRequired"));

        let _ = fs::remove_dir_all(&root);
    }
}
