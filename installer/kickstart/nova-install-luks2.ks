# Nova OS Encrypted Workstation Installation Kickstart Template (LUKS2 + Btrfs)
# Target foundation: Fedora 43+ x86_64
#
# SAFETY INVARIANTS:
# - NO `clearpart --all` default (never silently wipe host or dual-boot storage).
# - NO hardcoded `/dev/sda`, `/dev/nvme0n1`, or `--ondisk=` target devices.
# - NO hardcoded `--passphrase=` or password secret in repository files; passphrase is prompted
#   interactively by Anaconda Web UI or supplied only by an ephemeral local VM harness.

lang en_US.UTF-8
keyboard us
timezone UTC
selinux --enforcing
firewall --enabled
network --bootproto=dhcp --device=link --activate
bootloader --location=mbr --append="rhgb quiet"
firstboot --enable

reqpart
part /boot/efi --fstype="efi" --size=600 --fsoptions="umask=0077,shortname=winnt"
part /boot --fstype="ext4" --size=1024
part btrfs.nova --fstype="btrfs" --size=20480 --grow --encrypted --luks-version=luks2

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
novaos
%end
