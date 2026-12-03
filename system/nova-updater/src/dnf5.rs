//! DNF5 repository, update, history, advisory, and RPM GPG authenticity inspection.

use std::collections::{BTreeMap, HashMap};
use std::env;
use std::ffi::{c_int, c_short, c_ulong};
use std::fs;
use std::io::{self, Read};
use std::os::unix::io::AsRawFd;
use std::os::unix::process::CommandExt;
use std::path::Path;
use std::process::{Child, Command, Output, Stdio};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

const SIGKILL: c_int = 9;
const POLLIN: c_short = 0x0001;
const POLLERR: c_short = 0x0008;
const POLLHUP: c_short = 0x0010;
const F_GETFL: c_int = 3;
const F_SETFL: c_int = 4;
const O_NONBLOCK: c_int = 0o4000;

#[repr(C)]
struct PollFd {
    fd: c_int,
    events: c_short,
    revents: c_short,
}

extern "C" {
    fn setpgid(pid: c_int, pgid: c_int) -> c_int;
    fn kill(pid: c_int, sig: c_int) -> c_int;
    fn poll(fds: *mut PollFd, nfds: c_ulong, timeout: c_int) -> c_int;
    fn fcntl(fd: c_int, cmd: c_int, ...) -> c_int;
}

use crate::json_min::{parse_json, JsonValue};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum RepoTrustState {
    Trusted,
    PartialTrust,
    Untrusted,
}

