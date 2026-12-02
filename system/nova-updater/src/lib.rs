//! DNF5 update inspection, RPM GPG authenticity, Btrfs snapshot layout, retention safety,
//! and rollback recovery planning for Nova OS.

pub mod btrfs;
pub mod dnf5;
pub mod json_min;
pub mod recovery;

use std::fmt::Write as _;

use json_min::{escape_json, push_json_str_array};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SnapshotRecord {
    pub id: u64,
    pub version: String,
    pub healthy: bool,
    pub pinned: bool,
}

/// Returns snapshot IDs eligible for pruning while keeping at least `keep_healthy`
/// healthy snapshots and never pruning pinned or currently active snapshots.
pub fn select_prunable_snapshots(
    snapshots: &[SnapshotRecord],
    active_id: u64,
    keep_healthy: usize,
) -> Vec<u64> {
    let working_count = snapshots.iter().filter(|s| s.healthy).count();
    let mut healthy_kept = 0usize;
    let mut prunable = Vec::new();

    for snap in snapshots.iter().rev() {
        if snap.id == active_id || snap.pinned {
            if snap.healthy {
                healthy_kept += 1;
            }
            continue;
        }
        // Never delete the last remaining working snapshot on the system.
        if snap.healthy && (working_count <= 1 || healthy_kept < keep_healthy) {
            healthy_kept += 1;
            continue;
        }
        prunable.push(snap.id);
    }
    prunable.reverse();
    prunable
}

/// Enforces minimum 15% free root space before staging offline DNF5 updates,
/// rejecting unavailable (`0`) or invalid (`free > total`) filesystem metrics.
pub fn has_sufficient_update_space(free_bytes: u64, total_bytes: u64) -> bool {
    if total_bytes == 0 || free_bytes > total_bytes {
        return false;
    }
    free_bytes.saturating_mul(100) / total_bytes >= 15
}

#[derive(Debug, Clone)]
pub struct UpdaterAssessment {
    pub dnf: dnf5::DnfTelemetry,
    pub btrfs: btrfs::BtrfsTelemetry,
    pub recovery: recovery::RecoveryTelemetry,
}

pub fn collect_updater_assessment() -> UpdaterAssessment {
    let dnf = dnf5::collect_dnf_telemetry();
    let btrfs = btrfs::collect_btrfs_telemetry();
    let recovery = recovery::collect_recovery_telemetry(&btrfs, &dnf);
    UpdaterAssessment {
        dnf,
        btrfs,
        recovery,
    }
}

pub fn rpm_sig_to_json(res: &dnf5::RpmSignatureResult) -> String {
    format!(
        "{{\"state\":\"{}\",\"valid\":{},\"missingKey\":{},\"detail\":\"{}\"}}",
        escape_json(&res.state),
        res.valid,
        res.missing_key,
        escape_json(&res.detail)
    )
}

