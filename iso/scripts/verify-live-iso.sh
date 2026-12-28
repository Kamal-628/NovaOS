#!/usr/bin/env bash
# Read-only regression verifier for Nova OS Live ISO images and initramfs archives.
# Fails non-zero if essential LiveOS Dracut modules, cmdline hooks, GRUB args, or kernel drivers are missing.
set -euo pipefail

ISO_PATH=""
INITRAMFS_PATH=""
EXPECTED_LABEL="NOVAOS_LIVE"
EXPECT_DEFAULT_ENTRY=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --iso) ISO_PATH="${2:-}"; shift 2 ;;
        --initramfs) INITRAMFS_PATH="${2:-}"; shift 2 ;;
        --label) EXPECTED_LABEL="${2:-NOVAOS_LIVE}"; shift 2 ;;
        --expect-default-entry) EXPECT_DEFAULT_ENTRY="${2:-}"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 (--iso <path-to-iso> | --initramfs <path-to-initrd>) [--label <VOL_ID>] [--expect-default-entry <N>]"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

if [[ -z "${ISO_PATH}" && -z "${INITRAMFS_PATH}" ]]; then
    echo "ERROR: Specify --iso <path> or --initramfs <path>." >&2
    exit 2
fi
if ! command -v lsinitrd >/dev/null 2>&1; then
    echo "ERROR: lsinitrd is required to inspect initramfs contents." >&2
    exit 127
fi

WORK_DIR="$(mktemp -d /tmp/nova-verify-iso.XXXXXX)"
cleanup() {
    rm -rf "${WORK_DIR}"
}
trap cleanup EXIT

verify_grub_cfg() {
    local cfg_path="$1"
    local label="$2"
    if [[ ! -f "${cfg_path}" ]]; then
        echo "FAIL: Missing GRUB configuration '${cfg_path}'." >&2
        return 1
    fi
    if ! grep -qE "root=live:CDLABEL=${label}\b" "${cfg_path}"; then
        echo "FAIL: ${cfg_path} is missing 'root=live:CDLABEL=${label}'." >&2
        return 1
    fi
    if ! grep -qE '\brd\.live\.image\b' "${cfg_path}"; then
        echo "FAIL: ${cfg_path} is missing 'rd.live.image'." >&2
        return 1
    fi
    if ! grep -qE '^\s*linux(efi)?\s+/images/pxeboot/vmlinuz\b' "${cfg_path}"; then
        echo "FAIL: ${cfg_path} is missing '/images/pxeboot/vmlinuz' kernel path." >&2
        return 1
    fi
    if ! grep -qE '^\s*initrd(efi)?\s+/images/pxeboot/initrd\.img\b' "${cfg_path}"; then
        echo "FAIL: ${cfg_path} is missing '/images/pxeboot/initrd.img' initrd path." >&2
        return 1
    fi
    if ! grep -qE '\brd\.live\.check\b' "${cfg_path}"; then
        echo "FAIL: ${cfg_path} is missing media-check entry ('rd.live.check')." >&2
        return 1
    fi
    if [[ -n "${EXPECT_DEFAULT_ENTRY}" ]] && ! grep -qE "^set default=\"?${EXPECT_DEFAULT_ENTRY}\"?$" "${cfg_path}"; then
        echo "FAIL: ${cfg_path} does not set default=\"${EXPECT_DEFAULT_ENTRY}\"." >&2
        return 1
    fi
    if [[ "${EXPECT_DEFAULT_ENTRY}" == "0" ]]; then
        local first_entry
        first_entry="$(awk '/^menuentry /{flag=1} flag{print} flag && /^}/{exit}' "${cfg_path}")"
        if ! grep -qE "root=live:CDLABEL=${label}\b" <<< "${first_entry}" || ! grep -qE '\brd\.live\.image\b' <<< "${first_entry}"; then
            echo "FAIL: ${cfg_path} default entry 0 does not boot LiveOS (CDLABEL=${label} rd.live.image)." >&2
            return 1
        fi
        if grep -qE '\brd\.live\.check\b' <<< "${first_entry}"; then
            echo "FAIL: ${cfg_path} default entry 0 unexpectedly runs media check (rd.live.check)." >&2
            return 1
        fi
    fi
}

