//! Snapshot metadata and retention logic for Nova OS transactional updates.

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
    let mut healthy_kept = 0usize;
    let mut prunable = Vec::new();

    for snap in snapshots.iter().rev() {
        if snap.id == active_id || snap.pinned {
            if snap.healthy {
                healthy_kept += 1;
            }
            continue;
        }
        if snap.healthy && healthy_kept < keep_healthy {
            healthy_kept += 1;
            continue;
        }
        prunable.push(snap.id);
    }
    prunable.reverse();
    prunable
}

/// Enforces minimum 15% free root space before staging offline DNF5 updates.
pub fn has_sufficient_update_space(free_bytes: u64, total_bytes: u64) -> bool {
    if total_bytes == 0 {
        return false;
    }
    free_bytes.saturating_mul(100) / total_bytes >= 15
}

#[cfg(test)]
mod tests {
    use super::*;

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
    }

    #[test]
    fn enforces_free_space_threshold() {
        assert!(has_sufficient_update_space(20, 100));
        assert!(!has_sufficient_update_space(10, 100));
        assert!(!has_sufficient_update_space(0, 0));
    }
}