impl RepoTrustState {
    pub fn as_str(&self) -> &'static str {
        match self {
            Self::Trusted => "Trusted",
            Self::PartialTrust => "PartialTrust",
            Self::Untrusted => "Untrusted",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RepoInfoEntry {
    pub id: String,
    pub name: String,
    pub enabled: bool,
    pub pkg_gpgcheck: bool,
    pub repo_gpgcheck: bool,
    pub gpg_keys: Vec<String>,
    pub missing_key_files: Vec<String>,
    pub repo_file_path: String,
    pub available_pkgs: u64,
    pub trust_state: RepoTrustState,
    pub trust_detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UpdatePackageEntry {
    pub name: String,
    pub arch: String,
    pub installed_version: String,
    pub available_version: String,
    pub repository: String,
    pub is_security: bool,
    pub advisory_id: String,
    pub severity: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct HistoryEntry {
    pub id: u64,
    pub command_line: String,
    pub start_time: u64,
    pub end_time: u64,
    pub status: String,
    pub altered_count: u64,
    pub actions: Vec<String>,
    pub interrupted: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct GpgKeyEntry {
    pub nevra: String,
    pub summary: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RpmSignatureResult {
    pub state: String,
    pub valid: bool,
    pub missing_key: bool,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DnfTelemetry {
    pub dnf5_available: bool,
    pub dnf5_version: String,
    pub libdnf5_version: String,
    pub status_state: String,
    pub status_message: String,
    pub metadata_error: String,
    pub repos: Vec<RepoInfoEntry>,
    pub updates: Vec<UpdatePackageEntry>,
    pub history: Vec<HistoryEntry>,
    pub gpg_keys: Vec<GpgKeyEntry>,
    pub interrupted_transactions: usize,
    pub pending_offline_staged: bool,
}

pub fn parse_dnf5_version_output(raw: &str) -> (String, String) {
    let mut dnf_ver = String::new();
    let mut lib_ver = String::new();
    for line in raw.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("dnf5 version ") {
            dnf_ver = rest.trim().to_string();
        } else if let Some(rest) = trimmed.strip_prefix("libdnf5 version ") {
            lib_ver = rest.trim().to_string();
        }
    }
    (dnf_ver, lib_ver)
}

pub fn evaluate_repo_trust(
    pkg_gpgcheck: bool,
    repo_gpgcheck: bool,
    gpg_keys: &[String],
    missing_key_files: &[String],
) -> (RepoTrustState, String) {
    if !pkg_gpgcheck {
        return (
            RepoTrustState::Untrusted,
            "Package GPG signature check disabled (pkg_gpgcheck=0)".to_string(),
        );
    }
    if gpg_keys.is_empty() {
        return (
            RepoTrustState::Untrusted,
            "No OpenPGP signing key configured (gpgkey empty)".to_string(),
        );
    }
    if !missing_key_files.is_empty() {
        return (
            RepoTrustState::Untrusted,
            format!(
                "Missing local OpenPGP key file(s): {}",
                missing_key_files.join(", ")
            ),
        );
    }
    if repo_gpgcheck {
        (
            RepoTrustState::Trusted,
            "Package and repository metadata GPG verification enabled".to_string(),
        )
    } else {
        (
            RepoTrustState::PartialTrust,
            "Package GPG verification enabled (repo_gpgcheck=0; metadata fetched over HTTPS/metalink)"
                .to_string(),
        )
    }
}

pub fn parse_repo_info_json(raw: &str) -> Option<Vec<RepoInfoEntry>> {
    let root = parse_json(raw)?;
    let arr = root.as_array()?;
    let mut out = Vec::with_capacity(arr.len());

    for item in arr {
        let Some(obj) = item.as_object() else {
            continue;
        };
        let id = obj
            .get("id")
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_string();
        if id.is_empty() {
            continue;
        }
        let name = obj
            .get("name")
            .and_then(JsonValue::as_str)
            .unwrap_or(id.as_str())
            .to_string();
        let enabled = obj
            .get("is_enabled")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false);
        let pkg_gpgcheck = obj
            .get("pkg_gpgcheck")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false);
        let repo_gpgcheck = obj
            .get("repo_gpgcheck")
            .and_then(JsonValue::as_bool)
            .unwrap_or(false);
        let gpg_keys: Vec<String> = obj
            .get("gpg_key")
            .and_then(JsonValue::as_array)
            .map(|karr| {
                karr.iter()
                    .filter_map(JsonValue::as_str)
                    .map(str::to_string)
                    .collect()
            })
            .unwrap_or_default();
        let missing_key_files: Vec<String> = gpg_keys
            .iter()
            .filter_map(|url| url.strip_prefix("file://"))
            .filter(|p| !Path::new(p).exists())
            .map(str::to_string)
            .collect();
        let repo_file_path = obj
            .get("repo_file_path")
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_string();
        let available_pkgs = obj
            .get("available_pkgs")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0);

        let (trust_state, trust_detail) =
            evaluate_repo_trust(pkg_gpgcheck, repo_gpgcheck, &gpg_keys, &missing_key_files);

        out.push(RepoInfoEntry {
            id,
            name,
            enabled,
            pkg_gpgcheck,
            repo_gpgcheck,
            gpg_keys,
            missing_key_files,
            repo_file_path,
            available_pkgs,
            trust_state,
            trust_detail,
        });
    }
    Some(out)
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SecurityAdvisoryRef {
    pub advisory_id: String,
    pub severity: String,
}

fn severity_rank(sev: &str) -> u8 {
    match sev.to_ascii_lowercase().as_str() {
        "critical" => 4,
        "important" => 3,
        "moderate" => 2,
        "low" => 1,
        _ => 0,
    }
}

pub fn parse_advisories_json(raw: &str) -> HashMap<String, SecurityAdvisoryRef> {
    let mut map: HashMap<String, SecurityAdvisoryRef> = HashMap::new();
    let Some(root) = parse_json(raw) else {
        return map;
    };
    let arr = if let Some(a) = root.as_array() {
        a
    } else if let Some(a) = root.get("advisories").and_then(JsonValue::as_array) {
        a
    } else {
        return map;
    };

    for adv in arr {
        let adv_type = adv
            .get("type")
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_ascii_lowercase();
        if adv_type != "security" {
            continue;
        }
        let adv_id = adv
            .get("name")
            .or_else(|| adv.get("advisoryid"))
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_string();
        let severity = adv
            .get("severity")
            .and_then(JsonValue::as_str)
            .filter(|s| !s.trim().is_empty())
            .unwrap_or("Unspecified")
            .to_string();

        if let Some(colls) = adv.get("collections").and_then(JsonValue::as_array) {
            for col in colls {
                if let Some(pkgs) = col.get("packages").and_then(JsonValue::as_array) {
                    for pkg in pkgs {
                        if let Some(name) = pkg.get("name").and_then(JsonValue::as_str) {
                            let replace = map
                                .get(name)
                                .map(|prev| {
                                    severity_rank(&severity) > severity_rank(&prev.severity)
                                })
                                .unwrap_or(true);
                            if replace {
                                map.insert(
                                    name.to_string(),
                                    SecurityAdvisoryRef {
                                        advisory_id: adv_id.clone(),
                                        severity: severity.clone(),
                                    },
                                );
                            }
                        }
                    }
                }
            }
        }
    }
    map
}

pub fn parse_installed_rpm_versions(raw: &str) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for line in raw.lines() {
        let mut parts = line.split('\t');
        let Some(name) = parts.next() else { continue };
        let Some(evr) = parts.next() else { continue };
        if !name.trim().is_empty() && !evr.trim().is_empty() {
            map.insert(name.trim().to_string(), evr.trim().to_string());
        }
    }
    map
}

pub fn parse_upgrades_json(
    raw: &str,
    installed: &HashMap<String, String>,
    sec_advisories: &HashMap<String, SecurityAdvisoryRef>,
) -> Option<Vec<UpdatePackageEntry>> {
    let trimmed = raw.trim();
    if trimmed.is_empty() || trimmed == "{}" {
        return Some(Vec::new());
    }
    let root = parse_json(trimmed)?;
    let arr = if let Some(a) = root.as_array() {
        a
    } else if let Some(a) = root
        .get("upgradable_packages")
        .or_else(|| root.get("upgrades"))
        .or_else(|| root.get("available_packages"))
        .and_then(JsonValue::as_array)
    {
        a
    } else if matches!(root, JsonValue::Object(ref o) if o.is_empty()) {
        return Some(Vec::new());
    } else {
        return None;
    };

    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        let name = item
            .get("name")
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_string();
        if name.is_empty() {
            continue;
        }
        let arch = item
            .get("arch")
            .and_then(JsonValue::as_str)
            .unwrap_or("noarch")
            .to_string();
        let available_version = item
            .get("evr")
            .and_then(JsonValue::as_str)
            .unwrap_or_default()
            .to_string();
        let repository = item
            .get("repository")
            .or_else(|| item.get("from_repo"))
            .or_else(|| item.get("repoid"))
            .and_then(JsonValue::as_str)
            .unwrap_or("unknown")
            .to_string();
        let installed_version = item
            .get("installed_evr")
            .and_then(JsonValue::as_str)
            .map(str::to_string)
            .or_else(|| installed.get(&name).cloned())
            .unwrap_or_else(|| "Not installed".to_string());
        let adv = sec_advisories.get(&name);

        out.push(UpdatePackageEntry {
            name,
            arch,
            installed_version,
            available_version,
            repository,
            is_security: adv.is_some(),
            advisory_id: adv.map(|a| a.advisory_id.clone()).unwrap_or_default(),
            severity: adv.map(|a| a.severity.clone()).unwrap_or_default(),
        });
    }
    Some(out)
}

pub fn parse_history_json(raw: &str) -> Option<Vec<HistoryEntry>> {
    let root = parse_json(raw.trim())?;
    let arr = root.as_array()?;
    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        let id = item.get("id").and_then(JsonValue::as_u64).unwrap_or(0);
        if id == 0 {
            continue;
        }
        let command_line = item
            .get("command_line")
            .and_then(JsonValue::as_str)
            .unwrap_or("")
            .chars()
            .take(160)
            .collect();
        let start_time = item
            .get("start_time")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0);
        let end_time = item
            .get("end_time")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0);
        let status = item
            .get("status")
            .and_then(JsonValue::as_str)
            .unwrap_or("Unknown")
            .to_string();
        let altered_count = item
            .get("altered_count")
            .and_then(JsonValue::as_u64)
            .unwrap_or(0);
        let actions: Vec<String> = item
            .get("actions")
            .and_then(JsonValue::as_array)
            .map(|a| {
                a.iter()
                    .filter_map(JsonValue::as_str)
                    .map(str::to_string)
                    .collect()
            })
            .unwrap_or_default();
        let interrupted = !status.eq_ignore_ascii_case("Ok") || end_time == 0;

