//! Sandbox policy descriptors and read-only Linux security posture assessment
//! (`SELinux`, `firewalld`, `LUKS/dm-crypt`, `Secure Boot`, `TPM`, `DNF5`, `Flatpak`/`bwrap`).

#[path = "../../common/safe_cmd.rs"]
pub mod safe_cmd;
pub mod selinux;
pub mod states;
pub mod storage_boot;
pub mod system_checks;

use std::fmt::Write as _;

use states::{escape_json, push_json_str_array};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PortalCapability {
    Camera,
    Microphone,
    ScreenCast,
    HomeRead,
    BackgroundRun,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AppPermissionGrant {
    pub app_id: String,
    pub capability: PortalCapability,
    pub allowed: bool,
}

pub fn is_capability_allowed(
    grants: &[AppPermissionGrant],
    app_id: &str,
    cap: PortalCapability,
) -> bool {
    grants
        .iter()
        .find(|g| g.app_id == app_id && g.capability == cap)
        .map(|g| g.allowed)
        .unwrap_or(false)
}

#[derive(Debug, Clone)]
pub struct SecurityAssessment {
    pub selinux: selinux::SelinuxTelemetry,
    pub firewall_cli: system_checks::FirewallCliTelemetry,
    pub storage_boot: storage_boot::StorageBootTelemetry,
    pub updates: system_checks::UpdatesTelemetry,
    pub sandbox: system_checks::SandboxTelemetry,
}

pub fn collect_assessment() -> SecurityAssessment {
    let selinux = selinux::collect_selinux_telemetry();
    let firewall_cli = system_checks::probe_firewall_cli();
    let storage_boot = storage_boot::collect_storage_and_boot_telemetry();
    let updates = system_checks::probe_security_updates();
    let sandbox = system_checks::probe_sandbox_tools(selinux.state);

    SecurityAssessment {
        selinux,
        firewall_cli,
        storage_boot,
        updates,
        sandbox,
    }
}

pub fn assessment_to_json(a: &SecurityAssessment) -> String {
    let mut j = String::with_capacity(4096);
    let _ = write!(
        j,
        "{{\"selinux\":{{\"state\":\"{}\",\"mode\":\"{}\",\"policy\":\"{}\",\"source\":\"{}\",\"explanation\":\"{}\",\"avcState\":\"{}\",\"avcSummary\":\"{}\",\"avcDenials\":",
        escape_json(a.selinux.state.as_str()),
        escape_json(&a.selinux.mode),
        escape_json(&a.selinux.loaded_policy),
        escape_json(&a.selinux.source),
        escape_json(&a.selinux.explanation),
        escape_json(a.selinux.avc_state.as_str()),
        escape_json(&a.selinux.avc_summary),
    );
    push_json_str_array(&mut j, &a.selinux.recent_avc_denials);

    let fw_state = a.firewall_cli.state;
    let _ = write!(
        j,
        "}},\"firewall\":{{\"state\":\"{}\",\"running\":{},\"defaultZone\":\"{}\",\"detail\":\"{}\",\"source\":\"firewall-cmd / org.fedoraproject.FirewallD1\",\"activeZones\":",
        escape_json(fw_state.as_str()),
        a.firewall_cli.running,
        escape_json(&a.firewall_cli.default_zone),
        escape_json(&a.firewall_cli.status_detail),
    );
    push_json_str_array(&mut j, &a.firewall_cli.active_zones);
    j.push_str(",\"interfaces\":");
    push_json_str_array(&mut j, &a.firewall_cli.interfaces);
    j.push_str(",\"services\":");
    push_json_str_array(&mut j, &a.firewall_cli.allowed_services);
    j.push_str(",\"ports\":");
    push_json_str_array(&mut j, &a.firewall_cli.allowed_ports);

    let _ = write!(
        j,
        "}},\"storage\":{{\"state\":\"{}\",\"summary\":\"{}\",\"source\":\"{}\",\"devices\":[",
        escape_json(a.storage_boot.encryption_state.as_str()),
        escape_json(&a.storage_boot.encryption_summary),
        escape_json(&a.storage_boot.encryption_source),
    );
    for (idx, d) in a.storage_boot.devices.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"name\":\"{}\",\"type\":\"{}\",\"fstype\":\"{}\",\"mountpoint\":\"{}\",\"encrypted\":{}}}",
            escape_json(&d.name),
            escape_json(&d.dev_type),
            escape_json(&d.fstype),
            escape_json(&d.mountpoint),
            d.encrypted
        );
    }

    let _ = write!(
        j,
        "]}},\"boot\":{{\"secureBootState\":\"{}\",\"secureBootSummary\":\"{}\",\"secureBootSource\":\"{}\",\"tpmState\":\"{}\",\"tpmSummary\":\"{}\",\"tpmSource\":\"{}\",\"indicators\":",
        escape_json(a.storage_boot.secure_boot_state.as_str()),
        escape_json(&a.storage_boot.secure_boot_summary),
        escape_json(&a.storage_boot.secure_boot_source),
        escape_json(a.storage_boot.tpm_state.as_str()),
        escape_json(&a.storage_boot.tpm_summary),
        escape_json(&a.storage_boot.tpm_source),
    );
    push_json_str_array(&mut j, &a.storage_boot.boot_indicators);

    let _ = write!(
        j,
        "}},\"updates\":{{\"state\":\"{}\",\"summary\":\"{}\",\"source\":\"{}\"}},",
        escape_json(a.updates.state.as_str()),
        escape_json(&a.updates.summary),
        escape_json(&a.updates.source),
    );

    let _ = write!(
        j,
        "\"sandbox\":{{\"flatpakState\":\"{}\",\"flatpakSummary\":\"{}\",\"flatpakAppCount\":{},\"bwrapState\":\"{}\",\"bwrapSummary\":\"{}\",\"firejailState\":\"{}\",\"firejailSummary\":\"{}\",\"selinuxConfinementNote\":\"{}\"}}}}",
        escape_json(a.sandbox.flatpak_state.as_str()),
        escape_json(&a.sandbox.flatpak_summary),
        a.sandbox.flatpak_app_count,
        escape_json(a.sandbox.bwrap_state.as_str()),
        escape_json(&a.sandbox.bwrap_summary),
        escape_json(a.sandbox.firejail_state.as_str()),
        escape_json(&a.sandbox.firejail_summary),
        escape_json(&a.sandbox.selinux_confinement_note),
    );
    j
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::states::CheckState;

    #[test]
    fn denies_ungranted_capabilities_by_default() {
        let grants = vec![AppPermissionGrant {
            app_id: "org.novaos.Browser".into(),
            capability: PortalCapability::Camera,
            allowed: true,
        }];
        assert!(is_capability_allowed(
            &grants,
            "org.novaos.Browser",
            PortalCapability::Camera
        ));
        assert!(!is_capability_allowed(
            &grants,
            "org.novaos.Browser",
            PortalCapability::HomeRead
        ));
        assert!(!is_capability_allowed(
            &grants,
            "org.example.Untrusted",
            PortalCapability::Camera
        ));
    }

    #[test]
    fn parses_selinux_states_and_avc_denials() {
        let enforcing = "SELinux status:                 enabled\nCurrent mode:                   enforcing\nLoaded policy name:             targeted\n";
        let (st, mode, pol) = selinux::parse_sestatus_output(enforcing).unwrap();
        assert_eq!(st, CheckState::Enabled);
        assert_eq!(mode, "Enforcing");
        assert_eq!(pol, "targeted");

        let permissive = "SELinux status:                 enabled\nCurrent mode:                   permissive\nLoaded policy name:             targeted\n";
        let (pst, _, _) = selinux::parse_sestatus_output(permissive).unwrap();
        assert_eq!(pst, CheckState::Warning);

        assert_eq!(
            selinux::parse_getenforce_output("Disabled\n"),
            Some((CheckState::Disabled, "Disabled"))
        );

        let avc = "type=AVC msg=audit(17000:1): avc:  denied  { read } for  pid=42 comm=\"test\"";
        let denials = selinux::parse_avc_denials(avc);
        assert_eq!(denials.len(), 1);
    }

    #[test]
    fn parses_firewalld_zones_and_rules() {
        let zones_out =
            "FedoraWorkstation\n  interfaces: wlp2s0 enp0s31f6\ndocker0\n  interfaces: docker0\n";
        let (zones, ifaces) = system_checks::parse_firewalld_active_zones(zones_out);
        assert_eq!(zones, vec!["FedoraWorkstation", "docker0"]);
        assert_eq!(
            ifaces,
            vec![
                "wlp2s0 (FedoraWorkstation)",
                "enp0s31f6 (FedoraWorkstation)",
                "docker0 (docker0)"
            ]
        );

        let list_all =
            "FedoraWorkstation (active)\n  services: dhcpv6-client mdns ssh\n  ports: 8443/tcp\n";
        let (services, ports) = system_checks::parse_firewall_list_all(list_all);
        assert_eq!(services, vec!["dhcpv6-client", "mdns", "ssh"]);
        assert_eq!(ports, vec!["8443/tcp"]);
    }

    #[test]
    fn parses_luks_secureboot_and_cmdline() {
        let lsblk = "nvme0n1 disk  \nnvme0n1p1 part vfat /boot/efi\nnvme0n1p3 part crypto_LUKS \nluks-root crypt btrfs /\n";
        let devs = storage_boot::parse_lsblk_encryption(lsblk);
        assert_eq!(devs.len(), 4);
        assert!(devs[2].encrypted);
        assert!(devs[3].encrypted);
        assert!(!devs[0].encrypted);

        assert_eq!(
            storage_boot::parse_efivar_secureboot_bytes(&[6, 0, 0, 0, 1]),
            Some(true)
        );
        assert_eq!(
            storage_boot::parse_efivar_secureboot_bytes(&[6, 0, 0, 0, 0]),
            Some(false)
        );
        assert_eq!(storage_boot::parse_efivar_secureboot_bytes(&[6, 0]), None);

        assert_eq!(
            storage_boot::parse_mokutil_sb_state("SecureBoot enabled\n")
                .unwrap()
                .0,
            CheckState::Enabled
        );
        assert_eq!(
            storage_boot::parse_mokutil_sb_state(
                "EFI variables are not supported on this system\n"
            )
            .unwrap()
            .0,
            CheckState::Unsupported
        );

        let flags = storage_boot::parse_proc_cmdline_security(
            "BOOT_IMAGE=/vmlinuz enforcing=0 lockdown=integrity",
        );
        assert_eq!(flags.len(), 2);
    }

    #[test]
    fn regression_audit_edge_cases_and_false_positives() {
        // 1. JSON control character escaping (RFC 8259)
        let escaped = escape_json("\x1b[31mwarn\x00\n\"q\"");
        assert!(escaped.contains("\\u001b"));
        assert!(escaped.contains("\\u0000"));
        assert!(!escaped.contains('\x1b'));
        assert!(!escaped.contains('\x00'));

        // 2. SELinux malformed/granted AVC records & restricted ausearch failure
        let mixed_avc = concat!(
            "\n",
            "AVC noise line without structure\n",
            "type=AVC msg=audit(1:1): avc:  granted  { read } for pid=10\n",
            "type=AVC msg=audit(1:2): avc: denied { write } for pid=11\n",
        );
        let denials = selinux::parse_avc_denials(mixed_avc);
        assert_eq!(denials.len(), 1);
        assert!(denials[0].contains("denied"));

        assert_eq!(
            selinux::parse_ausearch_failure(Some(1), "You must be root to run ausearch\n").0,
            CheckState::PermissionDenied
        );
        assert_eq!(
            selinux::parse_ausearch_failure(Some(1), "<no matches>\n").0,
            CheckState::Enabled
        );

        // 3. Firewall missing / stopped / invalid zone names
        assert_eq!(
            system_checks::classify_firewall_cmd_state(true, "not running", "").0,
            CheckState::Disabled
        );
        assert_eq!(
            system_checks::classify_firewall_cmd_state(false, "", "firewalld is not running").0,
            CheckState::Disabled
        );
        assert_eq!(
            system_checks::classify_firewall_cmd_state(
                false,
                "",
                "Error: DBUS_ERROR: Failed to connect to socket /run/dbus/system_bus_socket"
            )
            .0,
            CheckState::Unavailable
        );
        assert!(!system_checks::is_valid_firewall_zone_name(
            "--add-port=80/tcp"
        ));
        assert!(system_checks::is_valid_firewall_zone_name(
            "FedoraWorkstation"
        ));

        // Malformed active-zones line with interface before any valid zone header
        let (bad_zones, bad_ifaces) = system_checks::parse_firewalld_active_zones(
            "  interfaces: eth0\n--bad-zone\n  interfaces: eth1\n",
        );
        assert!(bad_zones.is_empty());
        assert!(bad_ifaces.is_empty());

        // 4. Storage / Boot: invalid EFI SecureBoot byte, /proc/cmdline secret isolation, TPM readiness
        assert_eq!(
            storage_boot::parse_efivar_secureboot_bytes(&[6, 0, 0, 0, 9]),
            None
        );
        let cmdline_out = storage_boot::parse_proc_cmdline_security(
            "BOOT_IMAGE=/vmlinuz rd.luks.key=/secret.key token=supersecret123 iommu=force",
        );
        assert!(cmdline_out
            .iter()
            .all(|s| !s.contains("supersecret123") && !s.contains("secret.key")));
        assert!(cmdline_out.iter().any(|s| s.contains("iommu=force")));

        // TPM present in sysfs without /dev/tpmrm0 or PCR bank must NOT be Enabled
        let (tpm_not_ready, msg) =
            storage_boot::evaluate_tpm_readiness(true, Some("2"), None, None, None, false, false);
        assert_eq!(tpm_not_ready, CheckState::Warning);
        assert!(msg.contains("not ready"));

        // TPM 1.2 present but disabled/unowned
        assert_eq!(
            storage_boot::evaluate_tpm_readiness(
                true,
                Some("1"),
                Some(false),
                Some(true),
                Some(true),
                false,
                false
            )
            .0,
            CheckState::Disabled
        );
        assert_eq!(
            storage_boot::evaluate_tpm_readiness(
                true,
                Some("1"),
                Some(true),
                Some(true),
                Some(false),
                false,
                false
            )
            .0,
            CheckState::Warning
        );
        assert_eq!(
            storage_boot::evaluate_tpm_readiness(false, None, None, None, None, false, false).0,
            CheckState::Unavailable
        );

        // 5. Sandboxing: no false-positive confinement claims or missing tools
        let sb = system_checks::evaluate_sandbox_tools_status(
            Some("Flatpak 1.18.6"),
            0,
            None,
            None,
            CheckState::Disabled,
        );
        assert_eq!(sb.flatpak_state, CheckState::Enabled);
        assert!(sb.flatpak_summary.contains("not sandboxed"));
        assert_eq!(sb.bwrap_state, CheckState::Unavailable);
        assert_eq!(sb.firejail_state, CheckState::Unavailable);

        // Fake version output that doesn't identify Flatpak must fail
        let fake_sb = system_checks::evaluate_sandbox_tools_status(
            Some("malicious wrapper"),
            5,
            Some("unknown"),
            None,
            CheckState::Disabled,
        );
        assert_eq!(fake_sb.flatpak_state, CheckState::Unavailable);
        assert_eq!(fake_sb.bwrap_state, CheckState::Unavailable);
    }
}
