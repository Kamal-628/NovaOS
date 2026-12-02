# Nova OS Live ISO Base Kickstart
# Target foundation: Fedora 43+ x86_64 LiveOS with Anaconda Web UI
# Safety rule: Never includes clearpart --all or hardcoded host block devices.

lang en_US.UTF-8
keyboard us
timezone UTC
selinux --enforcing
firewall --enabled --service=mdns
services --enabled=NetworkManager
network --bootproto=dhcp --device=link --activate
bootloader --timeout=5

# LiveOS virtual root image allocation (used only by Lorax / livemedia-creator).
part / --size=10240 --fstype=ext4

%packages
@core
@standard
@hardware-support
anaconda-live
anaconda-webui
anaconda-tui
python3-blivet
btrfs-progs
cryptsetup
zram-generator
NetworkManager
%end

%post --erroronfail
# LiveOS image defaults only; never runs destructive disk operations.
systemctl enable NetworkManager.service || true
%end
