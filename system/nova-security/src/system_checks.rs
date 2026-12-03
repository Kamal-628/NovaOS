use crate::states::CheckState;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FirewallCliTelemetry {
    pub state: CheckState,
    pub available: bool,
    pub running: bool,
    pub default_zone: String,
    pub active_zones: Vec<String>,
    pub interfaces: Vec<String>,
    pub allowed_services: Vec<String>,
    pub allowed_ports: Vec<String>,
    pub status_detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UpdatesTelemetry {
    pub state: CheckState,
    pub summary: String,
    pub source: String,
    pub security_update_count: Option<usize>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SandboxTelemetry {
    pub flatpak_state: CheckState,
    pub flatpak_summary: String,
    pub flatpak_app_count: usize,
    pub bwrap_state: CheckState,
    pub bwrap_summary: String,
    pub firejail_state: CheckState,
    pub firejail_summary: String,
    pub selinux_confinement_note: String,
}

pub fn is_valid_firewall_zone_name(zone: &str) -> bool {
    !zone.is_empty()
        && !zone.starts_with('-')
        && zone.len() <= 64
        && zone
            .chars()
            .all(|c| c.is_ascii_alphanumeric() || matches!(c, '_' | '-' | '.'))
}

pub fn parse_firewalld_active_zones(raw: &str) -> (Vec<String>, Vec<String>) {
    let mut zones = Vec::new();
    let mut interfaces = Vec::new();
    let mut current_zone = String::new();

    for line in raw.lines() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        if !line.starts_with(' ') && !line.starts_with('\t') {
            current_zone = trimmed.to_string();
            if is_valid_firewall_zone_name(&current_zone) {
                zones.push(current_zone.clone());
            } else {
                current_zone.clear();
            }
        } else if !current_zone.is_empty() {
            if let Some(ifaces) = trimmed.strip_prefix("interfaces:") {
                for iface in ifaces.split_whitespace() {
                    interfaces.push(format!("{iface} ({current_zone})"));
                }
            }
        }
    }
    (zones, interfaces)
}

pub fn parse_firewall_list_all(raw: &str) -> (Vec<String>, Vec<String>) {
    let mut services = Vec::new();
    let mut ports = Vec::new();
    for line in raw.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("services:") {
            services = rest.split_whitespace().map(str::to_string).collect();
        } else if let Some(rest) = trimmed.strip_prefix("ports:") {
            ports = rest.split_whitespace().map(str::to_string).collect();
        }
    }
    (services, ports)
}

pub fn classify_firewall_cmd_state(
    success: bool,
    stdout: &str,
    stderr: &str,
) -> (CheckState, bool, String) {
    let out_trim = stdout.trim();
    let err_trim = stderr.trim();
    if success && out_trim.eq_ignore_ascii_case("running") {
        return (CheckState::Enabled, true, "firewalld running".to_string());
    }
    let combined = format!("{out_trim} {err_trim}").to_ascii_lowercase();
    if combined.contains("not running") || combined.contains("not_running") {
        return (
            CheckState::Disabled,
            false,
            if err_trim.is_empty() {
                "firewalld stopped (not running)".to_string()
            } else {
                err_trim.to_string()
            },
        );
    }
    (
        CheckState::Unavailable,
        false,
        if err_trim.is_empty() {
            "firewalld state unavailable".to_string()
        } else {
            err_trim.to_string()
        },
    )
}

