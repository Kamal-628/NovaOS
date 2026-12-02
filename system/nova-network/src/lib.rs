//! Network and firewall zone descriptors for Nova OS.

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FirewallZone {
    Public,
    Home,
    Trusted,
}

pub fn allow_novadrop_mdns(zone: FirewallZone) -> bool {
    matches!(zone, FirewallZone::Home | FirewallZone::Trusted)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn blocks_mdns_on_public_networks() {
        assert!(!allow_novadrop_mdns(FirewallZone::Public));
        assert!(allow_novadrop_mdns(FirewallZone::Home));
    }
}