        out.push(HistoryEntry {
            id,
            command_line,
            start_time,
            end_time,
            status,
            altered_count,
            actions,
            interrupted,
        });
    }
    Some(out)
}

pub fn parse_gpg_keys_output(raw: &str) -> Vec<GpgKeyEntry> {
    raw.lines()
        .filter_map(|line| {
            let (nevra, summary) = line.split_once('\t')?;
            let nevra_t = nevra.trim();
            if nevra_t.is_empty() {
                return None;
            }
            Some(GpgKeyEntry {
                nevra: nevra_t.to_string(),
                summary: summary.trim().to_string(),
            })
        })
        .collect()
}

pub fn parse_rpm_signature_output(success: bool, stdout: &str, stderr: &str) -> RpmSignatureResult {
    let combined = format!("{} {}", stdout.trim(), stderr.trim())
        .trim()
        .to_string();

    // Parse status strictly AFTER the last `": "` separator on stdout lines so
    // an adversarial filename like `/tmp/signatures ok.rpm` or `/tmp/libbad.rpm`
    // cannot spoof verification results or trigger false negatives.
    let status_segment = stdout
        .lines()
        .next()
        .and_then(|l| l.rsplit_once(": "))
        .map(|(_, s)| s.trim())
        .unwrap_or(stdout.trim());
    let status_lower = status_segment.to_ascii_lowercase();
    let err_lower = stderr.trim().to_ascii_lowercase();

    if status_lower.contains("nokey") || err_lower.contains("nokey") {
        return RpmSignatureResult {
            state: "MissingKey".to_string(),
            valid: false,
            missing_key: true,
            detail: combined,
        };
    }
    if !success
        || status_lower.contains("not ok")
        || status_lower.contains("bad")
        || err_lower.contains("error:")
    {
        return RpmSignatureResult {
            state: "InvalidSignature".to_string(),
            valid: false,
            missing_key: false,
            detail: if combined.is_empty() {
                "RPM signature check failed".to_string()
            } else {
                combined
            },
        };
    }
    // `rpmkeys -K` prints `digests signatures OK` when signed with a trusted key;
    // `digests OK` WITHOUT `signatures` indicates an unsigned RPM!
    let words: Vec<&str> = status_lower.split_whitespace().collect();
    let has_digests = words.contains(&"digests");
    let has_signatures = words.contains(&"signatures");
    let ends_ok = words.last() == Some(&"ok");
    if has_digests && has_signatures && ends_ok {
        RpmSignatureResult {
            state: "Verified".to_string(),
            valid: true,
            missing_key: false,
            detail: combined,
        }
    } else if has_digests && !has_signatures && ends_ok {
        RpmSignatureResult {
            state: "Unsigned".to_string(),
            valid: false,
            missing_key: false,
            detail: format!(
                "Package has checksum digests only without RPM GPG signature: {combined}"
            ),
        }
    } else {
        RpmSignatureResult {
            state: "Unknown".to_string(),
            valid: false,
            missing_key: false,
            detail: combined,
        }
    }
}