pub fn probe_firewall_cli() -> FirewallCliTelemetry {
    let state_out = crate::safe_cmd::trusted_command("firewall-cmd")
        .and_then(|mut c| c.arg("--state").output().map_err(|e| e.to_string()));
    match state_out {
        Ok(out) => {
            let stdout = String::from_utf8_lossy(&out.stdout);
            let stderr = String::from_utf8_lossy(&out.stderr);
            let (st, running, detail) =
                classify_firewall_cmd_state(out.status.success(), &stdout, &stderr);
            if !running {
                return FirewallCliTelemetry {
                    state: st,
                    available: st == CheckState::Disabled,
                    running: false,
                    default_zone: String::new(),
                    active_zones: Vec::new(),
                    interfaces: Vec::new(),
                    allowed_services: Vec::new(),
                    allowed_ports: Vec::new(),
                    status_detail: detail,
                };
            }

            let default_zone = crate::safe_cmd::trusted_command("firewall-cmd")
                .ok()
                .and_then(|mut c| c.arg("--get-default-zone").output().ok())
                .filter(|o| o.status.success())
                .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
                .filter(|z| is_valid_firewall_zone_name(z))
                .unwrap_or_default();

            let active_raw = crate::safe_cmd::trusted_command("firewall-cmd")
                .ok()
                .and_then(|mut c| c.arg("--get-active-zones").output().ok())
                .filter(|o| o.status.success())
                .map(|o| String::from_utf8_lossy(&o.stdout).to_string())
                .unwrap_or_default();
            let (active_zones, interfaces) = parse_firewalld_active_zones(&active_raw);

            let inspect_zone = if !default_zone.is_empty() {
                default_zone.as_str()
            } else {
                active_zones.first().map(String::as_str).unwrap_or("public")
            };
            let list_raw = if is_valid_firewall_zone_name(inspect_zone) {
                crate::safe_cmd::trusted_command("firewall-cmd")
                    .ok()
                    .and_then(|mut c| {
                        c.args([format!("--zone={inspect_zone}"), "--list-all".to_string()])
                            .output()
                            .ok()
                    })
                    .filter(|o| o.status.success())
                    .map(|o| String::from_utf8_lossy(&o.stdout).to_string())
                    .unwrap_or_default()
            } else {
                String::new()
            };
            let (allowed_services, allowed_ports) = parse_firewall_list_all(&list_raw);

            FirewallCliTelemetry {
                state: CheckState::Enabled,
                available: true,
                running: true,
                default_zone,
                active_zones,
                interfaces,
                allowed_services,
                allowed_ports,
                status_detail: detail,
            }
        }
        Err(e) => FirewallCliTelemetry {
            state: CheckState::Unavailable,
            available: false,
            running: false,
            default_zone: String::new(),
            active_zones: Vec::new(),
            interfaces: Vec::new(),
            allowed_services: Vec::new(),
            allowed_ports: Vec::new(),
            status_detail: format!("firewall-cmd unavailable: {e}"),
        },
    }
}

pub fn probe_security_updates() -> UpdatesTelemetry {
    let dnf_res = crate::safe_cmd::trusted_command("dnf5")
        .map_err(|e| std::io::Error::new(std::io::ErrorKind::NotFound, e))
        .and_then(|mut c| c.args(["-C", "-q", "check-upgrade"]).output());
    match dnf_res {
        Ok(out) if out.status.code() == Some(0) => UpdatesTelemetry {
            state: CheckState::Enabled,
            summary: "No pending updates found in cached DNF5 metadata".to_string(),
            source: "dnf5 -C check-upgrade".to_string(),
            security_update_count: Some(0),
        },
        Ok(out) if out.status.code() == Some(100) => {
            let lines = String::from_utf8_lossy(&out.stdout)
                .lines()
                .filter(|l| !l.trim().is_empty())
                .count();
            UpdatesTelemetry {
                state: CheckState::Warning,
                summary: format!("{lines} cached package upgrade(s) pending review"),
                source: "dnf5 -C check-upgrade".to_string(),
                security_update_count: Some(lines),
            }
        }
        Ok(out) => {
            let err = String::from_utf8_lossy(&out.stderr).trim().to_string();
            UpdatesTelemetry {
                state: CheckState::Unavailable,
                summary: if err.is_empty() {
                    "Cached DNF5 metadata unavailable offline".to_string()
                } else {
                    format!("DNF5 cached metadata unavailable: {err}")
                },
                source: "dnf5 -C check-upgrade".to_string(),
                security_update_count: None,
            }
        }
        Err(e) => UpdatesTelemetry {
            state: CheckState::Unavailable,
            summary: format!("dnf5 unavailable: {e}"),
            source: "dnf5".to_string(),
            security_update_count: None,
        },
    }
}

fn find_trusted_executable(bin: &str) -> Option<String> {
    crate::safe_cmd::resolve_trusted_binary(bin).map(|p| p.to_string_lossy().to_string())
}

