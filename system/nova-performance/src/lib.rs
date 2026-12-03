//! Real Linux hardware monitoring and safe performance profile backend for Nova OS.

pub mod cpu;
pub mod disk;
pub mod gpu;
pub mod memory;
pub mod profiles;
#[path = "../../common/safe_cmd.rs"]
pub mod safe_cmd;

use std::fmt::Write as _;

#[derive(Debug, Clone)]
pub struct PerformanceSnapshot {
    pub cpu: cpu::CpuTelemetry,
    pub memory: memory::MemoryTelemetry,
    pub disk: disk::DiskTelemetry,
    pub gpu: gpu::GpuOverview,
    pub profile: profiles::ProfileBackendState,
}

fn escape_json(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 8);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c => out.push(c),
        }
    }
    out
}

pub fn collect_snapshot(
    prev_cpu: Option<&[cpu::CpuTimes]>,
    prev_disk: Option<&[disk::DiskCounters]>,
    prev_energy_uj: Option<u64>,
    elapsed_secs: f64,
) -> (
    PerformanceSnapshot,
    Vec<cpu::CpuTimes>,
    Vec<disk::DiskCounters>,
    Option<u64>,
) {
    let (cpu_tel, next_cpu, next_energy) =
        cpu::collect_cpu_telemetry(prev_cpu, prev_energy_uj, elapsed_secs);
    let memory_tel = memory::collect_memory_telemetry();
    let (disk_tel, next_disk) = disk::collect_disk_telemetry(prev_disk, elapsed_secs);
    let gpu_tel = gpu::collect_gpu_overview();
    let profile_tel = profiles::probe_live_profile_state();

    (
        PerformanceSnapshot {
            cpu: cpu_tel,
            memory: memory_tel,
            disk: disk_tel,
            gpu: gpu_tel,
            profile: profile_tel,
        },
        next_cpu,
        next_disk,
        next_energy,
    )
}

