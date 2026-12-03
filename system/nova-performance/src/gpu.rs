use std::fs;
use std::path::Path;

#[derive(Debug, Clone, PartialEq)]
pub struct GpuDevice {
    pub card: String,
    pub vendor: String,
    pub driver: String,
    pub model: String,
    pub is_virtual: bool,
    pub utilization_pct: Option<f64>,
    pub temp_celsius: Option<f64>,
    pub vram_used_mib: Option<u64>,
    pub vram_total_mib: Option<u64>,
    pub freq_mhz: Option<u32>,
    pub max_freq_mhz: Option<u32>,
    pub power_draw_watts: Option<f64>,
    pub management_status: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct GpuOverview {
    pub gpus: Vec<GpuDevice>,
    pub hybrid_graphics: bool,
    pub offload_supported: bool,
    pub offload_summary: String,
    pub nvidia_driver_present: bool,
    pub nvml_present: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NvidiaSmiRow {
    pub name: String,
    pub temp_celsius: Option<f64>,
    pub utilization_pct: Option<f64>,
    pub vram_used_mib: Option<u64>,
    pub vram_total_mib: Option<u64>,
    pub power_draw_watts: Option<f64>,
}

pub fn vendor_name(hex_id: &str) -> &'static str {
    match hex_id.trim().to_ascii_lowercase().as_str() {
        "0x8086" => "Intel",
        "0x10de" => "NVIDIA",
        "0x1002" => "AMD",
        "0x1af4" => "VirtIO",
        "0x1234" => "QEMU",
        "0x1b36" => "QXL",
        "0x15ad" => "VMware",
        "0x80ee" => "VirtualBox",
        _ => "Unknown",
    }
}

pub fn is_virtual_gpu(vendor: &str, driver: &str) -> bool {
    matches!(vendor, "VirtIO" | "QEMU" | "QXL" | "VMware" | "VirtualBox")
        || matches!(
            driver,
            "virtio_gpu"
                | "virtio-pci"
                | "bochs-drm"
                | "vmwgfx"
                | "qxl"
                | "simpledrm"
                | "vkms"
                | "vgem"
        )
}

pub fn parse_nvidia_smi_csv(csv_line: &str) -> Option<NvidiaSmiRow> {
    let cols: Vec<&str> = csv_line.split(',').map(str::trim).collect();
    if cols.len() < 6 {
        return None;
    }
    let name = cols[0];
    if name.is_empty()
        || name.contains("failed")
        || name.contains("Error")
        || name.contains("No devices")
    {
        return None;
    }
    let opt_f64 = |s: &str| s.parse::<f64>().ok();
    let opt_u64 = |s: &str| s.parse::<u64>().ok();
    let temp_celsius = opt_f64(cols[1]);
    let utilization_pct = opt_f64(cols[2]);
    let vram_used_mib = opt_u64(cols[3]);
    let vram_total_mib = opt_u64(cols[4]);
    let power_draw_watts = opt_f64(cols[5]);

    if temp_celsius.is_none()
        && utilization_pct.is_none()
        && vram_total_mib.is_none()
        && power_draw_watts.is_none()
    {
        return None;
    }

    Some(NvidiaSmiRow {
        name: name.to_string(),
        temp_celsius,
        utilization_pct,
        vram_used_mib,
        vram_total_mib,
        power_draw_watts,
    })
}

pub fn discover_drm_cards(drm_root: &Path) -> Vec<(String, String, String, bool)> {
    let mut cards = Vec::new();
    let Ok(entries) = fs::read_dir(drm_root) else {
        return cards;
    };
    let mut paths: Vec<_> = entries.filter_map(Result::ok).map(|e| e.path()).collect();
    paths.sort();

    for path in paths {
        let Some(card_name) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        // Keep only primary DRM cards (`card0`, `card1`), skipping connectors (`card0-DP-1`) and render nodes (`renderD128`).
        if !card_name.starts_with("card") || card_name.contains('-') {
            continue;
        }
        let rest = &card_name[4..];
        if rest.is_empty() || !rest.chars().all(|c| c.is_ascii_digit()) {
            continue;
        }
        let vendor_hex = fs::read_to_string(path.join("device/vendor")).unwrap_or_default();
        let vendor = vendor_name(&vendor_hex).to_string();
        let driver = fs::read_link(path.join("device/driver"))
            .ok()
            .and_then(|p| p.file_name().map(|s| s.to_string_lossy().to_string()))
            .unwrap_or_else(|| "unbound".to_string());
        let virt = is_virtual_gpu(&vendor, &driver);
        cards.push((card_name.to_string(), vendor, driver, virt));
    }
    cards
}

pub fn collect_gpu_overview() -> GpuOverview {
    let cards = discover_drm_cards(Path::new("/sys/class/drm"));
    let nvml_present = Path::new("/usr/lib64/libnvidia-ml.so.1").exists()
        || Path::new("/usr/lib/x86_64-linux-gnu/libnvidia-ml.so.1").exists();
    let nvidia_smi_out = crate::safe_cmd::trusted_command("nvidia-smi")
        .ok()
        .and_then(|mut cmd| {
            cmd.args([
                "--query-gpu=name,temperature.gpu,utilization.gpu,memory.used,memory.total,power.draw",
                "--format=csv,noheader,nounits",
            ])
            .output()
            .ok()
        })
        .filter(|o| o.status.success())
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .unwrap_or_default();
    let nvidia_rows: Vec<NvidiaSmiRow> = nvidia_smi_out
        .lines()
        .filter_map(parse_nvidia_smi_csv)
        .collect();
    let mut nvidia_idx = 0usize;

    let mut gpus = Vec::new();
    let mut has_physical_igpu = false;
    let mut has_physical_dgpu = false;
    let mut nvidia_driver_present = false;

    for (card, vendor, driver, virt) in cards {
        let base = Path::new("/sys/class/drm").join(&card);
        if virt {
            gpus.push(GpuDevice {
                card,
                vendor,
                driver,
                model: "Virtual Display Adapter".to_string(),
                is_virtual: true,
                utilization_pct: None,
                temp_celsius: None,
                vram_used_mib: None,
                vram_total_mib: None,
                freq_mhz: None,
                max_freq_mhz: None,
                power_draw_watts: None,
                management_status: "Virtual/emulated DRM device (hardware sensors unavailable)"
                    .to_string(),
            });
            continue;
        }

        match vendor.as_str() {
            "Intel" => {
                has_physical_igpu = true;
                let freq = fs::read_to_string(base.join("gt_cur_freq_mhz"))
                    .ok()
                    .and_then(|s| s.trim().parse::<u32>().ok());
                let max_freq = fs::read_to_string(base.join("gt_max_freq_mhz"))
                    .ok()
                    .and_then(|s| s.trim().parse::<u32>().ok());
                gpus.push(GpuDevice {
                    card,
                    vendor,
                    driver,
                    model: "Intel Integrated Graphics".to_string(),
                    is_virtual: false,
                    utilization_pct: None,
                    temp_celsius: None,
                    vram_used_mib: None,
                    vram_total_mib: None,
                    freq_mhz: freq,
                    max_freq_mhz: max_freq,
                    power_draw_watts: None,
                    management_status:
                        "i915 sysfs telemetry active (PMU busy % unavailable unprivileged)"
                            .to_string(),
                });
            }
            "NVIDIA" => {
                has_physical_dgpu = true;
                nvidia_driver_present = driver == "nvidia";
                if let Some(nv) = nvidia_rows.get(nvidia_idx) {
                    nvidia_idx += 1;
                    gpus.push(GpuDevice {
                        card,
                        vendor,
                        driver,
                        model: nv.name.clone(),
                        is_virtual: false,
                        utilization_pct: nv.utilization_pct,
                        temp_celsius: nv.temp_celsius,
                        vram_used_mib: nv.vram_used_mib,
                        vram_total_mib: nv.vram_total_mib,
                        freq_mhz: None,
                        max_freq_mhz: None,
                        power_draw_watts: nv.power_draw_watts,
                        management_status: if nvml_present {
                            "NVIDIA driver & NVML/nvidia-smi active".to_string()
                        } else {
                            "NVIDIA nvidia-smi active (NVML shared library absent)".to_string()
                        },
                    });
                } else {
                    gpus.push(GpuDevice {
                        card,
                        vendor,
                        driver,
                        model: "NVIDIA Discrete GPU".to_string(),
                        is_virtual: false,
                        utilization_pct: None,
                        temp_celsius: None,
                        vram_used_mib: None,
                        vram_total_mib: None,
                        freq_mhz: None,
                        max_freq_mhz: None,
                        power_draw_watts: None,
                        management_status:
                            "NVIDIA GPU detected, but driver/NVML telemetry unavailable".to_string(),
                    });
                }
            }
            "AMD" => {
                has_physical_dgpu = true;
                let dev_dir = base.join("device");
                let util = fs::read_to_string(dev_dir.join("gpu_busy_percent"))
                    .ok()
                    .and_then(|s| s.trim().parse::<f64>().ok());
                let vram_u = fs::read_to_string(dev_dir.join("mem_info_vram_used"))
                    .ok()
                    .and_then(|s| s.trim().parse::<u64>().ok())
                    .map(|b| b / (1024 * 1024));
                let vram_t = fs::read_to_string(dev_dir.join("mem_info_vram_total"))
                    .ok()
                    .and_then(|s| s.trim().parse::<u64>().ok())
                    .map(|b| b / (1024 * 1024));
                gpus.push(GpuDevice {
                    card,
                    vendor,
                    driver,
                    model: "AMD Radeon GPU".to_string(),
                    is_virtual: false,
                    utilization_pct: util,
                    temp_celsius: None,
                    vram_used_mib: vram_u,
                    vram_total_mib: vram_t,
                    freq_mhz: None,
                    max_freq_mhz: None,
                    power_draw_watts: None,
                    management_status: "amdgpu sysfs telemetry active".to_string(),
                });
            }
            _ => {
                gpus.push(GpuDevice {
                    card,
                    vendor,
                    driver,
                    model: "Graphics Device".to_string(),
                    is_virtual: false,
                    utilization_pct: None,
                    temp_celsius: None,
                    vram_used_mib: None,
                    vram_total_mib: None,
                    freq_mhz: None,
                    max_freq_mhz: None,
                    power_draw_watts: None,
                    management_status: "Unclassified DRM device".to_string(),
                });
            }
        }
    }

    let hybrid_graphics = has_physical_igpu && has_physical_dgpu;
    let switcheroo_ok = crate::safe_cmd::resolve_trusted_binary("switcherooctl").is_some();
    let offload_supported = hybrid_graphics && switcheroo_ok;
    let offload_summary = if offload_supported {
        "Hybrid graphics detected · switcherooctl PRIME offload supported (per-app launch uses switcherooctl / DRI_PRIME)"
            .to_string()
    } else if hybrid_graphics {
        "Hybrid graphics detected · switcherooctl service unavailable for UI-driven GPU selection"
            .to_string()
    } else {
        "Single or virtual GPU configuration (hybrid GPU offload not applicable)".to_string()
    };

    GpuOverview {
        gpus,
        hybrid_graphics,
        offload_supported,
        offload_summary,
        nvidia_driver_present,
        nvml_present,
    }
}
