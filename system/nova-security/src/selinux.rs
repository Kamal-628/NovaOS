use std::fs;
use std::path::Path;

use crate::states::CheckState;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SelinuxTelemetry {
    pub state: CheckState,
    pub mode: String,
    pub loaded_policy: String,
    pub source: String,
    pub avc_state: CheckState,
    pub avc_summary: String,
    pub recent_avc_denials: Vec<String>,
    pub explanation: String,
}

pub fn parse_getenforce_output(raw: &str) -> Option<(CheckState, &'static str)> {
    match raw.trim().to_ascii_lowercase().as_str() {
        "enforcing" => Some((CheckState::Enabled, "Enforcing")),
        "permissive" => Some((CheckState::Warning, "Permissive")),
        "disabled" => Some((CheckState::Disabled, "Disabled")),
        _ => None,
    }
}

pub fn parse_sestatus_output(raw: &str) -> Option<(CheckState, String, String)> {
    let mut status_val = String::new();
    let mut mode_val = String::new();
    let mut policy_val = String::new();

    for line in raw.lines() {
        let Some((k, v)) = line.split_once(':') else {
            continue;
        };
        let key = k.trim();
        let val = v.trim();
        match key {
            "SELinux status" => status_val = val.to_string(),
            "Current mode" => mode_val = val.to_string(),
            "Loaded policy name" => policy_val = val.to_string(),
            _ => {}
        }
    }

    if status_val.is_empty() {
        return None;
    }

    if status_val.eq_ignore_ascii_case("disabled") {
        return Some((
            CheckState::Disabled,
            "Disabled".to_string(),
            "None".to_string(),
        ));
    }

    let (state, mode) = match mode_val.to_ascii_lowercase().as_str() {
        "enforcing" => (CheckState::Enabled, "Enforcing".to_string()),
        "permissive" => (CheckState::Warning, "Permissive".to_string()),
        "" => (CheckState::Warning, status_val),
        _ => (CheckState::Warning, mode_val),
    };
    let policy = if policy_val.is_empty() {
        "Unknown".to_string()
    } else {
        policy_val
    };
    Some((state, mode, policy))
}

pub fn parse_avc_denials(raw: &str) -> Vec<String> {
    raw.lines()
        .filter_map(|line| {
            let trimmed = line.trim();
            if trimmed.is_empty() {
                return None;
            }
            let lower = trimmed.to_ascii_lowercase();
            // Require genuine audit AVC denial markers rather than bare "AVC" noise or "avc: granted".
            let has_avc_marker = lower.contains("type=avc") || lower.contains("avc:");
            let has_denied = lower.contains("denied");
            let has_structure = lower.contains("msg=audit(") || trimmed.contains('{');
            if has_avc_marker && has_denied && has_structure {
                let capped: String = trimmed.chars().take(512).collect();
                Some(capped)
            } else {
                None
            }
        })
        .take(8)
        .collect()
}

pub fn parse_ausearch_failure(exit_code: Option<i32>, stderr: &str) -> (CheckState, String) {
    let trimmed = stderr.trim();
    let lower = trimmed.to_ascii_lowercase();
    if lower.contains("permission") || lower.contains("must be root") || lower.contains("eacces") {
        return (
            CheckState::PermissionDenied,
            format!("Audit query requires elevated privileges: {trimmed}"),
        );
    }
    if exit_code == Some(1) && (lower.contains("no matches") || trimmed.is_empty()) {
        return (
            CheckState::Enabled,
            "No recent AVC denials found".to_string(),
        );
    }
    (
        CheckState::Unavailable,
        if trimmed.is_empty() {
            "ausearch failed without diagnostic output".to_string()
        } else {
            format!("ausearch unavailable: {trimmed}")
        },
    )
}

