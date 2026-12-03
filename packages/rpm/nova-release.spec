Name:           nova-release
Version:        0.1.0
Release:        1%{?dist}
Summary:        Nova OS distribution release identity and DNF repository metadata
License:        GPL-3.0-or-later
URL:            https://github.com/novaos/NovaOS
BuildArch:      noarch

Source0:        %{name}-%{version}.tar.gz

Provides:       system-release
Provides:       system-release(%{version})
Requires:       fedora-repos

%description
Distribution release identification and system preset defaults for Nova OS
derived from Fedora Linux x86_64.

%prep
%autosetup -n %{name}-%{version}

%build
# Metadata-only package

%install
install -d -m 0755 %{buildroot}%{_prefix}/lib/os-release.d
install -d -m 0755 %{buildroot}%{_prefix}/lib/systemd/user-preset
cat > %{buildroot}%{_prefix}/lib/os-release.d/nova-os-release <<'EOF'
NAME="Nova OS"
VERSION="0.1 (Tahoe Foundation)"
ID=nova
ID_LIKE="fedora"
VERSION_ID=0.1
PRETTY_NAME="Nova OS 0.1 (Fedora x86_64 Foundation)"
HOME_URL="https://github.com/novaos/NovaOS"
EOF

cat > %{buildroot}%{_prefix}/lib/systemd/user-preset/80-nova-session.preset <<'EOF'
enable nova-shell.service
enable nova-backup-daemon.service
enable nova-performance-daemon.service
enable nova-security-daemon.service
enable nova-updater-daemon.service
EOF

%files
%{_prefix}/lib/os-release.d/nova-os-release
%{_prefix}/lib/systemd/user-preset/80-nova-session.preset

%changelog
* Thu Dec 03 2026 Nova OS Engineering <releng@novaos.example.org> - 0.1.0-1
- Separate nova-release identity and user-preset ownership from nova-installer-config
