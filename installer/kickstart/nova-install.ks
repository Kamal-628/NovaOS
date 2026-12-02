# Nova OS Target Installation Kickstart Template
# Target foundation: Fedora 43+ x86_64
# Aligns Anaconda storage output with Nova OS Btrfs snapshot layout (@root, @home, @var_log, @snapshots).
#
# SAFETY INVARIANTS:
# - NO `clearpart --all` default (never silently wipe host or dual-boot storage).
# - NO hardcoded `/dev/sda` or `/dev/nvme0n1` target devices.
# - Production installations select target disks and passphrases interactively via Anaconda Web UI.
# - For automated encrypted VM testing, inject LUKS2 parameters interactively or via ephemeral test wrapper.

lang en_US.UTF-8
keyboard us
timezone UTC
selinux --enforcing
firewall --enabled
network --bootproto=dhcp --device=link --activate
bootloader --location=mbr --append="rhgb quiet"
firstboot --enable

# Partition layout without hardcoded --ondisk or clearpart --all:
# reqpart reserves BIOS Boot / PReP when required by firmware automatically.
reqpart
part /boot/efi --fstype="efi" --size=600 --fsoptions="umask=0077,shortname=winnt"
part /boot --fstype="ext4" --size=1024
part btrfs.nova --fstype="btrfs" --size=20480 --grow

# Btrfs pool and Nova OS subvolumes (compression configured via nova-installer.conf zstd:1)
btrfs none --label=nova_sys btrfs.nova
btrfs / --subvol --name=@root LABEL=nova_sys
btrfs /home --subvol --name=@home LABEL=nova_sys
btrfs /var/log --subvol --name=@var_log LABEL=nova_sys
btrfs /.snapshots --subvol --name=@snapshots LABEL=nova_sys

%packages
@core
@standard
btrfs-progs
cryptsetup
zram-generator
NetworkManager
%end
