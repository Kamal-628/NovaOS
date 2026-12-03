#!/usr/bin/env bash
# Boots and verifies a Nova OS Live ISO inside an isolated QEMU/KVM + OVMF virtual machine
# backed exclusively by an ephemeral temporary QCOW2 disk image (never host block devices),
# with SPICE / qemu-vdagent virtio-serial clipboard sharing support.
set -euo pipefail

ISO_PATH=""
DISK_SIZE_GB="24"
MEMORY_MIB="3072"
SMP_CPUS="2"
DISPLAY_MODE="gtk"
SPICE_PORT="5900"
CLIPBOARD_SHARING=1
DRY_RUN=0
PRINT_CMD=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --iso) ISO_PATH="${2:-}"; shift 2 ;;
        --disk-gb) DISK_SIZE_GB="${2:-24}"; shift 2 ;;
        --memory) MEMORY_MIB="${2:-3072}"; shift 2 ;;
        --smp) SMP_CPUS="${2:-2}"; shift 2 ;;
        --display) DISPLAY_MODE="${2:-gtk}"; shift 2 ;;
        --spice-port) SPICE_PORT="${2:-5900}"; shift 2 ;;
        --no-clipboard) CLIPBOARD_SHARING=0; shift ;;
        --print-cmd) PRINT_CMD=1; shift ;;
        --dry-run) DRY_RUN=1; shift ;;
        -h|--help)
            cat <<'EOF'
Usage: test-iso-qemu.sh --iso <path-to-iso> [options]

Options:
  --disk-gb <N>                  Ephemeral QCOW2 disk size in GiB (default: 24)
  --memory <MiB>                 Guest RAM in MiB (default: 3072)
  --smp <N>                      Guest vCPU count (default: 2)
  --display <gtk|spice|spice-app|none>
                                 QEMU display backend (default: gtk)
                                   gtk      : QEMU GTK window with built-in qemu-vdagent clipboard
                                   spice    : SPICE server on localhost:--spice-port (use remote-viewer)
                                   spice-app: Auto-launch system SPICE viewer app (remote-viewer)
                                   none     : Headless serial console only
  --spice-port <port>            TCP port on 127.0.0.1 for --display spice (default: 5900)
  --no-clipboard                 Disable virtio-serial vdagent clipboard sharing
  --print-cmd                    Print planned QEMU command (also implied by --dry-run)
  --dry-run                      Validate host QEMU/OVMF configuration without booting
EOF
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

case "${DISPLAY_MODE}" in
    gtk|spice|spice-app|none) ;;
    *)
        echo "ERROR: Unsupported --display '${DISPLAY_MODE}' (expected gtk, spice, spice-app, or none)." >&2
        exit 2
        ;;
esac

for num_arg in "${DISK_SIZE_GB}" "${MEMORY_MIB}" "${SMP_CPUS}" "${SPICE_PORT}"; do
    if ! [[ "${num_arg}" =~ ^[1-9][0-9]*$ ]]; then
        echo "ERROR: Expected positive integer numeric option, got '${num_arg}'." >&2
        exit 2
    fi
done

if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "ERROR: qemu-system-x86_64 is not installed." >&2
    exit 127
fi

OVMF_CODE=""
for cand in \
    /usr/share/edk2/ovmf/OVMF_CODE.fd \
    /usr/share/OVMF/OVMF_CODE.fd \
    /usr/share/edk2/ovmf/OVMF_CODE_4M.qcow2; do
    if [[ -f "${cand}" ]]; then
        OVMF_CODE="${cand}"
        break
    fi
done

CLIPBOARD_BACKEND="disabled"
CLIPBOARD_ARGS=()
DISPLAY_ARGS=()

if [[ "${DISPLAY_MODE}" == "none" ]]; then
    DISPLAY_ARGS=(-display none)
elif [[ "${DISPLAY_MODE}" == "gtk" ]]; then
    DISPLAY_ARGS=(-display gtk)
    if [[ "${CLIPBOARD_SHARING}" -eq 1 ]]; then
        CLIPBOARD_BACKEND="qemu-vdagent"
        CLIPBOARD_ARGS=(
            -device virtio-serial-pci
            -chardev "qemu-vdagent,id=vdagent,name=vdagent,clipboard=on"
            -device "virtserialport,chardev=vdagent,name=com.redhat.spice.0"
        )
    fi
elif [[ "${DISPLAY_MODE}" == "spice" ]]; then
    DISPLAY_ARGS=(
        -display none
        -spice "port=${SPICE_PORT},addr=127.0.0.1,disable-ticketing=on"
    )
    if [[ "${CLIPBOARD_SHARING}" -eq 1 ]]; then
        CLIPBOARD_BACKEND="spicevmc"
        CLIPBOARD_ARGS=(
            -device virtio-serial-pci
            -chardev "spicevmc,id=vdagent,name=vdagent"
            -device "virtserialport,chardev=vdagent,name=com.redhat.spice.0"
        )
    fi
