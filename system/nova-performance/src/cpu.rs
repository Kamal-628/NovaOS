use std::fs;
use std::path::Path;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CpuTimes {
    pub label: String,
    pub active: u64,
    pub total: u64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CoreTelemetry {
    pub id: usize,
    pub utilization_pct: f64,
    pub freq_mhz: Option<u32>,
    pub governor: Option<String>,
    pub epp: Option<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct ThermalSensor {
    pub name: String,
    pub temp_celsius: f64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PowerStatus {
    Available(String),
    PermissionDenied(String),
    Unavailable(String),
}

#[derive(Debug, Clone, PartialEq)]
pub struct CpuTelemetry {
    pub model: String,
    pub logical_cores: usize,
    pub overall_pct: f64,
    pub cores: Vec<CoreTelemetry>,
    pub thermals: Vec<ThermalSensor>,
    pub power_status: PowerStatus,
    pub load_avg: String,
    pub uptime_secs: u64,
}

pub fn parse_proc_stat(content: &str) -> Vec<CpuTimes> {
    let mut out = Vec::new();
    for line in content.lines() {
        let mut parts = line.split_whitespace();
        let Some(label) = parts.next() else {
            continue;
        };
        if !label.starts_with("cpu") {
            continue;
        }
        let nums: Vec<u64> = parts.filter_map(|p| p.parse::<u64>().ok()).collect();
        if nums.len() < 4 {
            continue;
        }
        let idle = nums[3] + nums.get(4).copied().unwrap_or(0);
        let total: u64 = nums.iter().sum();
        let active = total.saturating_sub(idle);
        out.push(CpuTimes {
            label: label.to_string(),
            active,
            total,
        });
    }
    out
}

pub fn compute_utilization_pct(prev: &CpuTimes, curr: &CpuTimes) -> f64 {
    let dt = curr.total.saturating_sub(prev.total);
    if dt == 0 {
        return 0.0;
    }
    let da = curr.active.saturating_sub(prev.active);
    ((da as f64 / dt as f64) * 100.0).clamp(0.0, 100.0)
}

pub fn parse_cpuinfo_model(content: &str) -> String {
    for line in content.lines() {
        if let Some(rest) = line.strip_prefix("model name") {
            if let Some((_, val)) = rest.split_once(':') {
                let trimmed = val.trim();
                if !trimmed.is_empty() {
                    return trimmed.to_string();
                }
            }
        }
    }
    "Unknown Processor".to_string()
}

pub fn discover_thermal_sensors_in(thermal_root: &Path, hwmon_root: &Path) -> Vec<ThermalSensor> {
    let mut sensors = Vec::new();

    if let Ok(entries) = fs::read_dir(hwmon_root) {
        let mut paths: Vec<_> = entries.filter_map(Result::ok).map(|e| e.path()).collect();
        paths.sort();
        for dir in paths {
            let chip_name = fs::read_to_string(dir.join("name"))
                .map(|s| s.trim().to_string())
                .unwrap_or_default();
            if chip_name.is_empty() {
                continue;
            }
            for idx in 1..=16 {
                let input_path = dir.join(format!("temp{idx}_input"));
                let Ok(raw_temp) = fs::read_to_string(&input_path) else {
                    continue;
                };
                let Ok(millic) = raw_temp.trim().parse::<i64>() else {
                    continue;
                };
                if millic <= 0 || millic > 125_000 {
                    continue;
                }
                let label = fs::read_to_string(dir.join(format!("temp{idx}_label")))
                    .map(|s| s.trim().to_string())
                    .unwrap_or_else(|_| format!("{chip_name} #{idx}"));
                sensors.push(ThermalSensor {
                    name: format!("{chip_name} ({label})"),
                    temp_celsius: millic as f64 / 1000.0,
                });
            }
        }
    }

    if sensors.is_empty() {
        if let Ok(entries) = fs::read_dir(thermal_root) {
            let mut paths: Vec<_> = entries.filter_map(Result::ok).map(|e| e.path()).collect();
            paths.sort();
            for dir in paths {
                let Ok(kind) = fs::read_to_string(dir.join("type")) else {
                    continue;
                };
                let Ok(raw_temp) = fs::read_to_string(dir.join("temp")) else {
                    continue;
                };
                let Ok(millic) = raw_temp.trim().parse::<i64>() else {
                    continue;
                };
                if millic <= 0 || millic > 125_000 {
                    continue;
                }
                sensors.push(ThermalSensor {
                    name: kind.trim().to_string(),
                    temp_celsius: millic as f64 / 1000.0,
                });
            }
        }
    }

    sensors
}

pub fn probe_rapl_power_status(
    rapl_energy_path: &Path,
    prev_energy_uj: Option<u64>,
    elapsed_secs: f64,
) -> (PowerStatus, Option<u64>) {
    if !rapl_energy_path.exists() {
        return (
            PowerStatus::Unavailable("Hardware RAPL power counter not exposed".to_string()),
            None,
        );
    }
    match fs::read_to_string(rapl_energy_path) {
        Ok(raw) => match raw.trim().parse::<u64>() {
            Ok(curr) => {
                if let Some(prev) = prev_energy_uj {
                    if elapsed_secs > 0.05 && curr >= prev {
                        let watts = ((curr - prev) as f64 / 1_000_000.0) / elapsed_secs;
                        return (
                            PowerStatus::Available(format!("{watts:.1} W (RAPL package)")),
                            Some(curr),
                        );
                    }
                }
                (
                    PowerStatus::Available("RAPL active (sampling power delta...)".to_string()),
                    Some(curr),
                )
            }
            Err(_) => (
                PowerStatus::Unavailable("Invalid RAPL energy counter format".to_string()),
                None,
            ),
        },
        Err(err) if err.kind() == std::io::ErrorKind::PermissionDenied => (
            PowerStatus::PermissionDenied(
                "Intel RAPL power telemetry requires root/privileged read access (kernel CVE-2020-8694 policy)"
                    .to_string(),
            ),
            None,
        ),
        Err(err) => (
            PowerStatus::Unavailable(format!("RAPL counter unavailable: {err}")),
            None,
        ),
    }
}

pub fn collect_cpu_telemetry(
    prev_stat: Option<&[CpuTimes]>,
    prev_energy_uj: Option<u64>,
    elapsed_secs: f64,
) -> (CpuTelemetry, Vec<CpuTimes>, Option<u64>) {
    let stat_raw = fs::read_to_string("/proc/stat").unwrap_or_default();
    let curr_stat = parse_proc_stat(&stat_raw);

    let overall_pct = match (prev_stat, curr_stat.first()) {
        (Some(prev_list), Some(curr_tot)) => prev_list
            .iter()
            .find(|p| p.label == "cpu")
            .map(|p| compute_utilization_pct(p, curr_tot))
            .unwrap_or(0.0),
        _ => 0.0,
    };

    let mut cores = Vec::new();
    for t in curr_stat.iter().filter(|t| t.label != "cpu") {
        let Ok(id) = t.label.trim_start_matches("cpu").parse::<usize>() else {
            continue;
        };
        let util = prev_stat
            .and_then(|plist| plist.iter().find(|p| p.label == t.label))
            .map(|p| compute_utilization_pct(p, t))
            .unwrap_or(0.0);

        let base = format!("/sys/devices/system/cpu/cpu{id}/cpufreq");
        let freq_mhz = fs::read_to_string(format!("{base}/scaling_cur_freq"))
            .ok()
            .and_then(|s| s.trim().parse::<u64>().ok())
            .map(|khz| (khz / 1000) as u32);
        let governor = fs::read_to_string(format!("{base}/scaling_governor"))
            .ok()
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty());
        let epp = fs::read_to_string(format!("{base}/energy_performance_preference"))
            .ok()
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty());

        cores.push(CoreTelemetry {
            id,
            utilization_pct: util,
            freq_mhz,
            governor,
            epp,
        });
    }

    let model = fs::read_to_string("/proc/cpuinfo")
        .map(|s| parse_cpuinfo_model(&s))
        .unwrap_or_else(|_| "Unknown Processor".to_string());

    let thermals = discover_thermal_sensors_in(
        Path::new("/sys/class/thermal"),
        Path::new("/sys/class/hwmon"),
    );

    let (power_status, next_energy) = probe_rapl_power_status(
        Path::new("/sys/class/powercap/intel-rapl:0/energy_uj"),
        prev_energy_uj,
        elapsed_secs,
    );

    let load_avg = fs::read_to_string("/proc/loadavg")
        .map(|s| s.split_whitespace().take(3).collect::<Vec<_>>().join("  "))
        .unwrap_or_else(|_| "Unavailable".to_string());

    let uptime_secs = fs::read_to_string("/proc/uptime")
        .ok()
        .and_then(|s| s.split_whitespace().next()?.parse::<f64>().ok())
        .map(|v| v as u64)
        .unwrap_or(0);

    let telemetry = CpuTelemetry {
        model,
        logical_cores: cores.len(),
        overall_pct,
        cores,
        thermals,
        power_status,
        load_avg,
        uptime_secs,
    };

    (telemetry, curr_stat, next_energy)
}