pub fn collect_selinux_telemetry() -> SelinuxTelemetry {
    let enforce_path = Path::new("/sys/fs/selinux/enforce");
    let sysfs_enforce = fs::read_to_string(enforce_path).ok();

    let sestatus_out = crate::safe_cmd::trusted_command("sestatus")
        .ok()
        .and_then(|mut c| c.output().ok())
        .filter(|o| o.status.success())
        .map(|o| String::from_utf8_lossy(&o.stdout).to_string());

    let getenforce_out = crate::safe_cmd::trusted_command("getenforce")
        .ok()
        .and_then(|mut c| c.output().ok())
        .filter(|o| o.status.success())
        .map(|o| String::from_utf8_lossy(&o.stdout).to_string());

    let (state, mode, loaded_policy, source, explanation) = if let Some(ref s) = sestatus_out {
        if let Some((st, md, pol)) = parse_sestatus_output(s) {
            let exp = match st {
                CheckState::Enabled => {
                    "SELinux mandatory access control is enforcing system confinement policies."
                }
                CheckState::Warning => {
                    "SELinux is Permissive: violations are logged but not enforced."
                }
                _ => "SELinux is disabled on this kernel or container environment.",
            };
            (
                st,
                md,
                pol,
                "sestatus + /sys/fs/selinux".to_string(),
                exp.to_string(),
            )
        } else {
            (
                CheckState::Unavailable,
                "Unrecognized sestatus".to_string(),
                "Unknown".to_string(),
                "sestatus".to_string(),
                "Unable to parse sestatus output.".to_string(),
            )
        }
    } else if let Some(ref g) = getenforce_out {
        if let Some((st, md)) = parse_getenforce_output(g) {
            (
                st,
                md.to_string(),
                "Unknown".to_string(),
                "getenforce".to_string(),
                format!("SELinux mode reported as {md} by getenforce."),
            )
        } else {
            (
                CheckState::Unavailable,
                "Unknown".to_string(),
                "Unknown".to_string(),
                "getenforce".to_string(),
                "Unrecognized getenforce output.".to_string(),
            )
        }
    } else if let Some(ref raw_bin) = sysfs_enforce {
        match raw_bin.trim() {
            "1" => (
                CheckState::Enabled,
                "Enforcing".to_string(),
                "Active".to_string(),
                "/sys/fs/selinux/enforce".to_string(),
                "SELinux enforcing flag is 1.".to_string(),
            ),
            "0" => (
                CheckState::Warning,
                "Permissive".to_string(),
                "Active".to_string(),
                "/sys/fs/selinux/enforce".to_string(),
                "SELinux enforcing flag is 0 (permissive).".to_string(),
            ),
            _ => (
                CheckState::Unavailable,
                "Unknown".to_string(),
                "Unknown".to_string(),
                "/sys/fs/selinux/enforce".to_string(),
                "Unexpected /sys/fs/selinux/enforce value.".to_string(),
            ),
        }
    } else {
        (
            CheckState::Unavailable,
            "Unavailable".to_string(),
            "Unavailable".to_string(),
            "sestatus / getenforce".to_string(),
            "SELinux userspace tools are unavailable in this environment.".to_string(),
        )
    };

    // Inspect recent AVC denials strictly read-only, reporting permission denied honestly.
    let (avc_state, avc_summary, recent_avc_denials) =
        match fs::metadata("/var/log/audit/audit.log") {
            Ok(_) => match fs::File::open("/var/log/audit/audit.log") {
                Ok(_) => match crate::safe_cmd::trusted_command("ausearch").and_then(|mut c| {
                    c.args(["-m", "avc", "-ts", "recent"])
                        .output()
                        .map_err(|e| e.to_string())
                }) {
                    Ok(out) if out.status.success() => {
                        let denials = parse_avc_denials(&String::from_utf8_lossy(&out.stdout));
                        let summary = if denials.is_empty() {
                            "No recent AVC denials found".to_string()
                        } else {
                            format!("{} recent AVC denial event(s) logged", denials.len())
                        };
                        (
                            if denials.is_empty() {
                                CheckState::Enabled
                            } else {
                                CheckState::Warning
                            },
                            summary,
                            denials,
                        )
                    }
                    Ok(out) => {
                        let stderr = String::from_utf8_lossy(&out.stderr);
                        let (st, msg) = parse_ausearch_failure(out.status.code(), &stderr);
                        (st, msg, Vec::new())
                    }
                    Err(e) => (
                        CheckState::Unavailable,
                        format!("ausearch invocation unavailable: {e}"),
                        Vec::new(),
                    ),
                },
                Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied => (
                    CheckState::PermissionDenied,
                    "Audit log (/var/log/audit/audit.log) requires root or audit read privileges"
                        .to_string(),
                    Vec::new(),
                ),
                Err(e) => (
                    CheckState::Unavailable,
                    format!("Audit log unavailable: {e}"),
                    Vec::new(),
                ),
            },
            Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied => (
                CheckState::PermissionDenied,
                "Audit log (/var/log/audit/audit.log) requires elevated audit permissions"
                    .to_string(),
                Vec::new(),
            ),
            Err(_) => (
                CheckState::Unavailable,
                "Audit daemon log (/var/log/audit/audit.log) not present".to_string(),
                Vec::new(),
            ),
        };

    SelinuxTelemetry {
        state,
        mode,
        loaded_policy,
        source,
        avc_state,
        avc_summary,
        recent_avc_denials,
        explanation,
    }
}
