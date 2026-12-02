# Anaconda Web UI Branding Notes

`anaconda-webui` renders over Cockpit (`cockpit-ws`) using PatternFly v6 CSS custom properties.

- `nova-branding.css` maps Nova OS brand colors (`#0EA5E9`, `#6366F1`, `#14B8A6`) and Light/Dark surface tokens (`#F8FAFC`, `#0D1117`) into `.anaconda` and `.pf-v6-theme-dark .anaconda`.
- `logo.svg` in `/usr/share/cockpit/branding/nova/` is sourced from `branding/icons/nova-logo.svg`.
- Legacy `anaconda.conf [User Interface] custom_stylesheet` is intentionally omitted because it applies only to GTK (`anaconda-gui`) and has no effect on `anaconda-webui`.
