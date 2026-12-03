use std::fs;
use std::path::Path;

use crate::states::CheckState;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BlockEncryptionEntry {
    pub name: String,
    pub dev_type: String,
    pub fstype: String,
    pub mountpoint: String,
    pub encrypted: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StorageBootTelemetry {
    pub encryption_state: CheckState,
    pub encryption_summary: String,
    pub encryption_source: String,
    pub devices: Vec<BlockEncryptionEntry>,
    pub secure_boot_state: CheckState,
    pub secure_boot_summary: String,
    pub secure_boot_source: String,
    pub tpm_state: CheckState,
    pub tpm_summary: String,
    pub tpm_source: String,
    pub boot_indicators: Vec<String>,
}

pub fn parse_lsblk_encryption(raw: &str) -> Vec<BlockEncryptionEntry> {
    let mut list = Vec::new();
    for line in raw.lines() {
        let cols: Vec<&str> = line.split(' ').collect();
        if cols.len() < 2 {
            continue;
        }
        let name = cols[0].trim();
        let dev_type = cols.get(1).copied().unwrap_or("").trim();
        let fstype = cols.get(2).copied().unwrap_or("").trim();
        let mountpoint = if cols.len() > 3 {
            cols[3..].join(" ").trim().to_string()
        } else {
            String::new()
        };
        if name.is_empty() || dev_type == "rom" {
            continue;
        }
        let encrypted = dev_type == "crypt" || fstype == "crypto_LUKS";
        list.push(BlockEncryptionEntry {
            name: name.to_string(),
            dev_type: dev_type.to_string(),
            fstype: fstype.to_string(),
            mountpoint,
            encrypted,
        });
    }
    list
}

/// Decodes Linux efivarfs `SecureBoot-*` binary payload (4-byte attributes + 1-byte flag).
pub fn parse_efivar_secureboot_bytes(bytes: &[u8]) -> Option<bool> {
    if bytes.len() < 5 {
        return None;
    }
    match bytes[4] {
        1 => Some(true),
        0 => Some(false),
        _ => None,
    }
}

pub fn evaluate_tpm_readiness(
    tpm0_exists: bool,
    version_major: Option<&str>,
    tpm12_enabled: Option<bool>,
    tpm12_active: Option<bool>,
    tpm12_owned: Option<bool>,
    dev_tpmrm0_exists: bool,
    has_pcr_bank: bool,
) -> (CheckState, String) {
    if !tpm0_exists {
        return (
            CheckState::Unavailable,
            "No TPM device exposed under /sys/class/tpm".to_string(),
        );
    }

    if version_major == Some("1") {
        if tpm12_enabled == Some(false) || tpm12_active == Some(false) {
            return (
                CheckState::Disabled,
                "TPM 1.2 device present in sysfs but disabled or inactive in firmware".to_string(),
            );
        }
        if tpm12_owned == Some(false) {
            return (
                CheckState::Warning,
                "TPM 1.2 device active but not yet owned/provisioned".to_string(),
            );
        }
        return (
            CheckState::Enabled,
            "TPM 1.2 hardware device enabled and active (/sys/class/tpm/tpm0)".to_string(),
        );
    }

    // TPM 2.0 (or unspecified): presence of /sys/class/tpm/tpm0 alone is insufficient without
    // the kernel resource manager (/dev/tpmrm0) and active PCR sysfs banks.
    if !dev_tpmrm0_exists || !has_pcr_bank {
        return (
            CheckState::Warning,
            "TPM device detected in sysfs (/sys/class/tpm/tpm0) but not ready (/dev/tpmrm0 or PCR banks missing)"
                .to_string(),
        );
    }

    let ver_label = version_major.unwrap_or("2");
    (
        CheckState::Enabled,
        format!(
            "TPM {ver_label}.0 kernel interface ready (/sys/class/tpm/tpm0, /dev/tpmrm0); LUKS sealing requires privileged check"
        ),
    )
}

pub fn parse_mokutil_sb_state(raw: &str) -> Option<(CheckState, &'static str)> {
    let lower = raw.to_ascii_lowercase();
    if lower.contains("secureboot enabled") {
        Some((CheckState::Enabled, "Secure Boot enabled (UEFI verified)"))
    } else if lower.contains("secureboot disabled") {
        Some((
            CheckState::Disabled,
            "Secure Boot disabled in UEFI firmware",
        ))
    } else if lower.contains("efi variables are not supported") {
        Some((
            CheckState::Unsupported,
            "UEFI Secure Boot variables not exposed (legacy BIOS or container)",
        ))
    } else {
        None
    }
}

pub fn parse_proc_cmdline_security(cmdline: &str) -> Vec<String> {
    let mut flags = Vec::new();
    for token in cmdline.split_whitespace() {
        if token == "enforcing=0" || token == "selinux=0" || token.starts_with("mitigations=off") {
            flags.push(format!("Weakening kernel parameter present: {token}"));
        } else if token.starts_with("lockdown=") || token.starts_with("iommu=") {
            flags.push(format!("Kernel hardening option active: {token}"));
        }
    }
    if flags.is_empty() {
        flags.push(
            "No SELinux or mitigation override parameters detected in /proc/cmdline".to_string(),
        );
    }
    flags
}

fn find_secureboot_efivar(efivars_dir: &Path) -> Option<bool> {
    let entries = fs::read_dir(efivars_dir).ok()?;
    for entry in entries.filter_map(Result::ok) {
        let name = entry.file_name();
        let name_str = name.to_string_lossy();
        if name_str.starts_with("SecureBoot-") {
            if let Ok(bytes) = fs::read(entry.path()) {
                if let Some(enabled) = parse_efivar_secureboot_bytes(&bytes) {
                    return Some(enabled);
                }
            }
        }
    }
    None
}

pub fn collect_storage_and_boot_telemetry() -> StorageBootTelemetry {
    // 1. LUKS / dm-crypt inspection via lsblk (never queries keys or LUKS headers)
    let lsblk_out = crate::safe_cmd::trusted_command("lsblk").and_then(|mut c| {
        c.args(["-rn", "-o", "NAME,TYPE,FSTYPE,MOUNTPOINT"])
            .output()
            .map_err(|e| e.to_string())
    });

    let (encryption_state, encryption_summary, encryption_source, devices) = match lsblk_out {
        Ok(out) if out.status.success() => {
            let devs = parse_lsblk_encryption(&String::from_utf8_lossy(&out.stdout));
            let any_encrypted = devs.iter().any(|d| d.encrypted);
            let unencrypted_mounted = devs
                .iter()
                .any(|d| !d.encrypted && !d.mountpoint.is_empty() && d.mountpoint != "[SWAP]");
            let (st, sum) = if any_encrypted && !unencrypted_mounted {
                (
                    CheckState::Enabled,
                    "All mounted storage containers use LUKS/dm-crypt encryption".to_string(),
                )
            } else if any_encrypted {
                (
                    CheckState::Warning,
                    "LUKS/dm-crypt container active alongside unencrypted mounted partition(s)"
                        .to_string(),
                )
            } else if devs.is_empty() {
                (
                    CheckState::Unavailable,
                    "No block storage devices reported by lsblk".to_string(),
                )
            } else {
                (
                    CheckState::Disabled,
                    "No active LUKS or dm-crypt encrypted storage detected".to_string(),
                )
            };
            (st, sum, "lsblk -rn".to_string(), devs)
        }
        Ok(out) => (
            CheckState::Unavailable,
            format!(
                "lsblk failed ({})",
                String::from_utf8_lossy(&out.stderr).trim()
            ),
            "lsblk".to_string(),
            Vec::new(),
        ),
        Err(e) => (
            CheckState::Unavailable,
            format!("lsblk binary unavailable: {e}"),
            "lsblk".to_string(),
            Vec::new(),
        ),
    };

    // 2. Secure Boot detection
    let efi_exists = Path::new("/sys/firmware/efi").exists();
    let (secure_boot_state, secure_boot_summary, secure_boot_source) = if let Some(sb_enabled) =
        find_secureboot_efivar(Path::new("/sys/firmware/efi/efivars"))
    {
        if sb_enabled {
            (
                CheckState::Enabled,
                "Secure Boot enabled (UEFI efivarfs confirmed)".to_string(),
                "/sys/firmware/efi/efivars/SecureBoot-*".to_string(),
            )
        } else {
            (
                CheckState::Disabled,
                "Secure Boot disabled in UEFI firmware".to_string(),
                "/sys/firmware/efi/efivars/SecureBoot-*".to_string(),
            )
        }
    } else if let Ok(mok) = crate::safe_cmd::trusted_command("mokutil")
        .and_then(|mut c| c.arg("--sb-state").output().map_err(|e| e.to_string()))
    {
        let combined = format!(
            "{} {}",
            String::from_utf8_lossy(&mok.stdout),
            String::from_utf8_lossy(&mok.stderr)
        );
        if let Some((st, msg)) = parse_mokutil_sb_state(&combined) {
            (st, msg.to_string(), "mokutil --sb-state".to_string())
        } else if !efi_exists {
            (
                    CheckState::Unsupported,
                    "UEFI firmware interface (/sys/firmware/efi) absent in this boot/container environment".to_string(),
                    "/sys/firmware/efi".to_string(),
                )
        } else {
            (
                CheckState::Unavailable,
                "UEFI firmware detected but SecureBoot efivarfs variable unreadable or missing"
                    .to_string(),
                "mokutil / efivars".to_string(),
            )
        }
    } else if efi_exists {
        (
            CheckState::Unavailable,
            "UEFI firmware detected (/sys/firmware/efi) without readable SecureBoot efivars or mokutil"
                .to_string(),
            "/sys/firmware/efi/efivars".to_string(),
        )
    } else {
        (
            CheckState::Unsupported,
            "UEFI Secure Boot variables not exposed on this host".to_string(),
            "/sys/firmware/efi".to_string(),
        )
    };

    // 3. TPM availability vs readiness detection (strictly distinguishes presence from readiness)
    let tpm_root = Path::new("/sys/class/tpm/tpm0");
    let tpm0_exists = tpm_root.exists();
    let version_major = fs::read_to_string(tpm_root.join("tpm_version_major"))
        .ok()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty());
    let read_bool_attr = |attr: &str| -> Option<bool> {
        fs::read_to_string(tpm_root.join(attr))
            .ok()
            .and_then(|s| match s.trim() {
                "1" => Some(true),
                "0" => Some(false),
                _ => None,
            })
    };
    let dev_tpmrm0_exists = Path::new("/dev/tpmrm0").exists();
    let has_pcr_bank = fs::read_dir(tpm_root)
        .ok()
        .map(|entries| {
            entries
                .filter_map(Result::ok)
                .any(|e| e.file_name().to_string_lossy().starts_with("pcr-"))
        })
        .unwrap_or(false);
    let (tpm_state, tpm_summary) = evaluate_tpm_readiness(
        tpm0_exists,
        version_major.as_deref(),
        read_bool_attr("enabled"),
        read_bool_attr("active"),
        read_bool_attr("owned"),
        dev_tpmrm0_exists,
        has_pcr_bank,
    );
    let tpm_source = if tpm0_exists {
        "/sys/class/tpm/tpm0 + /dev/tpmrm0".to_string()
    } else {
        "/sys/class/tpm".to_string()
    };

    // 4. Boot config indicators (read-only; never reads loader entry contents or /proc/cmdline tokens)
    let mut boot_indicators = fs::read_to_string("/proc/cmdline")
        .map(|s| parse_proc_cmdline_security(&s))
        .unwrap_or_else(|_| vec!["/proc/cmdline unavailable".to_string()]);
    match fs::read_dir("/boot/loader/entries") {
        Ok(_) => {
            boot_indicators.push(
                "BLS bootloader entries directory (/boot/loader/entries) present".to_string(),
            );
        }
        Err(e) if e.kind() == std::io::ErrorKind::PermissionDenied => {
            boot_indicators.push(
                "BLS bootloader entries directory present (/boot/loader/entries listing restricted)"
                    .to_string(),
            );
        }
        Err(_) => {
            boot_indicators
                .push("Bootloader entries directory not exposed in this environment".to_string());
        }
    }

    StorageBootTelemetry {
        encryption_state,
        encryption_summary,
        encryption_source,
        devices,
        secure_boot_state,
        secure_boot_summary,
        secure_boot_source,
        tpm_state,
        tpm_summary,
        tpm_source,
        boot_indicators,
    }
}
