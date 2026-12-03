use crate::safe_cmd::{resolve_trusted_binary, trusted_command};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PerformanceProfile {
    Balanced,
    Performance,
    PowerSaver,
    Custom,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ProfileBackendState {
    pub active_service: String,
    pub daemon_running: bool,
    pub conflict_warning: String,
    pub current_profile: String,
    pub available_profiles: Vec<String>,
    pub custom_note: String,
}

pub fn parse_profile_name(input: &str) -> Option<PerformanceProfile> {
    match input.trim().to_ascii_lowercase().as_str() {
        "balanced" => Some(PerformanceProfile::Balanced),
        "performance" => Some(PerformanceProfile::Performance),
        "power-saver" | "power saver" | "powersave" => Some(PerformanceProfile::PowerSaver),
        "custom" => Some(PerformanceProfile::Custom),
        _ => None,
    }
}

pub fn profile_display_name(p: PerformanceProfile) -> &'static str {
    match p {
        PerformanceProfile::Balanced => "Balanced",
        PerformanceProfile::Performance => "Performance",
        PerformanceProfile::PowerSaver => "Power Saver",
        PerformanceProfile::Custom => "Custom",
    }
}

pub fn map_tuned_to_nova(tuned_profile: &str) -> &'static str {
    let lower = tuned_profile.to_ascii_lowercase();
    if lower.contains("throughput")
        || lower.contains("latency-performance")
        || lower == "performance"
    {
        "Performance"
    } else if lower.contains("powersave")
        || lower.contains("battery")
        || lower.contains("power-saver")
    {
        "Power Saver"
    } else if lower.contains("balanced") {
        "Balanced"
    } else {
        "Custom"
    }
}

pub fn map_nova_to_ppd(p: PerformanceProfile) -> Option<&'static str> {
    match p {
        PerformanceProfile::Balanced => Some("balanced"),
        PerformanceProfile::Performance => Some("performance"),
        PerformanceProfile::PowerSaver => Some("power-saver"),
        PerformanceProfile::Custom => None,
    }
}

pub fn map_nova_to_tuned(p: PerformanceProfile) -> Option<&'static str> {
    match p {
        PerformanceProfile::Balanced => Some("balanced"),
        PerformanceProfile::Performance => Some("throughput-performance"),
        PerformanceProfile::PowerSaver => Some("powersave"),
        PerformanceProfile::Custom => None,
    }
}

pub fn detect_profile_backend(
    ppd_active: bool,
    ppd_current: Option<&str>,
    tuned_installed: bool,
    tuned_running: bool,
    tuned_current: Option<&str>,
) -> ProfileBackendState {
    let available = vec![
        "Balanced".to_string(),
        "Performance".to_string(),
        "Power Saver".to_string(),
        "Custom".to_string(),
    ];

    let custom_note = "Custom enforces safe guardrails: arbitrary CPU frequency writes and thermal limit overrides are disabled; read-only inspection or vendor daemon profiles apply."
        .to_string();

    if ppd_active && tuned_running {
        return ProfileBackendState {
            active_service: "power-profiles-daemon (tuned conflict detected)".to_string(),
            daemon_running: true,
            conflict_warning:
                "Both power-profiles-daemon and tuned appear active; deferring writes unless resolved to prevent governor conflicts."
                    .to_string(),
            current_profile: ppd_current
                .map(map_tuned_to_nova)
                .unwrap_or("Balanced")
                .to_string(),
            available_profiles: available,
            custom_note,
        };
    }

    if ppd_active {
        return ProfileBackendState {
            active_service: "power-profiles-daemon / tuned-ppd".to_string(),
            daemon_running: true,
            conflict_warning: String::new(),
            current_profile: ppd_current
                .map(map_tuned_to_nova)
                .unwrap_or("Balanced")
                .to_string(),
            available_profiles: available,
            custom_note,
        };
    }

    if tuned_running {
        return ProfileBackendState {
            active_service: "tuned".to_string(),
            daemon_running: true,
            conflict_warning: String::new(),
            current_profile: tuned_current
                .map(map_tuned_to_nova)
                .unwrap_or("Balanced")
                .to_string(),
            available_profiles: available,
            custom_note,
        };
    }

    if tuned_installed {
        return ProfileBackendState {
            active_service: "tuned (installed, daemon inactive)".to_string(),
            daemon_running: false,
            conflict_warning: "Power daemon unavailable on system D-Bus; displaying configured preset without forcing sysfs writes."
                .to_string(),
            current_profile: tuned_current
                .map(map_tuned_to_nova)
                .unwrap_or("Balanced")
                .to_string(),
            available_profiles: available,
            custom_note,
        };
    }

    ProfileBackendState {
        active_service: "Unavailable (no power-profiles-daemon or tuned active)".to_string(),
        daemon_running: false,
        conflict_warning:
            "No supported Linux power profile daemon found; profile switching disabled.".to_string(),
        current_profile: "Balanced".to_string(),
        available_profiles: available,
        custom_note,
    }
}

pub fn probe_live_profile_state() -> ProfileBackendState {
    let tuned_installed = resolve_trusted_binary("tuned-adm").is_some();

    let tuned_out = if tuned_installed {
        trusted_command("tuned-adm")
            .ok()
            .and_then(|mut c| c.arg("active").output().ok())
    } else {
        None
    };

    let (tuned_running, tuned_current) = match tuned_out {
        Some(ref out) if out.status.success() => {
            let txt = String::from_utf8_lossy(&out.stdout);
            let prof = txt
                .lines()
                .find_map(|l| l.split_once(':').map(|(_, v)| v.trim().to_string()));
            (true, prof)
        }
        Some(ref out) => {
            let txt = String::from_utf8_lossy(&out.stdout);
            let preset = txt.lines().find_map(|l| {
                l.strip_prefix("Preset profile:")
                    .map(|v| v.trim().to_string())
            });
            (false, preset)
        }
        None => (false, None),
    };

    detect_profile_backend(
        false,
        None,
        tuned_installed,
        tuned_running,
        tuned_current.as_deref(),
    )
}

pub fn apply_profile(target: &str) -> Result<String, String> {
    let Some(profile) = parse_profile_name(target) else {
        return Err(format!(
            "Invalid or unsupported performance profile: '{target}'"
        ));
    };

    if profile == PerformanceProfile::Custom {
        return Err(
            "Custom CPU frequency and thermal limit overrides are unsupported by safety policy; choose Balanced, Performance, or Power Saver."
                .to_string(),
        );
    }

    let state = probe_live_profile_state();
    if !state.conflict_warning.is_empty() && !state.daemon_running {
        return Err(state.conflict_warning);
    }

    let Some(tuned_prof) = map_nova_to_tuned(profile) else {
        return Err("Unsupported profile mapping".to_string());
    };

    let output = trusted_command("tuned-adm")?
        .args(["profile", tuned_prof])
        .output()
        .map_err(|e| format!("Failed to invoke tuned-adm: {e}"))?;

    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
        return Err(if stderr.is_empty() {
            "Power profile change rejected by system policy or inactive daemon".to_string()
        } else {
            stderr
        });
    }

    Ok(format!(
        "Switched performance profile to {} ({tuned_prof})",
        profile_display_name(profile)
    ))
}