pub fn verify_rpm_file(rpm_path: &str) -> RpmSignatureResult {
    verify_rpm_file_with_dirs(
        rpm_path,
        crate::safe_cmd::TRUSTED_BIN_DIRS,
        Duration::from_secs(4),
    )
}

pub fn verify_rpm_file_with_dirs(
    rpm_path: &str,
    bin_dirs: &[&str],
    timeout: Duration,
) -> RpmSignatureResult {
    let p = Path::new(rpm_path);
    if !p.is_absolute()
        || !rpm_path.ends_with(".rpm")
        || rpm_path.contains("..")
        || rpm_path.chars().any(char::is_control)
    {
        return RpmSignatureResult {
            state: "InvalidPath".to_string(),
            valid: false,
            missing_key: false,
            detail: "Refusing invalid RPM package path".to_string(),
        };
    }

    // Refuse symlinks at leaf or parent components to prevent TOCTOU/traversal redirection.
    let Ok(sym_meta) = fs::symlink_metadata(p) else {
        return RpmSignatureResult {
            state: "Unavailable".to_string(),
            valid: false,
            missing_key: false,
            detail: "RPM file does not exist or is unreadable".to_string(),
        };
    };
    if sym_meta.file_type().is_symlink() || !sym_meta.file_type().is_file() {
        return RpmSignatureResult {
            state: "InvalidPath".to_string(),
            valid: false,
            missing_key: false,
            detail: "Refusing symbolic link or non-regular RPM file path".to_string(),
        };
    }
    let Ok(canon) = fs::canonicalize(p) else {
        return RpmSignatureResult {
            state: "InvalidPath".to_string(),
            valid: false,
            missing_key: false,
            detail: "Unable to resolve canonical RPM package path".to_string(),
        };
    };
    if canon != p {
        return RpmSignatureResult {
            state: "InvalidPath".to_string(),
            valid: false,
            missing_key: false,
            detail: "Refusing non-canonical or symlink-redirected RPM path".to_string(),
        };
    }
    let canon_str = canon.to_string_lossy();
    if !crate::safe_cmd::is_safe_path_argument(&canon_str) {
        return RpmSignatureResult {
            state: "InvalidPath".to_string(),
            valid: false,
            missing_key: false,
            detail: "Refusing unsafe RPM filename".to_string(),
        };
    }

    let run_rpm_tool = |bin_name: &str| -> Result<Output, io::Error> {
        let mut cmd = crate::safe_cmd::trusted_command_in_dirs(bin_name, bin_dirs)
            .map_err(|e| io::Error::new(io::ErrorKind::NotFound, e))?;
        cmd.arg("-K").arg("--").arg(&canon);
        run_command_with_timeout(cmd, timeout)
    };

    let out = match run_rpm_tool("rpmkeys") {
        Ok(o) => Ok(o),
        Err(e) if e.kind() == io::ErrorKind::NotFound => run_rpm_tool("rpm"),
        Err(e) => Err(e),
    };

    match out {
        Ok(o) => parse_rpm_signature_output(
            o.status.success(),
            &String::from_utf8_lossy(&o.stdout),
            &String::from_utf8_lossy(&o.stderr),
        ),
        Err(e) if e.kind() == io::ErrorKind::TimedOut => RpmSignatureResult {
            state: "TimedOut".to_string(),
            valid: false,
            missing_key: false,
            detail: "RPM signature verification timed out".to_string(),
        },
        Err(e) => RpmSignatureResult {
            state: "Unavailable".to_string(),
            valid: false,
            missing_key: false,
            detail: format!("rpmkeys/rpm unavailable: {e}"),
        },
    }
}

