//! Path and restore validation helpers for Nova OS backup daemon (`nova-backupd`).

pub fn is_safe_restore_destination(path: &str) -> bool {
    if !path.starts_with('/') {
        return false;
    }
    if path.split('/').any(|seg| seg == "..") {
        return false;
    }
    !matches!(
        path,
        "/" | "/boot" | "/usr" | "/etc" | "/proc" | "/sys" | "/dev"
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rejects_traversal_and_system_roots() {
        assert!(!is_safe_restore_destination("/"));
        assert!(!is_safe_restore_destination("/usr"));
        assert!(!is_safe_restore_destination("/home/user/../etc"));
        assert!(!is_safe_restore_destination("relative/path"));
        assert!(is_safe_restore_destination("/home/samuel/Documents"));
    }
}