pub fn evaluate_sandbox_tools_status(
    flatpak_ver: Option<&str>,
    flatpak_app_count: usize,
    bwrap_ver: Option<&str>,
    firejail_path: Option<&str>,
    selinux_state: CheckState,
) -> SandboxTelemetry {
    let (flatpak_state, flatpak_summary) = match flatpak_ver {
        Some(ver) if ver.to_ascii_lowercase().contains("flatpak") => {
            if flatpak_app_count > 0 {
                (
                    CheckState::Enabled,
                    format!(
                        "{ver} installed ({flatpak_app_count} Flatpak app(s) isolated; native host apps remain outside Flatpak)"
                    ),
                )
            } else {
                (
                    CheckState::Enabled,
                    format!(
                        "{ver} runtime ready (0 Flatpak apps installed; host RPM binaries are not sandboxed by Flatpak)"
                    ),
                )
            }
        }
        _ => (
            CheckState::Unavailable,
            "Flatpak runtime unavailable".to_string(),
        ),
    };

    let (bwrap_state, bwrap_summary) = match bwrap_ver {
        Some(ver) if ver.to_ascii_lowercase().contains("bubblewrap") => (
            CheckState::Enabled,
            format!("{ver} runtime available (namespace confinement only applies to launched sandboxed tools)"),
        ),
        _ => (
            CheckState::Unavailable,
            "Bubblewrap (bwrap) unavailable".to_string(),
        ),
    };

    let (firejail_state, firejail_summary) = match firejail_path {
        Some(path) if !path.trim().is_empty() => {
            (CheckState::Enabled, format!("Firejail available ({path})"))
        }
        _ => (
            CheckState::Unavailable,
            "Firejail not installed (Nova OS uses Flatpak + Bubblewrap + SELinux)".to_string(),
        ),
    };

    let selinux_confinement_note = match selinux_state {
        CheckState::Enabled => {
            "SELinux Enforcing: confined system domains enforced; arbitrary host binaries are NOT sandboxed unless run under Flatpak/bwrap."
        }
        CheckState::Warning => {
            "SELinux Permissive: MAC confinement is not enforced."
        }
        _ => {
            "SELinux confinement inactive; runtime tools do not sandbox unconfined host binaries automatically."
        }
    }
    .to_string();

    SandboxTelemetry {
        flatpak_state,
        flatpak_summary,
        flatpak_app_count,
        bwrap_state,
        bwrap_summary,
        firejail_state,
        firejail_summary,
        selinux_confinement_note,
    }
}

pub fn probe_sandbox_tools(selinux_state: CheckState) -> SandboxTelemetry {
    let flatpak_ver = crate::safe_cmd::trusted_command("flatpak")
        .ok()
        .and_then(|mut c| c.arg("--version").output().ok())
        .filter(|o| o.status.success())
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string());

    let flatpak_app_count = if flatpak_ver.is_some() {
        crate::safe_cmd::trusted_command("flatpak")
            .ok()
            .and_then(|mut c| {
                c.args(["list", "--app", "--columns=application"])
                    .output()
                    .ok()
            })
            .filter(|o| o.status.success())
            .map(|o| {
                String::from_utf8_lossy(&o.stdout)
                    .lines()
                    .filter(|l| !l.trim().is_empty())
                    .count()
            })
            .unwrap_or(0)
    } else {
        0
    };

    let bwrap_ver = crate::safe_cmd::trusted_command("bwrap")
        .ok()
        .and_then(|mut c| c.arg("--version").output().ok())
        .filter(|o| o.status.success())
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string());

    let firejail_path = find_trusted_executable("firejail").filter(|_| {
        crate::safe_cmd::trusted_command("firejail")
            .ok()
            .and_then(|mut c| c.arg("--version").output().ok())
            .map(|o| o.status.success())
            .unwrap_or(false)
    });

    evaluate_sandbox_tools_status(
        flatpak_ver.as_deref(),
        flatpak_app_count,
        bwrap_ver.as_deref(),
        firejail_path.as_deref(),
        selinux_state,
    )
}