fn read_bounded_pipe_cancellable<R: Read + AsRawFd>(
    pipe: Option<R>,
    max_bytes: usize,
    cancel: Arc<AtomicBool>,
) -> Vec<u8> {
    let Some(mut reader) = pipe else {
        return Vec::new();
    };
    let fd = reader.as_raw_fd();
    let flags = unsafe { fcntl(fd, F_GETFL, 0) };
    if flags >= 0 {
        unsafe {
            let _ = fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        }
    }

    let mut buf = Vec::new();
    let mut chunk = [0u8; 8192];
    loop {
        if cancel.load(Ordering::Acquire) {
            break;
        }
        let mut pfd = PollFd {
            fd,
            events: POLLIN,
            revents: 0,
        };
        let rc = unsafe { poll(&mut pfd, 1, 25) };
        if rc < 0 {
            let err = io::Error::last_os_error();
            if err.kind() == io::ErrorKind::Interrupted {
                continue;
            }
            break;
        }
        if rc == 0 {
            continue;
        }
        if (pfd.revents & POLLIN) != 0 {
            loop {
                match reader.read(&mut chunk) {
                    Ok(0) => return buf,
                    Ok(n) => {
                        if buf.len() < max_bytes {
                            let take_n = n.min(max_bytes - buf.len());
                            buf.extend_from_slice(&chunk[..take_n]);
                        }
                    }
                    Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                    Err(e) if e.kind() == io::ErrorKind::WouldBlock => break,
                    Err(_) => return buf,
                }
            }
        }
        if (pfd.revents & (POLLHUP | POLLERR)) != 0 {
            // Drain any final bytes before EOF after hangup.
            loop {
                match reader.read(&mut chunk) {
                    Ok(0) => return buf,
                    Ok(n) => {
                        if buf.len() < max_bytes {
                            let take_n = n.min(max_bytes - buf.len());
                            buf.extend_from_slice(&chunk[..take_n]);
                        }
                    }
                    Err(e) if e.kind() == io::ErrorKind::Interrupted => continue,
                    Err(_) => return buf,
                }
            }
        }
    }
    buf
}

fn terminate_process_group_and_reap(child: &mut Child) {
    if let Ok(pgid) = c_int::try_from(child.id()) {
        if pgid > 1 {
            unsafe {
                let _ = kill(-pgid, SIGKILL);
            }
        }
    }
    let _ = child.kill();
    let _ = child.wait();
}

