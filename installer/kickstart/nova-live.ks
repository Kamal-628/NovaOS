# Nova OS Live ISO Base Kickstart
# Target foundation: Fedora 43+ x86_64 LiveOS with KWin Wayland + nova-shell + Anaconda Web UI
# Safety rule: Never includes clearpart --all, hardcoded secrets, or hardcoded host block devices.

lang en_US.UTF-8
keyboard us
timezone UTC
selinux --enforcing
firewall --enabled --service=mdns
services --enabled=NetworkManager,sddm,firewalld,power-profiles-daemon,polkit,livesys,livesys-late
network --bootproto=dhcp --device=link --activate
bootloader --timeout=5
# Required for non-interactive Anaconda exit (--cmdline --dirinstall) so ProgressSpoke does not block.
# Safe on host: Anaconda skips reboot/poweroff when conf.system.can_reboot is False (--dirinstall).
shutdown
# Satisfies Anaconda --cmdline mandatory account spoke with no password secret; livesys manages liveuser on rd.live.image boots.
rootpw --lock

# LiveOS virtual root image allocation (used only by Lorax / livemedia-creator).
part / --size=12288 --fstype=ext4

%packages
@core
@standard
@hardware-support
kernel
dracut-live
dracut-squash
squashfs-tools
livesys-scripts
grub2-efi-x64-cdboot
shim-x64
grub2-tools-efi
grub2-pc
grub2-pc-modules
efibootmgr
sddm
sddm-wayland-generic
kwin-wayland
xorg-x11-server-Xwayland
spice-vdagent
qt6-qtbase
qt6-qtdeclarative
qt6-qtsvg
qt6-qtwayland
polkit
dbus-daemon
dnf5
power-profiles-daemon
firewalld
anaconda-live
anaconda-webui
anaconda-tui
python3-blivet
btrfs-progs
cryptsetup
zram-generator
NetworkManager
nova-release
nova-design-system
nova-shell
nova-apps
nova-daemons
nova-selinux
nova-installer-config
%end

%post --erroronfail
# LiveOS image defaults only; never runs destructive disk operations.
cat <<'EOF' > /etc/dracut.conf.d/90-nova-live.conf
# Nova OS LiveOS + LUKS2 + Btrfs Dracut drop-in (preserves Lorax DRACUT_DEFAULT)
hostonly="no"
early_microcode="no"
add_dracutmodules+=" livenet dmsquash-live dmsquash-live-ntfs convertfs pollcdrom qemu qemu-net crypt btrfs systemd-initrd "
add_drivers+=" squashfs isofs loop overlay "
compress="xz"
EOF
install -d -m 0755 /var/lib/livesys
cat <<'EOF' > /var/lib/livesys/livesys-session-extra
# Nova OS Live-only runtime setup sourced by /usr/libexec/livesys/livesys-main
# (executed strictly Before=display-manager.service / sddm.service and only when rd.live.image boots).
grep -qE '(^|[[:space:]])rd\.live\.image([[:space:]=]|$)' /proc/cmdline || return 0 2>/dev/null || exit 0
id liveuser >/dev/null 2>&1 || return 0 2>/dev/null || exit 0

install -d -m 0755 /etc/sddm.conf.d
cat > /etc/sddm.conf.d/99-nova-live-autologin.conf <<'SDDM_EOF'
[Autologin]
User=liveuser
Session=nova-wayland.desktop
Relogin=false
SDDM_EOF
chmod 0644 /etc/sddm.conf.d/99-nova-live-autologin.conf
if command -v restorecon >/dev/null 2>&1; then
    restorecon -F /etc/sddm.conf.d/99-nova-live-autologin.conf >/dev/null 2>&1 || :
fi

mkdir -p /home/liveuser/.config /home/liveuser/.local/share/applications /home/liveuser/Desktop
cat > /home/liveuser/.config/kwinrc <<'KWINRC_EOF'
[Wayland]
FollowLocale1=true
KWINRC_EOF

if [ -f /usr/share/applications/liveinst.desktop ]; then
    cp /usr/share/applications/liveinst.desktop /home/liveuser/.local/share/applications/liveinst.desktop
    sed -i 's/NoDisplay=true/NoDisplay=false/' /home/liveuser/.local/share/applications/liveinst.desktop
    chmod +x /home/liveuser/.local/share/applications/liveinst.desktop
    cp -a /home/liveuser/.local/share/applications/liveinst.desktop /home/liveuser/Desktop/
fi
EOF
chmod 0755 /var/lib/livesys/livesys-session-extra
if command -v systemd-tmpfiles >/dev/null 2>&1 && [ -f /usr/lib/tmpfiles.d/spice-vdagentd.conf ]; then
    systemd-tmpfiles --create spice-vdagentd.conf || true
fi
systemctl set-default graphical.target || true
systemctl enable sddm.service || true
systemctl enable NetworkManager.service || true
systemctl enable firewalld.service || true
systemctl enable power-profiles-daemon.service || true
systemctl enable polkit.service || true
%end
