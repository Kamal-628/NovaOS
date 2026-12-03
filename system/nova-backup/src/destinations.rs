//! Backup destination discovery (external USB, internal partitions, Btrfs, network GVFS,
//! and local directories) with connectivity, writability, and free-space verification.

use std::fs;
use std::path::Path;

use crate::safe_cmd::{is_safe_path_argument, trusted_command};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DestinationCandidate {
    pub id: String,
    pub label: String,
    pub path: String,
    pub kind: String,
    pub fstype: String,
    pub connected: bool,
    pub writable: bool,
    pub free_bytes: u64,
    pub total_bytes: u64,
    pub detail: String,
}

pub fn is_forbidden_backup_path(path: &str) -> bool {
    if !path.starts_with('/') || path.contains('\0') {
        return true;
    }
    if path.split('/').any(|s| s == "..") {
        return true;
    }
    let trimmed = path.trim_end_matches('/');
    let norm = if trimmed.is_empty() { "/" } else { trimmed };
    if matches!(
        norm,
        "/" | "/boot"
            | "/usr"
            | "/etc"
            | "/proc"
            | "/sys"
            | "/dev"
            | "/run"
            | "/var/lib"
            | "/bin"
            | "/sbin"
            | "/lib"
            | "/lib64"
    ) {
        return true;
    }
    const FORBIDDEN_PREFIXES: &[&str] = &[
        "/boot/",
        "/usr/",
        "/etc/",
        "/proc/",
        "/sys/",
        "/dev/",
        "/var/lib/",
        "/bin/",
        "/sbin/",
        "/lib/",
        "/lib64/",
    ];
    FORBIDDEN_PREFIXES.iter().any(|p| norm.starts_with(p))
}

pub fn query_path_space(path: &Path) -> (u64, u64) {
    let path_str = path.to_string_lossy();
    if !is_safe_path_argument(&path_str) {
        return (0, 0);
    }
    let Ok(mut cmd) = trusted_command("df") else {
        return (0, 0);
    };
    let Ok(out) = cmd
        .arg("-B1")
        .arg("--output=avail,size")
        .arg("--")
        .arg(path)
        .output()
    else {
        return (0, 0);
    };
    if !out.status.success() {
        return (0, 0);
    }
    let txt = String::from_utf8_lossy(&out.stdout);
    let Some(row) = txt.lines().nth(1) else {
        return (0, 0);
    };
    let mut it = row.split_whitespace();
    let avail = it.next().and_then(|s| s.parse::<u64>().ok()).unwrap_or(0);
    let total = it.next().and_then(|s| s.parse::<u64>().ok()).unwrap_or(0);
    if avail > total {
        return (0, 0);
    }
    (avail, total)
}

pub fn probe_destination_connectivity(dest_path: &str) -> (bool, bool, u64, u64, String) {
    if is_forbidden_backup_path(dest_path) {
        return (
            false,
            false,
            0,
            0,
            "Refusing system directory as backup destination".to_string(),
        );
    }
    let p = Path::new(dest_path);
    let Ok(meta) = fs::symlink_metadata(p) else {
        return (
            false,
            false,
            0,
            0,
            format!("Destination disconnected or missing: {dest_path}"),
        );
    };
    if meta.file_type().is_symlink() || !meta.is_dir() {
        return (
            false,
            false,
            0,
            0,
            "Destination must be an existing directory (not a symlink or file)".to_string(),
        );
    }
    if crate::fd_safe::open_anchored_abs_dir(p, false).is_err() {
        return (
            false,
            false,
            0,
            0,
            "Destination contains unsafe symlink component".to_string(),
        );
    }
    if let Ok(canon) = fs::canonicalize(p) {
        if is_forbidden_backup_path(&canon.to_string_lossy()) {
            return (
                false,
                false,
                0,
                0,
                "Canonical destination resolves to forbidden system directory".to_string(),
            );
        }
    }

    let (free_b, total_b) = query_path_space(p);
    let writable = !meta.permissions().readonly() && check_dir_writable_probe(p);
    let detail = if writable {
        "Connected and writable".to_string()
    } else {
        "Destination mounted read-only or permission denied".to_string()
    };
    (true, writable, free_b, total_b, detail)
}

fn check_dir_writable_probe(dir: &Path) -> bool {
    let Ok(dir_fd) = crate::fd_safe::open_anchored_abs_dir(dir, false) else {
        return false;
    };
    let mut rnd = [0u8; 4];
    let _ = crate::crypto::random_bytes(&mut rnd);
    let probe_name = format!(
        ".nova-probe-{}-{}",
        std::process::id(),
        crate::crypto::hex_encode(&rnd)
    );
    match dir_fd.open_file_create_excl(&probe_name, 0o600) {
        Ok(fh) => {
            drop(fh);
            let _ = dir_fd.unlink_file(&probe_name);
            true
        }
        Err(_) => false,
    }
}