pub fn run_command_with_timeout(mut cmd: Command, timeout: Duration) -> Result<Output, io::Error> {
    cmd.stdout(Stdio::piped()).stderr(Stdio::piped());
    unsafe {
        cmd.pre_exec(|| {
            // Isolate child and descendants into their own process group (pgid == child PID)
            // so timeout cleanup can SIGKILL the entire tree without affecting nova-updaterd.
            if setpgid(0, 0) != 0 {
                return Err(io::Error::last_os_error());
            }
            Ok(())
        });
    }
    let mut child = cmd.spawn()?;
    let out_pipe = child.stdout.take();
    let err_pipe = child.stderr.take();
    let cancel = Arc::new(AtomicBool::new(false));
    let out_cancel = Arc::clone(&cancel);
    let err_cancel = Arc::clone(&cancel);
    let out_handle = std::thread::spawn(move || {
        read_bounded_pipe_cancellable(out_pipe, 4 * 1024 * 1024, out_cancel)
    });
    let err_handle = std::thread::spawn(move || {
        read_bounded_pipe_cancellable(err_pipe, 1024 * 1024, err_cancel)
    });

    let deadline = Instant::now() + timeout;
    loop {
        match child.try_wait() {
            Ok(Some(status)) => {
                while !(out_handle.is_finished() && err_handle.is_finished())
                    && Instant::now() < deadline
                {
                    std::thread::sleep(Duration::from_millis(5));
                }
                if !(out_handle.is_finished() && err_handle.is_finished()) {
                    cancel.store(true, Ordering::Release);
                }
                let stdout = out_handle.join().unwrap_or_default();
                let stderr = err_handle.join().unwrap_or_default();
                return Ok(Output {
                    status,
                    stdout,
                    stderr,
                });
            }
            Ok(None) => {
                if Instant::now() >= deadline {
                    terminate_process_group_and_reap(&mut child);
                    cancel.store(true, Ordering::Release);
                    let _ = out_handle.join();
                    let _ = err_handle.join();
                    return Err(io::Error::new(
                        io::ErrorKind::TimedOut,
                        "Subprocess timed out",
                    ));
                }
                std::thread::sleep(Duration::from_millis(20));
            }
            Err(e) => {
                terminate_process_group_and_reap(&mut child);
                cancel.store(true, Ordering::Release);
                let _ = out_handle.join();
                let _ = err_handle.join();
                return Err(e);
            }
        }
    }
}

fn run_dnf5_readonly_in_dirs(
    args: &[&str],
    bin_dirs: &[&str],
    timeout: Duration,
) -> Result<Output, io::Error> {
    let mut cmd = crate::safe_cmd::trusted_command_in_dirs("dnf5", bin_dirs)
        .map_err(|e| io::Error::new(io::ErrorKind::NotFound, e))?;
    cmd.args(args);
    // Use an unprivileged writable XDG_STATE_HOME only when user state path is read-only.
    let home_state = env::var_os("XDG_STATE_HOME")
        .map(std::path::PathBuf::from)
        .or_else(|| env::var_os("HOME").map(|h| Path::new(&h).join(".local/state")));
    let need_temp_state = home_state
        .as_ref()
        .map(|p| fs::create_dir_all(p).is_err())
        .unwrap_or(true);
    if need_temp_state {
        let runtime_fallback = env::var_os("XDG_RUNTIME_DIR")
            .map(std::path::PathBuf::from)
            .unwrap_or_else(env::temp_dir)
            .join("nova-updater-dnf-state");
        let _ = fs::create_dir_all(&runtime_fallback);
        cmd.env("XDG_STATE_HOME", runtime_fallback);
    }
    run_command_with_timeout(cmd, timeout)
}

pub fn collect_dnf_telemetry() -> DnfTelemetry {
    collect_dnf_telemetry_with_dirs(crate::safe_cmd::TRUSTED_BIN_DIRS, Duration::from_secs(4))
}

