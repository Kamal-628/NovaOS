Name:           novaos
Version:        0.1.0
Release:        1%{?dist}
Summary:        Nova OS Desktop Environment, Native Applications, and Security Daemons
License:        GPL-3.0-or-later AND Apache-2.0
URL:            https://github.com/novaos/NovaOS
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.22
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  cargo
BuildRequires:  rust
BuildRequires:  openssl-devel
BuildRequires:  checkpolicy
BuildRequires:  policycoreutils
BuildRequires:  systemd-rpm-macros
BuildRequires:  qt6-qtbase-devel >= 6.5
BuildRequires:  qt6-qtdeclarative-devel >= 6.5
BuildRequires:  qt6-qtsvg-devel >= 6.5
BuildRequires:  qt6-qtwayland-devel >= 6.5
BuildRequires:  wayland-devel

Requires:       nova-design-system = %{version}-%{release}
Requires:       nova-shell = %{version}-%{release}
Requires:       nova-apps = %{version}-%{release}
Requires:       nova-daemons = %{version}-%{release}
Requires:       nova-selinux = %{version}-%{release}

%description
Nova OS meta-package pulling in the Nova Design System, Wayland Desktop Shell,
native Qt6/QML application suite, D-Bus/Polkit security daemons, and SELinux policy.

%package -n nova-design-system
Summary:        Nova Design System QML modules, AppKit runtime, branding, and icons
Requires:       qt6-qtbase-gui >= 6.5
Requires:       qt6-qtdeclarative >= 6.5
Requires:       qt6-qtsvg >= 6.5
Requires:       hicolor-icon-theme

%description -n nova-design-system
Shared Nova.DesignSystem and Nova.AppKit QML modules, Nova themes, wallpapers,
scalable icons, brand tokens, and system documentation.

%package -n nova-shell
Summary:        Nova OS Wayland Desktop Shell and SDDM/KWin session integration
Requires:       nova-design-system = %{version}-%{release}
Requires:       qt6-qtwayland >= 6.5
Requires:       kwin-wayland
Requires:       sddm
Requires:       dbus-daemon
Requires:       systemd

%description -n nova-shell
Provides nova-shell, Nova.Dock, Nova.Launchpad, Nova.Shell QML modules, the
nova-wayland-session launcher, systemd user units, and SDDM Wayland drop-in.

%package -n nova-apps
Summary:        Nova OS native Qt6/QML desktop applications
Requires:       nova-design-system = %{version}-%{release}
Requires:       nova-daemons = %{version}-%{release}
Requires:       NetworkManager
Requires:       bluez
Requires:       poppler-utils

%description -n nova-apps
Includes nova-finder, nova-settings, nova-terminal, nova-preview, nova-backup,
nova-performance, nova-security, and nova-updater desktop applications.

%package -n nova-daemons
Summary:        Nova OS D-Bus services, Rust system workers, and Polkit policies
Requires:       dbus-common
Requires:       polkit
Requires:       systemd
Requires:       dnf5
Requires:       rpm
Requires:       btrfs-progs
Requires:       firewalld
Requires:       power-profiles-daemon

%description -n nova-daemons
Provides the unprivileged session D-Bus daemons and Rust inspection/backup
workers along with D-Bus activation files, bus policies, Polkit actions, and
tmpfiles.d configuration.

%package -n nova-selinux
Summary:        Modular SELinux policy definitions for Nova OS components
BuildArch:      noarch
Requires(post): policycoreutils
Requires(postun): policycoreutils

%description -n nova-selinux
Modular SELinux type enforcement and file-context policy package for Nova OS
binaries and runtime directories.

%package -n nova-installer-config
Summary:        Nova OS Anaconda Web UI branding, profile, and storage defaults
BuildArch:      noarch
Requires:       anaconda-live
Requires:       anaconda-webui
Requires:       python3-blivet