pub fn snapshot_to_json(s: &PerformanceSnapshot) -> String {
    let mut j = String::with_capacity(4096);
    let (power_kind, power_text) = match &s.cpu.power_status {
        cpu::PowerStatus::Available(t) => ("available", t.as_str()),
        cpu::PowerStatus::PermissionDenied(t) => ("permission_denied", t.as_str()),
        cpu::PowerStatus::Unavailable(t) => ("unavailable", t.as_str()),
    };

    let _ = write!(
        j,
        "{{\"cpu\":{{\"model\":\"{}\",\"logicalCores\":{},\"overallPct\":{:.1},\"loadAvg\":\"{}\",\"uptimeSecs\":{},\"powerKind\":\"{}\",\"powerText\":\"{}\",\"cores\":[",
        escape_json(&s.cpu.model),
        s.cpu.logical_cores,
        s.cpu.overall_pct,
        escape_json(&s.cpu.load_avg),
        s.cpu.uptime_secs,
        power_kind,
        escape_json(power_text),
    );
    for (idx, c) in s.cpu.cores.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let freq_val = c
            .freq_mhz
            .map(|v| v.to_string())
            .unwrap_or_else(|| "null".into());
        let _ = write!(
            j,
            "{{\"id\":{},\"utilizationPct\":{:.1},\"freqMhz\":{},\"governor\":\"{}\",\"epp\":\"{}\"}}",
            c.id,
            c.utilization_pct,
            freq_val,
            escape_json(c.governor.as_deref().unwrap_or("")),
            escape_json(c.epp.as_deref().unwrap_or("")),
        );
    }
    j.push_str("],\"thermals\":[");
    for (idx, t) in s.cpu.thermals.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"name\":\"{}\",\"tempC\":{:.1}}}",
            escape_json(&t.name),
            t.temp_celsius
        );
    }

    let _ = write!(
        j,
        "]}},\"memory\":{{\"totalKib\":{},\"availableKib\":{},\"usedKib\":{},\"cachedKib\":{},\"buffersKib\":{},\"swapTotalKib\":{},\"swapUsedKib\":{},\"zram\":{{\"present\":{},\"device\":\"{}\",\"disksizeBytes\":{},\"origBytes\":{},\"comprBytes\":{},\"memUsedBytes\":{},\"algorithm\":\"{}\",\"ratio\":{:.2}}},\"pressure\":{{\"available\":{},\"someAvg10\":{:.2},\"someAvg60\":{:.2},\"fullAvg10\":{:.2},\"level\":\"{}\",\"explanation\":\"{}\",\"recommendation\":\"{}\"}}}},",
        s.memory.total_kib,
        s.memory.available_kib,
        s.memory.used_kib,
        s.memory.cached_kib,
        s.memory.buffers_kib,
        s.memory.swap_total_kib,
        s.memory.swap_used_kib,
        s.memory.zram.present,
        escape_json(&s.memory.zram.device_name),
        s.memory.zram.disksize_bytes,
        s.memory.zram.orig_data_bytes,
        s.memory.zram.compr_data_bytes,
        s.memory.zram.mem_used_bytes,
        escape_json(&s.memory.zram.algorithm),
        s.memory.zram.compression_ratio,
        s.memory.pressure.available,
        s.memory.pressure.some_avg10,
        s.memory.pressure.some_avg60,
        s.memory.pressure.full_avg10,
        escape_json(&s.memory.pressure.level),
        escape_json(&s.memory.pressure.explanation),
        escape_json(&s.memory.pressure.recommendation),
    );

    let _ = write!(
        j,
        "\"disk\":{{\"readKibPerSec\":{:.1},\"writeKibPerSec\":{:.1},\"rootTotalBytes\":{},\"rootUsedBytes\":{},\"devices\":[",
        s.disk.read_kib_per_sec,
        s.disk.write_kib_per_sec,
        s.disk.root_total_bytes,
        s.disk.root_used_bytes,
    );
    for (idx, d) in s.disk.devices.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(j, "\"{}\"", escape_json(d));
    }

    let _ = write!(
        j,
        "]}},\"gpu\":{{\"hybridGraphics\":{},\"offloadSupported\":{},\"offloadSummary\":\"{}\",\"nvidiaDriverPresent\":{},\"nvmlPresent\":{},\"devices\":[",
        s.gpu.hybrid_graphics,
        s.gpu.offload_supported,
        escape_json(&s.gpu.offload_summary),
        s.gpu.nvidia_driver_present,
        s.gpu.nvml_present,
    );
    for (idx, g) in s.gpu.gpus.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let opt_num_f = |v: Option<f64>| {
            v.map(|x| format!("{x:.1}"))
                .unwrap_or_else(|| "null".into())
        };
        let opt_num_u = |v: Option<u64>| v.map(|x| x.to_string()).unwrap_or_else(|| "null".into());
        let opt_num_u32 =
            |v: Option<u32>| v.map(|x| x.to_string()).unwrap_or_else(|| "null".into());
        let _ = write!(
            j,
            "{{\"card\":\"{}\",\"vendor\":\"{}\",\"driver\":\"{}\",\"model\":\"{}\",\"isVirtual\":{},\"utilizationPct\":{},\"tempC\":{},\"vramUsedMib\":{},\"vramTotalMib\":{},\"freqMhz\":{},\"maxFreqMhz\":{},\"powerWatts\":{},\"status\":\"{}\"}}",
            escape_json(&g.card),
            escape_json(&g.vendor),
            escape_json(&g.driver),
            escape_json(&g.model),
            g.is_virtual,
            opt_num_f(g.utilization_pct),
            opt_num_f(g.temp_celsius),
            opt_num_u(g.vram_used_mib),
            opt_num_u(g.vram_total_mib),
            opt_num_u32(g.freq_mhz),
            opt_num_u32(g.max_freq_mhz),
            opt_num_f(g.power_draw_watts),
            escape_json(&g.management_status),
        );
    }

    let _ = write!(
        j,
        "]}},\"profile\":{{\"activeService\":\"{}\",\"daemonRunning\":{},\"conflictWarning\":\"{}\",\"currentProfile\":\"{}\",\"customNote\":\"{}\"}}}}",
        escape_json(&s.profile.active_service),
        s.profile.daemon_running,
        escape_json(&s.profile.conflict_warning),
        escape_json(&s.profile.current_profile),
        escape_json(&s.profile.custom_note),
    );
    j
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fs;
    use std::path::PathBuf;

    fn make_temp_dir(tag: &str) -> PathBuf {
        let p = std::env::temp_dir().join(format!("nova_perf_test_{tag}_{}", std::process::id()));
        let _ = fs::remove_dir_all(&p);
        fs::create_dir_all(&p).expect("create temp dir");
        p
    }

    #[test]
    fn parses_proc_stat_and_computes_delta() {
        let s1 = "cpu  100 0 50 850 0 0 0 0 0 0\ncpu0 50 0 25 425 0 0 0 0 0 0\ncpu1 50 0 25 425 0 0 0 0 0 0\n";
        let s2 = "cpu  150 0 50 900 0 0 0 0 0 0\ncpu0 90 0 35 425 0 0 0 0 0 0\ncpu1 60 0 15 475 0 0 0 0 0 0\n";
        let t1 = cpu::parse_proc_stat(s1);
        let t2 = cpu::parse_proc_stat(s2);
        assert_eq!(t1.len(), 3);
        let overall = cpu::compute_utilization_pct(&t1[0], &t2[0]);
        assert!((overall - 50.0).abs() < 0.1);
        let core0 = cpu::compute_utilization_pct(&t1[1], &t2[1]);
        assert!((core0 - 100.0).abs() < 0.1);
    }

    #[test]
    fn parses_memory_zram_and_psi_pressure() {
        let mem = "MemTotal: 8000000 kB\nMemFree: 500000 kB\nMemAvailable: 2000000 kB\nBuffers: 100000 kB\nCached: 1400000 kB\nSwapTotal: 4000000 kB\nSwapFree: 3000000 kB\n";
        let (total, avail, buffers, cached, sw_t, sw_f) = memory::parse_proc_meminfo(mem);
        assert_eq!(total, 8_000_000);
        assert_eq!(avail, 2_000_000);
        assert_eq!(buffers, 100_000);
        assert_eq!(cached, 1_400_000);
        assert_eq!(sw_t, 4_000_000);
        assert_eq!(sw_f, 3_000_000);

        let psi_high = memory::parse_psi_memory(
            "some avg10=14.50 avg60=8.00 avg300=2.00 total=100\nfull avg10=3.10 avg60=1.20 avg300=0.40 total=50\n",
        );
        assert!(psi_high.available);
        assert_eq!(psi_high.level, "Elevated");

        let psi_missing = memory::parse_psi_memory("");
        assert!(!psi_missing.available);
        assert_eq!(psi_missing.level, "Unavailable");

        let zdir = make_temp_dir("zram");
        fs::write(zdir.join("disksize"), "4294967296\n").unwrap();
        fs::write(zdir.join("comp_algorithm"), "lzo [zstd] lz4\n").unwrap();
        fs::write(
            zdir.join("mm_stat"),
            "300000000 100000000 105000000 0 0 0 0 0 0\n",
        )
        .unwrap();
        let z = memory::parse_zram_dir(&zdir);
        assert!(z.present);
        assert_eq!(z.algorithm, "zstd");
        assert!((z.compression_ratio - 3.0).abs() < 0.01);
        let _ = fs::remove_dir_all(&zdir);
    }

    #[test]
    fn discovers_thermals_and_handles_missing_and_gpu_detection() {
        let root = make_temp_dir("hwmon");
        let h0 = root.join("hwmon0");
        fs::create_dir_all(&h0).unwrap();
        fs::write(h0.join("name"), "coretemp\n").unwrap();
        fs::write(h0.join("temp1_label"), "Package id 0\n").unwrap();
        fs::write(h0.join("temp1_input"), "54000\n").unwrap();

        let sensors = cpu::discover_thermal_sensors_in(&root.join("missing_thermal"), &root);
        assert_eq!(sensors.len(), 1);
        assert!((sensors[0].temp_celsius - 54.0).abs() < 0.1);

        let missing = cpu::discover_thermal_sensors_in(&root.join("nope1"), &root.join("nope2"));
        assert!(missing.is_empty());

        let (pwr_missing, _) = cpu::probe_rapl_power_status(&root.join("no_rapl"), None, 1.0);
        assert!(matches!(pwr_missing, cpu::PowerStatus::Unavailable(_)));

        // Verify NVIDIA CSV parsing with unavailable N/A power sensor
        let parsed =
            gpu::parse_nvidia_smi_csv("NVIDIA GeForce 940MX, 40, 12, 128, 2048, [N/A]").unwrap();
        assert_eq!(parsed.name, "NVIDIA GeForce 940MX");
        assert_eq!(parsed.temp_celsius, Some(40.0));
        assert_eq!(parsed.power_draw_watts, None);

        // Verify DRM discovery helper
        let drm = root.join("drm");
        let c0 = drm.join("card0/device");
        let c1 = drm.join("card1/device");
        fs::create_dir_all(&c0).unwrap();
        fs::create_dir_all(&c1).unwrap();
        fs::write(c0.join("vendor"), "0x8086\n").unwrap();
        fs::write(c1.join("vendor"), "0x10de\n").unwrap();
        let cards = gpu::discover_drm_cards(&drm);
        assert_eq!(cards.len(), 2);
        assert_eq!(cards[0].1, "Intel");
        assert!(!cards[0].3);
        assert_eq!(cards[1].1, "NVIDIA");
        assert!(!cards[1].3);
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn handles_hotplug_implausible_sensors_virtual_gpus_and_sector_filtering() {
        // CPU hotplug: cpu1 goes offline and cpu4 comes online between samples without misaligning labels
        let s1 = "cpu  200 0 0 800 0 0 0 0 0 0\ncpu0 50 0 0 150 0 0 0 0 0 0\ncpu1 50 0 0 150 0 0 0 0 0 0\ncpu2 50 0 0 150 0 0 0 0 0 0\n";
        let s2 = "cpu  300 0 0 900 0 0 0 0 0 0\ncpu0 100 0 0 200 0 0 0 0 0 0\ncpu2 90 0 0 210 0 0 0 0 0 0\ncpu4 10 0 0 90 0 0 0 0 0 0\n";
        let t1 = cpu::parse_proc_stat(s1);
        let t2 = cpu::parse_proc_stat(s2);
        let cpu2_prev = t1.iter().find(|c| c.label == "cpu2").unwrap();
        let cpu2_curr = t2.iter().find(|c| c.label == "cpu2").unwrap();
        assert!((cpu::compute_utilization_pct(cpu2_prev, cpu2_curr) - 40.0).abs() < 0.1);
        assert!(t1.iter().find(|c| c.label == "cpu4").is_none());

        // Implausible thermal sensors & ZRAM zero compressed denominator
        let tmp = make_temp_dir("edge");
        let hbad = tmp.join("hwmon0");
        fs::create_dir_all(&hbad).unwrap();
        fs::write(hbad.join("name"), "acpitz\n").unwrap();
        fs::write(hbad.join("temp1_input"), "0\n").unwrap();
        fs::write(hbad.join("temp2_input"), "255000\n").unwrap();
        fs::write(hbad.join("temp3_input"), "-273150\n").unwrap();
        fs::write(hbad.join("temp4_input"), "48500\n").unwrap();
        let filtered = cpu::discover_thermal_sensors_in(&tmp.join("none"), &tmp);
        assert_eq!(filtered.len(), 1);
        assert!((filtered[0].temp_celsius - 48.5).abs() < 0.1);

        let zzero = tmp.join("zram0");
        fs::create_dir_all(&zzero).unwrap();
        fs::write(zzero.join("disksize"), "1048576\n").unwrap();
        fs::write(zzero.join("comp_algorithm"), "[lz4]\n").unwrap();
        fs::write(zzero.join("mm_stat"), "0 0 0 0 0 0 0 0 0\n").unwrap();
        let zr = memory::parse_zram_dir(&zzero);
        assert_eq!(zr.compression_ratio, 0.0);

        // Disk block device partition filtering
        assert!(disk::is_whole_block_device("nvme0n1"));
        assert!(!disk::is_whole_block_device("nvme0n1p1"));
        assert!(disk::is_whole_block_device("sda"));
        assert!(!disk::is_whole_block_device("sda3"));
        assert!(!disk::is_whole_block_device("loop0"));
        assert!(!disk::is_whole_block_device("dm-0"));

        // DRM filtering skips renderD128 & tags virtual QEMU/VirtIO adapters
        let drm = tmp.join("drm_virt");
        fs::create_dir_all(drm.join("renderD128")).unwrap();
        fs::create_dir_all(drm.join("card0-DP-1")).unwrap();
        fs::create_dir_all(drm.join("card0/device")).unwrap();
        fs::write(drm.join("card0/device/vendor"), "0x1af4\n").unwrap();
        let cards = gpu::discover_drm_cards(&drm);
        assert_eq!(cards.len(), 1);
        assert!(cards[0].3);

        // NVIDIA CSV parser rejects error messages containing commas
        assert!(gpu::parse_nvidia_smi_csv("NVIDIA-SMI has failed, error, a, b, c, d").is_none());
        let _ = fs::remove_dir_all(&tmp);
    }

    #[test]
    fn checks_profile_availability_conflicts_and_invalid_requests() {
        let inactive = profiles::detect_profile_backend(false, None, false, false, None);
        assert!(!inactive.daemon_running);

        let conflict =
            profiles::detect_profile_backend(true, Some("balanced"), true, true, Some("powersave"));
        assert!(!conflict.conflict_warning.is_empty());

        let tuned_only = profiles::detect_profile_backend(
            false,
            None,
            true,
            true,
            Some("throughput-performance"),
        );
        assert_eq!(tuned_only.current_profile, "Performance");

        assert!(profiles::apply_profile("nonexistent-turbo").is_err());
        assert!(profiles::apply_profile("Custom").is_err());
    }
}