pub fn collect_dnf_telemetry_with_dirs(bin_dirs: &[&str], timeout: Duration) -> DnfTelemetry {
    let ver_out = run_dnf5_readonly_in_dirs(&["--version"], bin_dirs, timeout);
    let (dnf5_available, dnf5_version, libdnf5_version) = match ver_out {
        Ok(o) if o.status.success() => {
            let (d, l) = parse_dnf5_version_output(&String::from_utf8_lossy(&o.stdout));
            (true, d, l)
        }
        Ok(o) => {
            return DnfTelemetry {
                dnf5_available: false,
                dnf5_version: String::new(),
                libdnf5_version: String::new(),
                status_state: "Unavailable".to_string(),
                status_message: format!(
                    "dnf5 exited abnormally: {}",
                    String::from_utf8_lossy(&o.stderr).trim()
                ),
                metadata_error: String::from_utf8_lossy(&o.stderr).trim().to_string(),
                repos: Vec::new(),
                updates: Vec::new(),
                history: Vec::new(),
                gpg_keys: Vec::new(),
                interrupted_transactions: 0,
                pending_offline_staged: false,
            };
        }
        Err(e) => {
            return DnfTelemetry {
                dnf5_available: false,
                dnf5_version: String::new(),
                libdnf5_version: String::new(),
                status_state: "Unavailable".to_string(),
                status_message: format!("dnf5 unavailable: {e}"),
                metadata_error: e.to_string(),
                repos: Vec::new(),
                updates: Vec::new(),
                history: Vec::new(),
                gpg_keys: Vec::new(),
                interrupted_transactions: 0,
                pending_offline_staged: false,
            };
        }
    };

    // 1. Repository trust configuration (enabled + disabled repos; always verified unconditionally)
    let mut dnf5_locked_or_timed_out = false;
    let mut repos = match run_dnf5_readonly_in_dirs(
        &["-C", "-q", "repo", "info", "--all", "--json"],
        bin_dirs,
        timeout,
    ) {
        Ok(o) if o.status.success() => {
            parse_repo_info_json(&String::from_utf8_lossy(&o.stdout)).unwrap_or_default()
        }
        Err(e) if e.kind() == io::ErrorKind::TimedOut => {
            dnf5_locked_or_timed_out = true;
            Vec::new()
        }
        _ => Vec::new(),
    };
    if repos.is_empty() && !dnf5_locked_or_timed_out {
        // Fallback to --enabled if disabled repo metadata wasn't cached
        match run_dnf5_readonly_in_dirs(
            &["-C", "-q", "repo", "info", "--enabled", "--json"],
            bin_dirs,
            timeout,
        ) {
            Ok(o) if o.status.success() => {
                repos =
                    parse_repo_info_json(&String::from_utf8_lossy(&o.stdout)).unwrap_or_default();
            }
            Err(e) if e.kind() == io::ErrorKind::TimedOut => {
                dnf5_locked_or_timed_out = true;
            }
            _ => {}
        }
    }

    // 2. Imported OpenPGP public trust keys
    let gpg_keys = crate::safe_cmd::trusted_command_in_dirs("rpm", bin_dirs)
        .ok()
        .and_then(|mut c| {
            c.args([
                "-qa",
                "gpg-pubkey",
                "--qf",
                "%{NAME}-%{VERSION}-%{RELEASE}\t%{SUMMARY}\n",
            ]);
            run_command_with_timeout(c, timeout).ok()
        })
        .filter(|o| o.status.success())
        .map(|o| parse_gpg_keys_output(&String::from_utf8_lossy(&o.stdout)))
        .unwrap_or_default();

    // 3. Cached upgrade check first; only query advisories & installed versions when updates exist
    let (updates, metadata_error, status_state, status_message) = if dnf5_locked_or_timed_out {
        (
            Vec::new(),
            "DNF5 repository query timed out (repository lock held or slow metadata)".to_string(),
            "MetadataUnavailable".to_string(),
            "DNF5 read-only assessment timed out while repository lock was held".to_string(),
        )
    } else {
        match run_dnf5_readonly_in_dirs(&["-C", "-q", "check-upgrade", "--json"], bin_dirs, timeout)
        {
            Ok(o) if matches!(o.status.code(), Some(0) | Some(100)) => {
                let raw_upg = String::from_utf8_lossy(&o.stdout);
                let empty_installed = HashMap::new();
                let empty_adv = HashMap::new();
                let Some(preliminary) = parse_upgrades_json(&raw_upg, &empty_installed, &empty_adv)
                else {
                    return DnfTelemetry {
                        dnf5_available,
                        dnf5_version,
                        libdnf5_version,
                        status_state: "Error".to_string(),
                        status_message: "DNF5 check-upgrade returned malformed JSON output"
                            .to_string(),
                        metadata_error: "Malformed check-upgrade JSON".to_string(),
                        repos,
                        updates: Vec::new(),
                        history: Vec::new(),
                        gpg_keys,
                        interrupted_transactions: 0,
                        pending_offline_staged: false,
                    };
                };

                let parsed = if preliminary.is_empty() {
                    preliminary
                } else {
                    let installed_map = if preliminary.len() <= 120 {
                        let pkg_names: Vec<&str> = preliminary
                            .iter()
                            .map(|u| u.name.as_str())
                            .filter(|n| !n.is_empty() && !n.starts_with('-'))
                            .collect();
                        crate::safe_cmd::trusted_command_in_dirs("rpm", bin_dirs)
                            .ok()
                            .and_then(|mut c| {
                                c.args(["-q", "--qf", "%{NAME}\t%{EVR}\n", "--"])
                                    .args(&pkg_names);
                                run_command_with_timeout(c, timeout).ok()
                            })
                            .map(|out| {
                                parse_installed_rpm_versions(&String::from_utf8_lossy(&out.stdout))
                            })
                            .unwrap_or_default()
                    } else {
                        crate::safe_cmd::trusted_command_in_dirs("rpm", bin_dirs)
                            .ok()
                            .and_then(|mut c| {
                                c.args(["-qa", "--qf", "%{NAME}\t%{EVR}\n"]);
                                run_command_with_timeout(c, timeout).ok()
                            })
                            .filter(|out| out.status.success())
                            .map(|out| {
                                parse_installed_rpm_versions(&String::from_utf8_lossy(&out.stdout))
                            })
                            .unwrap_or_default()
                    };

                    let sec_advisories = match run_dnf5_readonly_in_dirs(
                        &["-C", "-q", "advisory", "list", "--updates", "--json"],
                        bin_dirs,
                        timeout,
                    ) {
                        Ok(adv_out) if adv_out.status.success() => {
                            parse_advisories_json(&String::from_utf8_lossy(&adv_out.stdout))
                        }
                        _ => HashMap::new(),
                    };

                    parse_upgrades_json(&raw_upg, &installed_map, &sec_advisories)
                        .unwrap_or(preliminary)
                };

                let st = if parsed.is_empty() {
                    "UpToDate".to_string()
                } else {
                    "UpdatesAvailable".to_string()
                };
                let sec_cnt = parsed.iter().filter(|u| u.is_security).count();
                let msg = if parsed.is_empty() {
                    "System packages match cached DNF5 repository metadata".to_string()
                } else {
                    format!(
                        "{} update(s) available ({} security advisory)",
                        parsed.len(),
                        sec_cnt
                    )
                };
                (parsed, String::new(), st, msg)
            }
            Ok(o) => {
                let err = String::from_utf8_lossy(&o.stderr).trim().to_string();
                (
                    Vec::new(),
                    err.clone(),
                    "MetadataUnavailable".to_string(),
                    if err.is_empty() {
                        "Cached repository metadata unavailable offline".to_string()
                    } else {
                        err
                    },
                )
            }
            Err(e) if e.kind() == io::ErrorKind::TimedOut => {
                dnf5_locked_or_timed_out = true;
                (
                    Vec::new(),
                    "DNF5 check-upgrade timed out (repository lock held or slow metadata)"
                        .to_string(),
                    "MetadataUnavailable".to_string(),
                    "DNF5 check-upgrade timed out while repository lock was held".to_string(),
                )
            }
            Err(e) => (
                Vec::new(),
                e.to_string(),
                "Error".to_string(),
                format!("Failed to execute dnf5 check-upgrade: {e}"),
            ),
        }
    };

    // 4. Transaction history & interrupted-transaction scan
    let history = if dnf5_locked_or_timed_out {
        Vec::new()
    } else {
        match run_dnf5_readonly_in_dirs(
            &["-q", "history", "list", "--reverse", "--json"],
            bin_dirs,
            timeout,
        ) {
            Ok(o) if o.status.success() => {
                parse_history_json(&String::from_utf8_lossy(&o.stdout)).unwrap_or_default()
            }
            _ => Vec::new(),
        }
    };
    let interrupted_transactions = history.iter().filter(|h| h.interrupted).count();

    // Check dnf5 offline staged transaction state marker without modifying system
    let pending_offline_staged = Path::new("/var/lib/dnf/offline/transaction_state").exists()
        || Path::new("/system-update").exists();

    let _unused: BTreeMap<String, String> = BTreeMap::new();

    DnfTelemetry {
        dnf5_available,
        dnf5_version,
        libdnf5_version,
        status_state,
        status_message,
        metadata_error,
        repos,
        updates,
        history,
        gpg_keys,
        interrupted_transactions,
        pending_offline_staged,
    }
}
