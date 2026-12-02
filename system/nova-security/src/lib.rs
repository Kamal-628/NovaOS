//! Sandbox and XDG Portal permission policy descriptors for Nova OS.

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

#[cfg(test)]
mod tests {
    use super::*;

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
}
