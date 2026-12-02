use std::fs;
use std::path::Path;

#[derive(Debug, Clone, PartialEq)]
pub struct ZramTelemetry {
    pub present: bool,
    pub device_name: String,
    pub disksize_bytes: u64,
    pub orig_data_bytes: u64,
    pub compr_data_bytes: u64,
    pub mem_used_bytes: u64,
    pub algorithm: String,
    pub compression_ratio: f64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct MemoryPressure {
    pub available: bool,
    pub some_avg10: f64,
    pub some_avg60: f64,
    pub full_avg10: f64,
    pub level: String,
    pub explanation: String,
    pub recommendation: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct MemoryTelemetry {
    pub total_kib: u64,
    pub available_kib: u64,
    pub used_kib: u64,
    pub cached_kib: u64,
    pub buffers_kib: u64,
    pub swap_total_kib: u64,
    pub swap_free_kib: u64,
    pub swap_used_kib: u64,
    pub zram: ZramTelemetry,
    pub pressure: MemoryPressure,
}

pub fn parse_proc_meminfo(content: &str) -> (u64, u64, u64, u64, u64, u64) {
    let mut total = 0u64;
    let mut free = 0u64;
    let mut avail = 0u64;
    let mut buffers = 0u64;
    let mut cached = 0u64;
    let mut swap_total = 0u64;
    let mut swap_free = 0u64;

    for line in content.lines() {
        let Some((key, rest)) = line.split_once(':') else {
            continue;
        };
        let val = rest
            .split_whitespace()
            .next()
            .and_then(|v| v.parse::<u64>().ok())
            .unwrap_or(0);
        match key {
            "MemTotal" => total = val,
            "MemFree" => free = val,
            "MemAvailable" => avail = val,
            "Buffers" => buffers = val,
            "Cached" => cached = val,
            "SwapTotal" => swap_total = val,
            "SwapFree" => swap_free = val,
            _ => {}
        }
    }

    if avail == 0 {
        avail = free.saturating_add(buffers).saturating_add(cached);
    }
    (total, avail, buffers, cached, swap_total, swap_free)
}

pub fn parse_psi_memory(content: &str) -> MemoryPressure {
    let mut some10 = 0.0;
    let mut some60 = 0.0;
    let mut full10 = 0.0;
    let mut found = false;

    for line in content.lines() {
        let is_some = line.starts_with("some ");
        let is_full = line.starts_with("full ");
        if !is_some && !is_full {
            continue;
        }
        found = true;
        for token in line.split_whitespace().skip(1) {
            if let Some(v) = token.strip_prefix("avg10=") {
                let parsed = v.parse::<f64>().unwrap_or(0.0);
                if is_some {
                    some10 = parsed;
                } else {
                    full10 = parsed;
                }
            } else if let Some(v) = token.strip_prefix("avg60=") {
                if is_some {
                    some60 = v.parse::<f64>().unwrap_or(0.0);
                }
            }
        }
    }

    if !found {
        return MemoryPressure {
            available: false,
            some_avg10: 0.0,
            some_avg60: 0.0,
            full_avg10: 0.0,
            level: "Unavailable".to_string(),
            explanation: "Linux PSI (/proc/pressure/memory) not enabled on this kernel".to_string(),
            recommendation: "Monitor total available RAM and swap growth directly.".to_string(),
        };
    }

    let (level, explanation, recommendation) = if full10 >= 10.0 || some10 >= 30.0 {
        (
            "Critical",
            "Tasks are frequently stalled waiting on page reclaim or swap I/O.",
            "Close memory-intensive applications (e.g. idle browser tabs or builds) before memory thrashing degrades responsiveness.",
        )
    } else if full10 >= 2.0 || some10 >= 10.0 {
        (
            "Elevated",
            "Kernel reclaim is active; some threads experience short memory allocation delays.",
            "Consider closing unused apps if pressure remains elevated.",
        )
    } else {
        (
            "Low",
            "Memory allocations succeed promptly with minimal reclaim contention.",
            "No action needed.",
        )
    };

    MemoryPressure {
        available: true,
        some_avg10: some10,
        some_avg60: some60,
        full_avg10: full10,
        level: level.to_string(),
        explanation: explanation.to_string(),
        recommendation: recommendation.to_string(),
    }
}

pub fn parse_zram_dir(zram_dir: &Path) -> ZramTelemetry {
    if !zram_dir.exists() {
        return ZramTelemetry {
            present: false,
            device_name: "None".to_string(),
            disksize_bytes: 0,
            orig_data_bytes: 0,
            compr_data_bytes: 0,
            mem_used_bytes: 0,
            algorithm: "Unavailable".to_string(),
            compression_ratio: 0.0,
        };
    }

    let disksize_bytes = fs::read_to_string(zram_dir.join("disksize"))
        .ok()
        .and_then(|s| s.trim().parse::<u64>().ok())
        .unwrap_or(0);

    let alg_raw = fs::read_to_string(zram_dir.join("comp_algorithm")).unwrap_or_default();
    let algorithm = alg_raw
        .split_whitespace()
        .find(|tok| tok.starts_with('[') && tok.ends_with(']'))
        .map(|tok| tok.trim_matches(|c| c == '[' || c == ']').to_string())
        .unwrap_or_else(|| alg_raw.trim().to_string());

    let mm_raw = fs::read_to_string(zram_dir.join("mm_stat")).unwrap_or_default();
    let nums: Vec<u64> = mm_raw
        .split_whitespace()
        .filter_map(|t| t.parse::<u64>().ok())
        .collect();
    let orig_data_bytes = nums.first().copied().unwrap_or(0);
    let compr_data_bytes = nums.get(1).copied().unwrap_or(0);
    let mem_used_bytes = nums.get(2).copied().unwrap_or(0);
    let ratio = if compr_data_bytes > 0 {
        orig_data_bytes as f64 / compr_data_bytes as f64
    } else {
        0.0
    };

    ZramTelemetry {
        present: disksize_bytes > 0,
        device_name: zram_dir
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("zram0")
            .to_string(),
        disksize_bytes,
        orig_data_bytes,
        compr_data_bytes,
        mem_used_bytes,
        algorithm,
        compression_ratio: ratio,
    }
}

pub fn collect_memory_telemetry() -> MemoryTelemetry {
    let meminfo = fs::read_to_string("/proc/meminfo").unwrap_or_default();
    let (total_kib, available_kib, buffers_kib, cached_kib, swap_total_kib, swap_free_kib) =
        parse_proc_meminfo(&meminfo);

    let used_kib = total_kib.saturating_sub(available_kib);
    let swap_used_kib = swap_total_kib.saturating_sub(swap_free_kib);

    let zram = parse_zram_dir(Path::new("/sys/block/zram0"));
    let pressure = fs::read_to_string("/proc/pressure/memory")
        .map(|s| parse_psi_memory(&s))
        .unwrap_or_else(|_| parse_psi_memory(""));

    MemoryTelemetry {
        total_kib,
        available_kib,
        used_kib,
        cached_kib,
        buffers_kib,
        swap_total_kib,
        swap_free_kib,
        swap_used_kib,
        zram,
        pressure,
    }
}