pub fn assessment_to_json(a: &UpdaterAssessment) -> String {
    let mut j = String::with_capacity(8192);
    let security_updates = a.dnf.updates.iter().filter(|u| u.is_security).count();
    let trusted_repos = a
        .dnf
        .repos
        .iter()
        .filter(|r| {
            r.enabled
                && matches!(
                    r.trust_state,
                    dnf5::RepoTrustState::Trusted | dnf5::RepoTrustState::PartialTrust
                )
        })
        .count();
    let untrusted_repos = a
        .dnf
        .repos
        .iter()
        .filter(|r| r.enabled && r.trust_state == dnf5::RepoTrustState::Untrusted)
        .count();

    let _ = write!(
        j,
        "{{\"dnf\":{{\"available\":{},\"dnf5Version\":\"{}\",\"libdnf5Version\":\"{}\",\"state\":\"{}\",\"message\":\"{}\",\"metadataError\":\"{}\",\"totalUpdates\":{},\"securityUpdates\":{},\"trustedRepos\":{},\"untrustedRepos\":{},\"interruptedTransactions\":{},\"pendingOfflineStaged\":{},\"repos\":[",
        a.dnf.dnf5_available,
        escape_json(&a.dnf.dnf5_version),
        escape_json(&a.dnf.libdnf5_version),
        escape_json(&a.dnf.status_state),
        escape_json(&a.dnf.status_message),
        escape_json(&a.dnf.metadata_error),
        a.dnf.updates.len(),
        security_updates,
        trusted_repos,
        untrusted_repos,
        a.dnf.interrupted_transactions,
        a.dnf.pending_offline_staged,
    );

    for (idx, r) in a.dnf.repos.iter().take(64).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"id\":\"{}\",\"name\":\"{}\",\"enabled\":{},\"pkgGpgCheck\":{},\"repoGpgCheck\":{},\"trustState\":\"{}\",\"trustDetail\":\"{}\",\"availablePkgs\":{},\"repoFilePath\":\"{}\",\"gpgKeys\":",
            escape_json(&r.id),
            escape_json(&r.name),
            r.enabled,
            r.pkg_gpgcheck,
            r.repo_gpgcheck,
            escape_json(r.trust_state.as_str()),
            escape_json(&r.trust_detail),
            r.available_pkgs,
            escape_json(&r.repo_file_path),
        );
        push_json_str_array(&mut j, &r.gpg_keys);
        j.push_str(",\"missingKeys\":");
        push_json_str_array(&mut j, &r.missing_key_files);
        j.push('}');
    }

    j.push_str("],\"updates\":[");
    for (idx, u) in a.dnf.updates.iter().take(120).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"name\":\"{}\",\"arch\":\"{}\",\"installedVersion\":\"{}\",\"availableVersion\":\"{}\",\"repository\":\"{}\",\"isSecurity\":{},\"advisoryId\":\"{}\",\"severity\":\"{}\"}}",
            escape_json(&u.name),
            escape_json(&u.arch),
            escape_json(&u.installed_version),
            escape_json(&u.available_version),
            escape_json(&u.repository),
            u.is_security,
            escape_json(&u.advisory_id),
            escape_json(&u.severity),
        );
    }

    j.push_str("],\"history\":[");
    for (idx, h) in a.dnf.history.iter().take(30).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"id\":{},\"commandLine\":\"{}\",\"startTime\":{},\"endTime\":{},\"status\":\"{}\",\"alteredCount\":{},\"interrupted\":{},\"actions\":",
            h.id,
            escape_json(&h.command_line),
            h.start_time,
            h.end_time,
            escape_json(&h.status),
            h.altered_count,
            h.interrupted,
        );
        push_json_str_array(&mut j, &h.actions);
        j.push('}');
    }

    j.push_str("],\"gpgKeys\":[");
    for (idx, k) in a.dnf.gpg_keys.iter().take(32).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"nevra\":\"{}\",\"summary\":\"{}\"}}",
            escape_json(&k.nevra),
            escape_json(&k.summary),
        );
    }

    let _ = write!(
        j,
        "]}},\"btrfs\":{{\"rootFstype\":\"{}\",\"isBtrfsRoot\":{},\"btrfsProgsAvailable\":{},\"btrfsProgsVersion\":\"{}\",\"snapperAvailable\":{},\"activeBootedSubvol\":\"{}\",\"layoutKind\":\"{}\",\"supportsSafeSnapshot\":{},\"readinessState\":\"{}\",\"readinessDetail\":\"{}\",\"rootFreeBytes\":{},\"rootTotalBytes\":{},\"hasUpdateSpace\":{},\"mounts\":[",
        escape_json(&a.btrfs.root_fstype),
        a.btrfs.is_btrfs_root,
        a.btrfs.btrfs_progs_available,
        escape_json(&a.btrfs.btrfs_progs_version),
        a.btrfs.snapper_available,
        escape_json(&a.btrfs.active_booted_subvol),
        escape_json(&a.btrfs.layout_kind),
        a.btrfs.supports_safe_snapshot,
        escape_json(&a.btrfs.snapshot_readiness_state),
        escape_json(&a.btrfs.snapshot_readiness_detail),
        a.btrfs.root_free_bytes,
        a.btrfs.root_total_bytes,
        a.btrfs.has_update_space,
    );

    for (idx, m) in a.btrfs.mounts.iter().take(32).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"fstype\":\"{}\",\"source\":\"{}\",\"target\":\"{}\",\"subvol\":\"{}\"}}",
            escape_json(&m.fstype),
            escape_json(&m.source),
            escape_json(&m.target),
            escape_json(&m.subvol),
        );
    }

    j.push_str("],\"subvolumes\":[");
    for (idx, sv) in a.btrfs.subvolumes.iter().take(64).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"id\":{},\"path\":\"{}\",\"isUserData\":{},\"isSnapshotDir\":{}}}",
            sv.id,
            escape_json(&sv.path),
            sv.is_user_data,
            sv.is_snapshot_dir,
        );
    }

    j.push_str("],\"snapshots\":[");
    for (idx, sp) in a.btrfs.snapshots.iter().take(64).enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(
            j,
            "{{\"id\":{},\"subvolPath\":\"{}\",\"timestamp\":\"{}\",\"description\":\"{}\",\"tool\":\"{}\",\"healthy\":{},\"pinned\":{},\"isActive\":{},\"protectsUserData\":{}}}",
            sp.id,
            escape_json(&sp.subvol_path),
            escape_json(&sp.timestamp),
            escape_json(&sp.description),
            escape_json(&sp.tool),
            sp.healthy,
            sp.pinned,
            sp.is_active,
            sp.protects_user_data,
        );
    }

    j.push_str("],\"prunableIds\":[");
    for (idx, id) in a.btrfs.prunable_snapshot_ids.iter().enumerate() {
        if idx > 0 {
            j.push(',');
        }
        let _ = write!(j, "{id}");
    }

    let _ = write!(
        j,
        "]}},\"recovery\":{{\"environmentState\":\"{}\",\"environmentDetail\":\"{}\",\"bootMode\":\"{}\",\"bootEntriesState\":\"{}\",\"bootEntriesDetail\":\"{}\",\"activeBootedSystem\":\"{}\",\"rollbackStatus\":\"{}\",\"rollbackEligible\":{},\"rollbackCandidateId\":{},\"rollbackExplanation\":\"{}\",\"instructions\":",
        escape_json(&a.recovery.recovery_environment_state),
        escape_json(&a.recovery.recovery_environment_detail),
        escape_json(&a.recovery.boot_mode),
        escape_json(&a.recovery.boot_entries_state),
        escape_json(&a.recovery.boot_entries_detail),
        escape_json(&a.recovery.active_booted_system),
        escape_json(&a.recovery.rollback_status),
        a.recovery.rollback_eligible,
        a.recovery.rollback_candidate_id,
        escape_json(&a.recovery.rollback_explanation),
    );
    push_json_str_array(&mut j, &a.recovery.recovery_instructions);
    j.push_str(",\"implementedCapabilities\":");
    push_json_str_array(&mut j, &a.recovery.implemented_capabilities);
    j.push_str(",\"plannedCapabilities\":");
    push_json_str_array(&mut j, &a.recovery.planned_capabilities);
    j.push_str("}}");
    j
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::HashMap;

    #[test]
    fn keeps_active_pinned_and_recent_healthy_snapshots() {
        let snaps = vec![
            SnapshotRecord {
                id: 1,
                version: "0.1.0".into(),
                healthy: true,
                pinned: false,
            },
            SnapshotRecord {
                id: 2,
                version: "0.1.1".into(),
                healthy: false,
                pinned: false,
            },
            SnapshotRecord {
                id: 3,
                version: "0.1.2".into(),
                healthy: true,
                pinned: true,
            },
            SnapshotRecord {
                id: 4,
                version: "0.1.3".into(),
                healthy: true,
                pinned: false,
            },
            SnapshotRecord {
                id: 5,
                version: "0.1.4".into(),
                healthy: true,
                pinned: false,
            },
        ];
        assert_eq!(select_prunable_snapshots(&snaps, 5, 3), vec![1, 2]);

        // Never delete the sole remaining working snapshot even if keep_healthy == 0.
        let single_good = vec![SnapshotRecord {
            id: 10,
            version: "0.2.0".into(),
            healthy: true,
            pinned: false,
        }];
        assert!(select_prunable_snapshots(&single_good, 99, 0).is_empty());
    }

    #[test]
    fn enforces_free_space_threshold() {
        assert!(has_sufficient_update_space(20, 100));
        assert!(!has_sufficient_update_space(10, 100));
        assert!(!has_sufficient_update_space(0, 0));
    }

    #[test]
    fn parses_dnf5_version_repos_updates_history_and_advisories() {
        let ver = "dnf5 version 5.4.8.0\nlibdnf5 version 5.4.8.0\n";
        assert_eq!(
            dnf5::parse_dnf5_version_output(ver),
            ("5.4.8.0".into(), "5.4.8.0".into())
        );

        // Repository trust cases
        assert_eq!(
            dnf5::evaluate_repo_trust(false, false, &["file:///etc/pki/rpm-gpg/key".into()], &[]).0,
            dnf5::RepoTrustState::Untrusted
        );
        assert_eq!(
            dnf5::evaluate_repo_trust(true, false, &[], &[]).0,
            dnf5::RepoTrustState::Untrusted
        );
        assert_eq!(
            dnf5::evaluate_repo_trust(
                true,
                false,
                &["file:///missing-key".into()],
                &["/missing-key".into()]
            )
            .0,
            dnf5::RepoTrustState::Untrusted
        );
        assert_eq!(
            dnf5::evaluate_repo_trust(true, true, &["file:///etc/key".into()], &[]).0,
            dnf5::RepoTrustState::Trusted
        );
        assert_eq!(
            dnf5::evaluate_repo_trust(true, false, &["file:///etc/key".into()], &[]).0,
            dnf5::RepoTrustState::PartialTrust
        );

        let adv_json = r#"[{"name":"FEDORA-2026-SEC01","type":"security","severity":"Critical","collections":[{"packages":[{"name":"openssl-libs"}]}]}]"#;
        let advs = dnf5::parse_advisories_json(adv_json);
        assert_eq!(advs.get("openssl-libs").unwrap().severity, "Critical");

        let mut installed = HashMap::new();
        installed.insert("openssl-libs".into(), "3.2.0-1.fc45".into());
        installed.insert("vim-minimal".into(), "9.1.0-1.fc45".into());

        let upg_json = r#"[{"name":"openssl-libs","arch":"x86_64","evr":"3.2.1-1.fc45","repository":"updates"},{"name":"vim-minimal","arch":"x86_64","evr":"9.1.2-1.fc45","repository":"updates"}]"#;
        let upgrades = dnf5::parse_upgrades_json(upg_json, &installed, &advs).unwrap();
        assert_eq!(upgrades.len(), 2);
        assert!(upgrades[0].is_security);
        assert_eq!(upgrades[0].installed_version, "3.2.0-1.fc45");
        assert!(!upgrades[1].is_security);

        // History interrupted transaction detection
        let hist_json = r#"[{"id":31,"command_line":"dnf5 upgrade","start_time":170000,"end_time":0,"status":"Error","altered_count":4,"actions":["Upgrade"]},{"id":30,"command_line":"dnf5 install jq","start_time":160000,"end_time":160010,"status":"Ok","altered_count":1,"actions":["Install"]}]"#;
        let hist = dnf5::parse_history_json(hist_json).unwrap();
        assert_eq!(hist.len(), 2);
        assert!(hist[0].interrupted);
        assert!(!hist[1].interrupted);
    }

    #[test]
    fn verifies_rpm_signatures_and_missing_keys() {
        let valid = dnf5::parse_rpm_signature_output(true, "pkg.rpm: digests signatures OK", "");
        assert!(valid.valid);
        assert_eq!(valid.state, "Verified");

        let nokey =
            dnf5::parse_rpm_signature_output(false, "pkg.rpm: digests SIGNATURES NOT OK", "NOKEY");
        assert!(!nokey.valid);
        assert!(nokey.missing_key);
        assert_eq!(nokey.state, "MissingKey");

        let unsigned = dnf5::parse_rpm_signature_output(true, "pkg.rpm: digests OK", "");
        assert!(!unsigned.valid);
        assert_eq!(unsigned.state, "Unsigned");

        let bad_path = dnf5::verify_rpm_file("../etc/passwd");
        assert_eq!(bad_path.state, "InvalidPath");
    }

    #[test]
    fn detects_btrfs_layouts_retention_and_rollback_safety() {
        let flat_mounts = btrfs::parse_findmnt_entries(
            "btrfs /dev/nvme0n1p3 / rw,relatime,subvol=/@\nbtrfs /dev/nvme0n1p3 /home rw,relatime,subvol=/@home\n",
        );
        let flat_subvols = btrfs::parse_btrfs_subvolume_list(
            "ID 256 gen 100 top level 5 path @\nID 257 gen 100 top level 5 path @home\nID 258 gen 102 top level 5 path @snapshots/1\n",
        );
        let (layout, active, safe, _) =
            btrfs::detect_subvolume_layout(&flat_mounts, &flat_subvols, false);
        assert_eq!(layout, "FlatSubvolAtLayout");
        assert_eq!(active, "/@");
        assert!(safe);
        assert!(flat_subvols[1].is_user_data);

        // Non-Btrfs root reports Unsupported honestly
        let ext4_mounts = btrfs::parse_findmnt_entries("ext4 /dev/sda2 / rw,relatime\n");
        let (ext_layout, _, ext_safe, _) = btrfs::detect_subvolume_layout(&ext4_mounts, &[], false);
        assert_eq!(ext_layout, "NonBtrfs");
        assert!(!ext_safe);

        // Fedora root/home without dedicated @snapshots/.snapshots container refuses unsafe nesting
        let fed_mounts = btrfs::parse_findmnt_entries(
            "btrfs /dev/sda3 / rw,relatime,subvol=/root\nbtrfs /dev/sda3 /home rw,relatime,subvol=/home\n",
        );
        let fed_subvols = btrfs::parse_btrfs_subvolume_list(
            "ID 256 gen 100 top level 5 path home\nID 257 gen 100 top level 5 path root\n",
        );
        let (fed_layout, _, fed_safe, _) =
            btrfs::detect_subvolume_layout(&fed_mounts, &fed_subvols, false);
        assert_eq!(fed_layout, "FedoraDefaultRootHome");
        assert!(!fed_safe);

        // User-data & sole healthy system snapshot protected from pruning even when keep_healthy == 0
        let mut snaps = vec![
            btrfs::ManagedSnapshotEntry {
                id: 1,
                subvol_path: "@home".into(),
                timestamp: "".into(),
                description: "User home".into(),
                tool: "btrfs-progs".into(),
                healthy: true,
                pinned: false,
                is_active: false,
                protects_user_data: true,
            },
            btrfs::ManagedSnapshotEntry {
                id: 2,
                subvol_path: "@snapshots/pre-1".into(),
                timestamp: "2026-12-01".into(),
                description: "Pre update".into(),
                tool: "btrfs-progs".into(),
                healthy: true,
                pinned: false,
                is_active: false,
                protects_user_data: false,
            },
        ];
        assert!(btrfs::select_safe_prunable_snapshot_ids(&snaps, 0).is_empty());

        // Add unhealthy snapshot #3; verify rollback refuses #3 while allowing healthy #2
        snaps.push(btrfs::ManagedSnapshotEntry {
            id: 3,
            subvol_path: "@snapshots/failed-3".into(),
            timestamp: "2026-12-02".into(),
            description: "Interrupted update".into(),
            tool: "btrfs-progs".into(),
            healthy: false,
            pinned: false,
            is_active: false,
            protects_user_data: false,
        });

        // Rollback eligibility & restore plan validation
        let btrfs_info = btrfs::BtrfsTelemetry {
            root_fstype: "btrfs".into(),
            is_btrfs_root: true,
            btrfs_progs_available: true,
            btrfs_progs_version: "btrfs-progs v7.1".into(),
            snapper_available: false,
            active_booted_subvol: "/@".into(),
            layout_kind: "FlatSubvolAtLayout".into(),
            supports_safe_snapshot: true,
            snapshot_readiness_state: "Ready".into(),
            snapshot_readiness_detail: "Ready".into(),
            root_free_bytes: 50_000,
            root_total_bytes: 100_000,
            has_update_space: true,
            mounts: flat_mounts,
            subvolumes: flat_subvols,
            snapshots: snaps,
            prunable_snapshot_ids: Vec::new(),
        };
        let dnf_info = dnf5::DnfTelemetry {
            dnf5_available: true,
            dnf5_version: "5.4.8.0".into(),
            libdnf5_version: "5.4.8.0".into(),
            status_state: "UpToDate".into(),
            status_message: "ok".into(),
            metadata_error: String::new(),
            repos: Vec::new(),
            updates: Vec::new(),
            history: Vec::new(),
            gpg_keys: Vec::new(),
            interrupted_transactions: 1,
            pending_offline_staged: false,
        };
        let (st, eligible, cand_id, exp) =
            recovery::evaluate_rollback_eligibility(&btrfs_info, &dnf_info);
        assert_eq!(st, "PlanReady");
        assert!(eligible);
        assert_eq!(cand_id, 2);
        assert!(exp.contains("interrupted"));

        // Refuse rollback targeting user-data subvolume #1 or unhealthy snapshot #3
        assert!(recovery::build_restore_plan(&btrfs_info, 1).is_err());
        assert!(recovery::build_restore_plan(&btrfs_info, 3).is_err());
        // Valid rollback plan preserves @home
        let plan = recovery::build_restore_plan(&btrfs_info, 2).unwrap();
        assert!(plan.iter().any(|l| l.contains("@home")));
    }

    #[test]
    fn regression_final_security_and_data_integrity_checks() {
        // 1. Filename spoofing & false-negative resistance in RPM signature parsing
        let spoof_unsigned = dnf5::parse_rpm_signature_output(
            true,
            "/tmp/signatures ok_unsigned.rpm: digests OK",
            "",
        );
        assert!(!spoof_unsigned.valid);
        assert_eq!(spoof_unsigned.state, "Unsigned");

        let valid_bad_name = dnf5::parse_rpm_signature_output(
            true,
            "/tmp/gstreamer1-plugins-bad-free.rpm: digests signatures OK",
            "",
        );
        assert!(valid_bad_name.valid);
        assert_eq!(valid_bad_name.state, "Verified");

        // 2. Symlink RPM path rejection (real temporary regular file vs symlink)
        let uniq = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos();
        let base = std::env::temp_dir().join(format!("nova_upd_audit_{uniq}"));
        std::fs::create_dir_all(&base).unwrap();
        let real_rpm = base.join("real.rpm");
        let link_rpm = base.join("link.rpm");
        std::fs::write(&real_rpm, b"not-a-real-rpm").unwrap();
        std::os::unix::fs::symlink(&real_rpm, &link_rpm).unwrap();
        let sym_res = dnf5::verify_rpm_file(link_rpm.to_str().unwrap());
        assert_eq!(sym_res.state, "InvalidPath");
        assert!(!sym_res.valid);
        let _ = std::fs::remove_dir_all(&base);

        // 3. Ordinary bugfix/enhancement advisories must never mark updates as security updates,
        // and multiple security advisories keep the highest severity.
        let adv_json = concat!(
            "[",
            "{\"name\":\"FEDORA-BUG-1\",\"type\":\"bugfix\",\"severity\":\"Critical\",\"collections\":[{\"packages\":[{\"name\":\"bash\"}]}]},",
            "{\"name\":\"FEDORA-SEC-1\",\"type\":\"security\",\"severity\":\"Low\",\"collections\":[{\"packages\":[{\"name\":\"openssl\"}]}]},",
            "{\"name\":\"FEDORA-SEC-2\",\"type\":\"security\",\"severity\":\"Important\",\"collections\":[{\"packages\":[{\"name\":\"openssl\"}]}]}",
            "]"
        );
        let advs = dnf5::parse_advisories_json(adv_json);
        assert!(!advs.contains_key("bash"));
        assert_eq!(advs.get("openssl").unwrap().severity, "Important");

        // 4. Malformed DNF5 check-upgrade JSON must fail closed (None), never become UpToDate.
        let empty = HashMap::new();
        let empty_adv = HashMap::new();
        assert!(dnf5::parse_upgrades_json("WARNING: corrupt json", &empty, &empty_adv).is_none());

        // 5. Deeply nested JSON recursion limit prevents stack exhaustion.
        let deep_json = format!("{}{}", "[".repeat(64), "]".repeat(64));
        assert!(json_min::parse_json(&deep_json).is_none());

        // 6. Invalid statvfs space metrics (free > total) rejected and readiness Unavailable.
        assert!(!has_sufficient_update_space(200, 100));
        let (st_invalid, _) = btrfs::evaluate_pre_update_snapshot_readiness(true, true, 200, 100);
        assert_eq!(st_invalid, "Unavailable");
        let (st_zero, _) = btrfs::evaluate_pre_update_snapshot_readiness(true, true, 0, 0);
        assert_eq!(st_zero, "Unavailable");

        // 7. Retention edge cases: 0 healthy, 1 healthy, multiple healthy snapshots.
        let zero_healthy = vec![btrfs::ManagedSnapshotEntry {
            id: 1,
            subvol_path: "@snapshots/1".into(),
            timestamp: "".into(),
            description: "failed".into(),
            tool: "btrfs".into(),
            healthy: false,
            pinned: false,
            is_active: true,
            protects_user_data: false,
        }];
        assert!(btrfs::select_safe_prunable_snapshot_ids(&zero_healthy, 2).is_empty());

        let multi_healthy = vec![
            btrfs::ManagedSnapshotEntry {
                id: 1,
                subvol_path: "@snapshots/1".into(),
                timestamp: "".into(),
                description: "old".into(),
                tool: "btrfs".into(),
                healthy: true,
                pinned: false,
                is_active: false,
                protects_user_data: false,
            },
            btrfs::ManagedSnapshotEntry {
                id: 2,
                subvol_path: "@snapshots/2".into(),
                timestamp: "".into(),
                description: "prev".into(),
                tool: "btrfs".into(),
                healthy: true,
                pinned: false,
                is_active: false,
                protects_user_data: false,
            },
            btrfs::ManagedSnapshotEntry {
                id: 3,
                subvol_path: "@".into(),
                timestamp: "".into(),
                description: "active".into(),
                tool: "btrfs".into(),
                healthy: true,
                pinned: false,
                is_active: true,
                protects_user_data: false,
            },
        ];
        assert_eq!(
            btrfs::select_safe_prunable_snapshot_ids(&multi_healthy, 2),
            vec![1]
        );
    }
}
