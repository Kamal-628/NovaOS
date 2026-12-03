use std::fs;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiskCounters {
    pub name: String,
    pub read_sectors: u64,
    pub write_sectors: u64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct DiskTelemetry {
    pub read_kib_per_sec: f64,
    pub write_kib_per_sec: f64,
    pub devices: Vec<String>,
    pub root_total_bytes: u64,
    pub root_used_bytes: u64,
}

pub fn is_whole_block_device(name: &str) -> bool {
    if name.starts_with("loop")
        || name.starts_with("ram")
        || name.starts_with("sr")
        || name.starts_with("dm-")
        || name.starts_with("zram")
    {
        return false;
    }
    if name.starts_with("nvme") || name.starts_with("mmcblk") {
        return !name.contains('p')
            || name
                .rsplit_once('p')
                .map(|(prefix, _)| !prefix.chars().last().unwrap_or('a').is_ascii_digit())
                .unwrap_or(true);
    }
    // Skip sdX1, vdX2 partition names cleanly
    if name.starts_with("sd") || name.starts_with("vd") || name.starts_with("xvd") {
        return !name.chars().last().unwrap_or('a').is_ascii_digit();
    }
    false
}

pub fn parse_proc_diskstats(content: &str) -> Vec<DiskCounters> {
    let mut out = Vec::new();
    for line in content.lines() {
        let cols: Vec<&str> = line.split_whitespace().collect();
        if cols.len() < 10 {
            continue;
        }
        let name = cols[2];
        if !is_whole_block_device(name) {
            continue;
        }
        let read_sectors = cols[5].parse::<u64>().unwrap_or(0);
        let write_sectors = cols[9].parse::<u64>().unwrap_or(0);
        out.push(DiskCounters {
            name: name.to_string(),
            read_sectors,
            write_sectors,
        });
    }
    out
}

pub fn collect_disk_telemetry(
    prev: Option<&[DiskCounters]>,
    elapsed_secs: f64,
) -> (DiskTelemetry, Vec<DiskCounters>) {
    let raw = fs::read_to_string("/proc/diskstats").unwrap_or_default();
    let curr = parse_proc_diskstats(&raw);

    let mut read_kib = 0.0;
    let mut write_kib = 0.0;
    if let (Some(prev_list), true) = (prev, elapsed_secs > 0.05) {
        for c in &curr {
            if let Some(p) = prev_list.iter().find(|x| x.name == c.name) {
                let dr = c.read_sectors.saturating_sub(p.read_sectors);
                let dw = c.write_sectors.saturating_sub(p.write_sectors);
                // Linux /proc/diskstats always reports sectors in 512-byte POSIX units
                // regardless of underlying 4K physical block size.
                read_kib += (dr as f64 * 512.0) / 1024.0 / elapsed_secs;
                write_kib += (dw as f64 * 512.0) / 1024.0 / elapsed_secs;
            }
        }
    }

    let (root_total_bytes, root_used_bytes) = crate::safe_cmd::trusted_command("df")
        .ok()
        .and_then(|mut cmd| cmd.args(["-B1", "-P", "/"]).output().ok())
        .filter(|o| o.status.success())
        .and_then(|o| {
            let s = String::from_utf8_lossy(&o.stdout);
            let line = s.lines().nth(1)?;
            let cols: Vec<&str> = line.split_whitespace().collect();
            if cols.len() < 5 {
                return None;
            }
            let n = cols.len();
            Some((cols[n - 5].parse().ok()?, cols[n - 4].parse().ok()?))
        })
        .unwrap_or((0, 0));

    let devices = curr.iter().map(|d| d.name.clone()).collect();
    (
        DiskTelemetry {
            read_kib_per_sec: read_kib,
            write_kib_per_sec: write_kib,
            devices,
            root_total_bytes,
            root_used_bytes,
        },
        curr,
    )
}