pub fn parse_lsblk_destinations(raw: &str) -> Vec<DestinationCandidate> {
    let mut list = Vec::new();
    for line in raw.lines() {
        let cols: Vec<&str> = line.split('\t').collect();
        if cols.len() < 8 {
            // Fallback space parsing if tab absent
            continue;
        }
        let name = cols[0].trim();
        let dev_type = cols[1].trim();
        let fstype = cols[2].trim();
        let rm = cols[3].trim() == "1";
        let hotplug = cols[4].trim() == "1";
        let mountpoint = cols[5].trim();
        let label = cols[7].trim();

        if mountpoint.is_empty()
            || mountpoint == "[SWAP]"
            || is_forbidden_backup_path(mountpoint)
            || dev_type == "rom"
        {
            continue;
        }
        let kind = if rm
            || hotplug
            || mountpoint.starts_with("/run/media/")
            || mountpoint.starts_with("/media/")
        {
            "ExternalUSB"
        } else if fstype == "btrfs" {
            "BtrfsVolume"
        } else {
            "InternalPartition"
        };
        let (free_b, total_b) = query_path_space(Path::new(mountpoint));
        let display_label = if label.is_empty() {
            format!("{name} ({mountpoint})")
        } else {
            format!("{label} ({mountpoint})")
        };

        list.push(DestinationCandidate {
            id: format!("blk:{name}"),
            label: display_label,
            path: mountpoint.to_string(),
            kind: kind.to_string(),
            fstype: fstype.to_string(),
            connected: true,
            writable: check_dir_writable_probe(Path::new(mountpoint)),
            free_bytes: free_b,
            total_bytes: total_b,
            detail: format!("Block device /dev/{name} ({fstype})"),
        });
    }
    list
}

pub fn parse_gio_network_mounts(raw: &str) -> Vec<DestinationCandidate> {
    let mut list = Vec::new();
    for line in raw.lines() {
        let trimmed = line.trim();
        if let Some((name_part, uri_part)) = trimmed.split_once("->") {
            let uri = uri_part.trim();
            if uri.starts_with("smb://")
                || uri.starts_with("sftp://")
                || uri.starts_with("nfs://")
                || uri.starts_with("dav://")
                || uri.starts_with("davs://")
            {
                let label = name_part
                    .trim()
                    .trim_start_matches("Mount(")
                    .trim_end_matches(')')
                    .to_string();
                // Map GVFS URI to local FUSE path when available
                let gvfs_root = std::env::var_os("XDG_RUNTIME_DIR")
                    .map(|r| Path::new(&r).join("gvfs"))
                    .unwrap_or_default();
                let mut local_path = String::new();
                let mut connected = false;
                if gvfs_root.is_dir() {
                    if let Ok(entries) = fs::read_dir(&gvfs_root) {
                        for entry in entries.filter_map(Result::ok) {
                            let fname = entry.file_name().to_string_lossy().to_string();
                            if uri.starts_with("smb://") && fname.starts_with("smb-share:")
                                || uri.starts_with("sftp://") && fname.starts_with("sftp:")
                                || uri.starts_with("dav") && fname.starts_with("dav:")
                            {
                                local_path = entry.path().to_string_lossy().to_string();
                                connected = true;
                                break;
                            }
                        }
                    }
                }
                let writable = connected && check_dir_writable_probe(Path::new(&local_path));
                let (free_b, total_b) = if connected {
                    query_path_space(Path::new(&local_path))
                } else {
                    (0, 0)
                };
                list.push(DestinationCandidate {
                    id: format!("net:{uri}"),
                    label: format!("{label} ({uri})"),
                    path: if connected {
                        local_path
                    } else {
                        uri.to_string()
                    },
                    kind: "NetworkGVFS".to_string(),
                    fstype: "gvfs".to_string(),
                    connected,
                    writable,
                    free_bytes: free_b,
                    total_bytes: total_b,
                    detail: if connected {
                        format!("Mounted network protocol share ({uri})")
                    } else {
                        format!(
                            "Network mount listed by GIO ({uri}); local GVFS FUSE bridge absent"
                        )
                    },
                });
            }
        }
    }
    list
}