%description -n nova-installer-config
Configures Anaconda conf.d, profile.d, PatternFly Cockpit branding CSS, and the
loopback-restricted nova-webui-opener for Nova OS LiveOS installation media.

%prep
%autosetup -n %{name}-%{version}

%build
%cmake -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DNOVA_USE_BUILD_TREE_PATHS=OFF \
    -DNOVA_INSTALL_DEVEL=OFF \
    -DNOVA_BUILD_TESTS=OFF \
    -DCMAKE_INSTALL_DOCDIR=%{_docdir}/%{name}
%cmake_build

cargo build --manifest-path system/Cargo.toml --release --locked --offline \
    --jobs %{?_smp_build_ncpus:%{_smp_build_ncpus}}%{!?_smp_build_ncpus:2} \
    -p nova-backup -p nova-performance -p nova-security -p nova-updater

%install
%cmake_install
install -d -m 0755 %{buildroot}%{_bindir}
for worker in nova-backupd nova-perfd nova-securityd nova-updaterd; do
    install -m 0755 "system/target/release/${worker}" "%{buildroot}%{_bindir}/${worker}"
done

%post -n nova-shell
%systemd_user_post nova-shell.service nova-kwin-wayland.service nova-session.target

%preun -n nova-shell
%systemd_user_preun nova-shell.service nova-kwin-wayland.service nova-session.target

%post -n nova-daemons
%tmpfiles_create %{_tmpfilesdir}/novaos.conf
%systemd_user_post nova-backup-daemon.service nova-performance-daemon.service nova-security-daemon.service nova-updater-daemon.service

%preun -n nova-daemons
%systemd_user_preun nova-backup-daemon.service nova-performance-daemon.service nova-security-daemon.service nova-updater-daemon.service

%post -n nova-selinux
if [ -f "%{_datadir}/selinux/packages/nova/nova_os.pp" ]; then
    /usr/sbin/semodule -i "%{_datadir}/selinux/packages/nova/nova_os.pp" >/dev/null 2>&1 || :
fi
/usr/sbin/restorecon -R %{_bindir}/nova-* %{_libexecdir}/anaconda/nova-webui-opener /run/novaos /var/lib/novaos /var/log/novaos >/dev/null 2>&1 || :

%postun -n nova-selinux
if [ "$1" -eq 0 ]; then
    /usr/sbin/semodule -r nova_os >/dev/null 2>&1 || :
fi

%files