verify_initramfs() {
    local initrd="$1"
    if [[ ! -f "${initrd}" ]]; then
        echo "FAIL: Initramfs not found: ${initrd}" >&2
        return 1
    fi

    local mod_out list_out builtin_out errors=0
    mod_out="$(lsinitrd --mod "${initrd}" 2>/dev/null || true)"
    list_out="$(lsinitrd "${initrd}" 2>/dev/null)"

    if [[ -z "${mod_out}" ]]; then
        mod_out="$(lsinitrd -f usr/lib/dracut/modules.txt "${initrd}" 2>/dev/null || lsinitrd -f lib/dracut/modules.txt "${initrd}" 2>/dev/null || true)"
    fi

    local req_mods=(
        dmsquash-live
        livenet
        pollcdrom
        qemu
        qemu-net
        crypt
        btrfs
        systemd-initrd
        dm
        overlayfs
    )
    for mod in "${req_mods[@]}"; do
        if ! grep -qxF "${mod}" <<< "${mod_out}"; then
            echo "FAIL: initramfs lacks required Dracut module '${mod}'." >&2
            errors=$((errors + 1))
        fi
    done

    # Verify root=live:CDLABEL=... cmdline parser, generator, and live root handler.
    if ! grep -qE '(var|usr)/lib/dracut/hooks/cmdline/.*parse-dmsquash-live\.sh$' <<< "${list_out}"; then
        echo "FAIL: initramfs lacks dmsquash-live cmdline hook 'parse-dmsquash-live.sh'." >&2
        errors=$((errors + 1))
    fi
    if ! grep -qE '(^|\s|/)(s?bin|usr/s?bin)/dmsquash-live-root$' <<< "${list_out}"; then
        echo "FAIL: initramfs lacks '/sbin/dmsquash-live-root'." >&2
        errors=$((errors + 1))
    fi
    if ! grep -qE 'dracut-dmsquash-generator$' <<< "${list_out}"; then
        echo "FAIL: initramfs lacks 'dracut-dmsquash-generator'." >&2
        errors=$((errors + 1))
    fi

    # Read modules.builtin (if bundled) so built-in Fedora kernel drivers count as present.
    local builtin_paths
    builtin_paths="$(grep -oE '(usr/)?lib/modules/[^ ]+/modules\.builtin$' <<< "${list_out}" || true)"
    builtin_out=""
    if [[ -n "${builtin_paths}" ]]; then
        while IFS= read -r bpath; do
            [[ -n "${bpath}" ]] || continue
            builtin_out+="$(lsinitrd -f "${bpath}" "${initrd}" 2>/dev/null || true)"$'\n'
        done <<< "${builtin_paths}"
    fi

    # Drivers that may be loadable (.ko*) or built into the Fedora kernel (modules.builtin):
    local req_drivers=(
        squashfs
        isofs
        loop
        overlay
        virtio_blk
        sr_mod
        cdrom
        dm-snapshot
    )
    for drv in "${req_drivers[@]}"; do
        local drv_alt="${drv//-/_}"
        if grep -qE "/(${drv}|${drv_alt})\.ko(\.xz|\.zst|\.gz)?$" <<< "${list_out}"; then
            continue
        fi
        if grep -qE "/(${drv}|${drv_alt})\.ko$" <<< "${builtin_out}"; then
            continue
        fi
        echo "FAIL: initramfs lacks kernel driver '${drv}' (neither .ko* module nor modules.builtin entry)." >&2
        errors=$((errors + 1))
    done

    if [[ "${errors}" -gt 0 ]]; then
        return 1
    fi
    echo "[verify-live-iso] PASS: Initramfs verified (${initrd})"
}

if [[ -n "${ISO_PATH}" ]]; then
    if [[ ! -f "${ISO_PATH}" ]]; then
        echo "ERROR: ISO not found: ${ISO_PATH}" >&2
        exit 2
    fi
    if ! command -v xorriso >/dev/null 2>&1; then
        echo "ERROR: xorriso is required to inspect ISO images." >&2
        exit 127
    fi

    ISO_TREE="$(xorriso -indev "${ISO_PATH}" -find / -maxdepth 4 2>/dev/null)"
    for req_iso_entry in \
        "'/LiveOS/squashfs.img'" \
        "'/images/pxeboot/vmlinuz'" \
        "'/images/pxeboot/initrd.img'" \
        "'/EFI/BOOT/grub.cfg'" \
        "'/boot/grub2/grub.cfg'"; do
        if ! grep -qxF "${req_iso_entry}" <<< "${ISO_TREE}"; then
            echo "FAIL: ISO missing required file ${req_iso_entry}" >&2
            exit 1
        fi
    done

    xorriso -osirrox on -indev "${ISO_PATH}" \
        -extract /EFI/BOOT/grub.cfg "${WORK_DIR}/efi-grub.cfg" \
        -extract /boot/grub2/grub.cfg "${WORK_DIR}/bios-grub.cfg" \
        -extract /images/pxeboot/initrd.img "${WORK_DIR}/initrd.img" >/dev/null 2>&1

    verify_grub_cfg "${WORK_DIR}/efi-grub.cfg" "${EXPECTED_LABEL}"
    verify_grub_cfg "${WORK_DIR}/bios-grub.cfg" "${EXPECTED_LABEL}"
    verify_initramfs "${WORK_DIR}/initrd.img"
else
    verify_initramfs "${INITRAMFS_PATH}"
fi