pub fn discover_destinations(extra_local_dirs: &[String]) -> Vec<DestinationCandidate> {
    let mut results = Vec::new();

    // 1. User home / local backup directory candidates cleanly excluded from system roots
    for dir in extra_local_dirs {
        if dir.trim().is_empty() {
            continue;
        }
        let (connected, writable, free_b, total_b, detail) = probe_destination_connectivity(dir);
        let fstype = if is_safe_path_argument(dir) {
            trusted_command("findmnt")
                .ok()
                .and_then(|mut c| {
                    c.args(["-no", "FSTYPE", &format!("--target={dir}")])
                        .output()
                        .ok()
                })
                .filter(|o| o.status.success())
                .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
                .unwrap_or_default()
        } else {
            String::new()
        };
        results.push(DestinationCandidate {
            id: format!("local:{dir}"),
            label: format!("Local Directory ({dir})"),
            path: dir.clone(),
            kind: if fstype == "btrfs" {
                "BtrfsDirectory".to_string()
            } else {
                "LocalDirectory".to_string()
            },
            fstype,
            connected,
            writable,
            free_bytes: free_b,
            total_bytes: total_b,
            detail,
        });
    }

    // 2. Real mounted partitions, USB drives, and Btrfs mounts via lsblk + findmnt
    if let Some(out) = trusted_command("findmnt").ok().and_then(|mut c| {
        c.args(["-rn", "-o", "FSTYPE,SOURCE,TARGET,OPTIONS"])
            .output()
            .ok()
    }) {
        if out.status.success() {
            let txt = String::from_utf8_lossy(&out.stdout);
            for line in txt.lines() {
                let cols: Vec<&str> = line.split_whitespace().collect();
                if cols.len() < 3 {
                    continue;
                }
                let fstype = cols[0];
                let source = cols[1];
                let target = cols[2];
                let options = cols.get(3).copied().unwrap_or("");
                let is_ro = options.split(',').any(|o| o == "ro");
                let is_internal_bind = target.contains("/.")
                    || target == "/var"
                    || target.starts_with("/var/")
                    || source.contains('[');
                if fstype == "btrfs"
                    && !is_ro
                    && !is_internal_bind
                    && !is_forbidden_backup_path(target)
                {
                    if results.iter().any(|r| r.path == target) {
                        continue;
                    }
                    let (free_b, total_b) = query_path_space(Path::new(target));
                    let writable = check_dir_writable_probe(Path::new(target));
                    results.push(DestinationCandidate {
                        id: format!("mnt:{target}"),
                        label: format!("Btrfs Volume ({target})"),
                        path: target.to_string(),
                        kind: "BtrfsVolume".to_string(),
                        fstype: fstype.to_string(),
                        connected: true,
                        writable,
                        free_bytes: free_b,
                        total_bytes: total_b,
                        detail: format!("Mounted Btrfs destination {source}"),
                    });
                }
            }
        }
    }

    if let Some(out) = trusted_command("lsblk").ok().and_then(|mut c| {
        c.args([
            "-P",
            "-o",
            "NAME,TYPE,FSTYPE,RM,HOTPLUG,MOUNTPOINT,SIZE,LABEL",
        ])
        .output()
        .ok()
    }) {
        if out.status.success() {
            for line in String::from_utf8_lossy(&out.stdout).lines() {
                let get_kv = |k: &str| -> String {
                    let needle = format!("{k}=\"");
                    if let Some(pos) = line.find(&needle) {
                        let rest = &line[pos + needle.len()..];
                        if let Some(end) = rest.find('"') {
                            return rest[..end].to_string();
                        }
                    }
                    String::new()
                };
                let name = get_kv("NAME");
                let dev_type = get_kv("TYPE");
                let fstype = get_kv("FSTYPE");
                let rm = get_kv("RM") == "1";
                let hotplug = get_kv("HOTPLUG") == "1";
                let mountpoint = get_kv("MOUNTPOINT");
                let label = get_kv("LABEL");
                if mountpoint.is_empty()
                    || mountpoint == "[SWAP]"
                    || is_forbidden_backup_path(&mountpoint)
                    || dev_type == "rom"
                    || results.iter().any(|r| r.path == mountpoint)
                {
                    continue;
                }
                let kind = if rm
                    || hotplug
                    || mountpoint.starts_with("/run/media/")
                    || mountpoint.starts_with("/media/")
                {
                    "ExternalUSB"
                } else if fstype == "btrfs" {
                    "BtrfsVolume"
                } else {
                    "InternalPartition"
                };
                let (free_b, total_b) = query_path_space(Path::new(&mountpoint));
                let writable = check_dir_writable_probe(Path::new(&mountpoint));
                let display = if label.is_empty() {
                    format!("{name} ({mountpoint})")
                } else {
                    format!("{label} ({mountpoint})")
                };
                results.push(DestinationCandidate {
                    id: format!("blk:{name}"),
                    label: display,
                    path: mountpoint.clone(),
                    kind: kind.to_string(),
                    fstype: fstype.clone(),
                    connected: true,
                    writable,
                    free_bytes: free_b,
                    total_bytes: total_b,
                    detail: format!("Block device /dev/{name} ({fstype})"),
                });
            }
        }
    }

    // 3. Active network mounts via `gio mount -l`
    if let Some(out) = trusted_command("gio")
        .ok()
        .and_then(|mut c| c.args(["mount", "-l"]).output().ok())
    {
        if out.status.success() {
            for net in parse_gio_network_mounts(&String::from_utf8_lossy(&out.stdout)) {
                if !results.iter().any(|r| r.path == net.path) {
                    results.push(net);
                }
            }
        }
    }

    results
}