elif [[ "${DISPLAY_MODE}" == "spice-app" ]]; then
    DISPLAY_ARGS=(-display spice-app)
    if [[ "${CLIPBOARD_SHARING}" -eq 1 ]]; then
        CLIPBOARD_BACKEND="spicevmc"
        CLIPBOARD_ARGS=(
            -device virtio-serial-pci
            -chardev "spicevmc,id=vdagent,name=vdagent"
            -device "virtserialport,chardev=vdagent,name=com.redhat.spice.0"
        )
    fi
fi

KVM_ARGS=()
if [[ -r /dev/kvm && -w /dev/kvm ]]; then
    KVM_ARGS=(-enable-kvm -cpu host)
else
    KVM_ARGS=(-cpu qemu64)
fi

build_qemu_cmd() {
    local disk_path="$1"
    local iso_arg="$2"
    QEMU_CMD=(
        qemu-system-x86_64
        "${KVM_ARGS[@]}"
        -m "${MEMORY_MIB}"
        -smp "${SMP_CPUS}"
        -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}"
        -drive "file=${disk_path},if=virtio,format=qcow2"
        -cdrom "${iso_arg}"
        -boot order=d
        -vga virtio
        "${DISPLAY_ARGS[@]}"
        ${CLIPBOARD_ARGS[@]+"${CLIPBOARD_ARGS[@]}"}
        -serial stdio
    )
}

if [[ "${DRY_RUN}" -eq 1 ]]; then
    echo "[test-iso-qemu] QEMU binary : $(command -v qemu-system-x86_64)"
    echo "[test-iso-qemu] OVMF CODE   : ${OVMF_CODE:-MISSING}"
    echo "[test-iso-qemu] Target ISO  : ${ISO_PATH:-<not specified>}"
    echo "[test-iso-qemu] Display     : ${DISPLAY_MODE}"
    echo "[test-iso-qemu] Clipboard   : ${CLIPBOARD_BACKEND}"
    if [[ "${CLIPBOARD_BACKEND}" != "disabled" ]]; then
        echo "[test-iso-qemu] Virtio Port : com.redhat.spice.0"
    fi
    if [[ "${DISPLAY_MODE}" == "spice" ]]; then
        echo "[test-iso-qemu] Host Viewer : remote-viewer spice://127.0.0.1:${SPICE_PORT}"
    fi
    if [[ "${PRINT_CMD}" -eq 1 ]]; then
        build_qemu_cmd "/tmp/nova-vm-target.qcow2" "${ISO_PATH:-build/iso-v2/NovaOS-Live-x86_64.iso}"
        printf '[test-iso-qemu] Command     :'
        printf ' %q' "${QEMU_CMD[@]}"
        printf '\n'
    fi
    exit 0
fi

if [[ -z "${ISO_PATH}" || ! -f "${ISO_PATH}" ]]; then
    echo "ERROR: Live ISO file does not exist: '${ISO_PATH}'. Run iso/scripts/build-live-iso.sh first." >&2
    exit 2
fi
if [[ -z "${OVMF_CODE}" ]]; then
    echo "ERROR: OVMF UEFI firmware image not found under /usr/share/edk2/ovmf or /usr/share/OVMF." >&2
    exit 2
fi
if ! command -v qemu-img >/dev/null 2>&1; then
    echo "ERROR: qemu-img is required to create an ephemeral QCOW2 virtual disk." >&2
    exit 2
fi

TMP_VM_DIR="$(mktemp -d /tmp/nova-qemu-vm.XXXXXX)"
cleanup() {
    rm -rf "${TMP_VM_DIR}"
}
trap cleanup EXIT

EPHEMERAL_DISK="${TMP_VM_DIR}/nova-vm-target.qcow2"
qemu-img create -f qcow2 "${EPHEMERAL_DISK}" "${DISK_SIZE_GB}G" >/dev/null

build_qemu_cmd "${EPHEMERAL_DISK}" "${ISO_PATH}"

if [[ "${DISPLAY_MODE}" == "spice" ]]; then
    echo "[test-iso-qemu] SPICE server listening on 127.0.0.1:${SPICE_PORT}"
    echo "[test-iso-qemu] Connect with: remote-viewer spice://127.0.0.1:${SPICE_PORT}"
fi
if [[ "${PRINT_CMD}" -eq 1 ]]; then
    printf '[test-iso-qemu] Command:'
    printf ' %q' "${QEMU_CMD[@]}"
    printf '\n'
fi

exec "${QEMU_CMD[@]}"