%files -n nova-design-system
%dir %{_libdir}/qt6/qml/Nova
%{_libdir}/qt6/qml/Nova/DesignSystem/
%{_libdir}/qt6/qml/Nova/AppKit/
%dir %{_datadir}/novaos
%{_datadir}/novaos/brand-tokens.json
%{_datadir}/novaos/wallpapers/
%{_datadir}/icons/hicolor/scalable/apps/*.svg
%{_docdir}/%{name}/

%files -n nova-shell
%attr(0755,root,root) %{_bindir}/nova-shell
%attr(0755,root,root) %{_bindir}/nova-wayland-session
%{_libdir}/qt6/qml/Nova/Dock/
%{_libdir}/qt6/qml/Nova/Launchpad/
%{_libdir}/qt6/qml/Nova/Shell/
%{_datadir}/wayland-sessions/nova-wayland.desktop
%{_datadir}/dbus-1/services/org.novaos.Shell1.service
%{_userunitdir}/nova-shell.service
%{_userunitdir}/nova-kwin-wayland.service
%{_userunitdir}/nova-session.target
%dir %{_prefix}/lib/sddm
%dir %{_prefix}/lib/sddm/sddm.conf.d
%{_prefix}/lib/sddm/sddm.conf.d/90-nova-wayland.conf

%files -n nova-apps
%attr(0755,root,root) %{_bindir}/nova-backup
%attr(0755,root,root) %{_bindir}/nova-finder
%attr(0755,root,root) %{_bindir}/nova-performance
%attr(0755,root,root) %{_bindir}/nova-preview
%attr(0755,root,root) %{_bindir}/nova-security
%attr(0755,root,root) %{_bindir}/nova-settings
%attr(0755,root,root) %{_bindir}/nova-terminal
%attr(0755,root,root) %{_bindir}/nova-updater
%{_libdir}/qt6/qml/Nova/Backup/
%{_libdir}/qt6/qml/Nova/Finder/
%{_libdir}/qt6/qml/Nova/Performance/
%{_libdir}/qt6/qml/Nova/Preview/
%{_libdir}/qt6/qml/Nova/Security/
%{_libdir}/qt6/qml/Nova/Settings/
%{_libdir}/qt6/qml/Nova/Terminal/
%{_libdir}/qt6/qml/Nova/Updater/
%{_datadir}/applications/nova-backup.desktop
%{_datadir}/applications/nova-finder.desktop
%{_datadir}/applications/nova-performance.desktop
%{_datadir}/applications/nova-preview.desktop
%{_datadir}/applications/nova-security.desktop
%{_datadir}/applications/nova-settings.desktop
%{_datadir}/applications/nova-terminal.desktop
%{_datadir}/applications/nova-updater.desktop
%{_datadir}/dbus-1/services/org.novaos.Settings1.service

%files -n nova-daemons
%attr(0755,root,root) %{_bindir}/nova-backup-daemon
%attr(0755,root,root) %{_bindir}/nova-backupd
%attr(0755,root,root) %{_bindir}/nova-performance-daemon
%attr(0755,root,root) %{_bindir}/nova-perfd
%attr(0755,root,root) %{_bindir}/nova-security-daemon
%attr(0755,root,root) %{_bindir}/nova-securityd
%attr(0755,root,root) %{_bindir}/nova-updater-daemon
%attr(0755,root,root) %{_bindir}/nova-updaterd
%{_datadir}/dbus-1/services/org.novaos.Backup1.service
%{_datadir}/dbus-1/services/org.novaos.Performance1.service
%{_datadir}/dbus-1/services/org.novaos.Security1.service
%{_datadir}/dbus-1/services/org.novaos.Updater1.service
%{_datadir}/dbus-1/session.d/org.novaos.Daemons.conf
%{_datadir}/dbus-1/system.d/org.novaos.SystemReservation.conf
%{_datadir}/polkit-1/actions/org.novaos.backup.policy
%{_datadir}/polkit-1/actions/org.novaos.performance.policy
%{_datadir}/polkit-1/actions/org.novaos.security.policy
%{_datadir}/polkit-1/actions/org.novaos.updater.policy
%{_userunitdir}/nova-backup-daemon.service
%{_userunitdir}/nova-performance-daemon.service
%{_userunitdir}/nova-security-daemon.service
%{_userunitdir}/nova-updater-daemon.service
%{_tmpfilesdir}/novaos.conf

%files -n nova-selinux
%dir %{_datadir}/selinux/packages/nova
%{_datadir}/selinux/packages/nova/nova_os.te
%{_datadir}/selinux/packages/nova/nova_os.fc
%{_datadir}/selinux/packages/nova/nova_os.pp

%files -n nova-installer-config
%config(noreplace) %{_sysconfdir}/anaconda/conf.d/90-nova-installer.conf
%config(noreplace) %{_sysconfdir}/anaconda/profile.d/nova.conf
%attr(0755,root,root) %{_libexecdir}/anaconda/nova-webui-opener
%dir %{_datadir}/novaos/installer
%{_datadir}/novaos/installer/install-profiles.json
%dir %{_datadir}/cockpit/branding/nova
%{_datadir}/cockpit/branding/nova/branding.css
%{_datadir}/cockpit/branding/nova/logo.svg

%changelog
* Thu Dec 03 2026 Nova OS Engineering <releng@novaos.example.org> - 0.1.0-1
- Initial modular Fedora RPM specification for Phase 8.2B-2 Nova OS components
