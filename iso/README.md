# Nova OS Live ISO (`iso/`)

Live ISO composition, UEFI bootloader, Dracut LUKS2+Btrfs configuration, and QEMU/OVMF test tooling (see [ADR-0005](../docs/decisions/ADR-0005-iso-build-system.md)):

- `grub/nova-grub.cfg` — UEFI GRUB2 LiveOS boot configuration.
- `dracut/90-nova-live.conf` — Initramfs configuration ensuring portable `hostonly="no"` LiveOS (`dmsquash-live`, `livenet`, `pollcdrom`, `qemu`, `qemu-net`) plus `crypt`, `btrfs`, and `systemd-initrd`.
- `scripts/build-live-iso.sh` — `livemedia-creator` / Lorax composition entrypoint for `installer/kickstart/nova-live.ks`.
- `scripts/verify-live-iso.sh` — Read-only Live ISO GRUB and `initrd.img` regression verifier.
- `scripts/test-iso-qemu.sh` — Non-destructive QEMU/KVM + OVMF virtual machine test runner backed solely by an ephemeral QCOW2 disk image, with `qemu-vdagent` (for `-display gtk`) and SPICE (`spicevmc` / `com.redhat.spice.0` for `remote-viewer` / `--display spice`) clipboard sharing.

## QEMU Clipboard Sharing

- Inside the Live ISO (`installer/kickstart/nova-live.ks`), `spice-vdagent` and `xorg-x11-server-Xwayland` are installed; `udev` (`70-spice-vdagentd.rules`) socket-activates `spice-vdagentd.socket` when `/dev/virtio-ports/com.redhat.spice.0` is attached, `kwin_wayland --xwayland` bridges X11/Wayland clipboards, `ShellController` launches `spice-vdagent -x`, and `NovaWaylandServer` (`setRetainedSelectionEnabled(true)`) forwards outer clipboard updates to nested Wayland apps such as `nova-terminal`.
- **Host viewer modes:**
  - `./iso/scripts/test-iso-qemu.sh --iso <path-to-iso> --display gtk`: Uses QEMU's built-in `qemu-vdagent` chardev for direct host <-> guest clipboard sharing inside the QEMU GTK window.
  - `./iso/scripts/test-iso-qemu.sh --iso <path-to-iso> --display spice`: Exposes SPICE on `127.0.0.1:5900` with `spicevmc` (`com.redhat.spice.0`); connect from the host using `remote-viewer spice://127.0.0.1:5900` (requires `virt-viewer` installed on the host).
