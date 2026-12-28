#!/usr/bin/env bash
# Composes the Nova OS x86_64 Live ISO cleanly into build/iso/ using Lorax / livemedia-creator.
# Never installs packages, never elevates privileges automatically, and never modifies host storage.
set -euo pipefail

# Wrap execution in main() so bash parses the entire script before long-running
# livemedia-creator steps begin, avoiding mid-run file-offset desync if edited.
main() {
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"

OUTPUT_DIR="${REPO_ROOT}/build/iso"
KS_FILE="${REPO_ROOT}/installer/kickstart/nova-live.ks"
VOL_ID="NOVAOS_LIVE"
RELEASEVER="$(rpm -E '%{fedora}' 2>/dev/null || echo 45)"
DRY_RUN=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --output-dir) OUTPUT_DIR="${2:-}"; shift 2 ;;
        --ks) KS_FILE="${2:-}"; shift 2 ;;
        --releasever) RELEASEVER="${2:-}"; shift 2 ;;
        --dry-run) DRY_RUN=1; shift ;;
        -h|--help)
            echo "Usage: $0 [--output-dir <dir>] [--ks <file>] [--releasever <N>] [--dry-run]"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

case "${OUTPUT_DIR}" in
    /|/bin|/boot|/dev|/etc|/home|/lib|/lib64|/proc|/root|/run|/sbin|/sys|/usr|/var)
        echo "ERROR: Refusing unsafe ISO output directory '${OUTPUT_DIR}'." >&2
        exit 1
        ;;
esac

if [[ ! -f "${KS_FILE}" ]]; then
    echo "ERROR: Kickstart file not found: ${KS_FILE}" >&2
    exit 1
fi

"${REPO_ROOT}/installer/scripts/check-installer-dependencies.sh"

MISSING_TOOLS=()
for tool in lorax livemedia-creator mock ksflatten; do
    if ! command -v "${tool}" >/dev/null 2>&1; then
        MISSING_TOOLS+=("${tool}")
    fi
done

mkdir -p "${OUTPUT_DIR}" "${OUTPUT_DIR}/tmp"
rm -rf "${OUTPUT_DIR}/compose"
FLATTENED_KS="${OUTPUT_DIR}/nova-live-flattened.ks"
ksflatten -c "${KS_FILE}" -o "${FLATTENED_KS}"

COMPOSE_KS="${OUTPUT_DIR}/nova-live-compose.ks"
{
    if ! grep -qE '^\s*(url|metalink|mirrorlist)\b' "${FLATTENED_KS}"; then
        printf 'url --metalink=https://mirrors.fedoraproject.org/metalink?repo=fedora-%s&arch=$basearch\n' "${RELEASEVER}"
        printf 'repo --name=fedora-updates --metalink=https://mirrors.fedoraproject.org/metalink?repo=updates-released-f%s&arch=$basearch\n' "${RELEASEVER}"
    fi
    LOCAL_REPO="${REPO_ROOT}/build/rpm-repo"
    if [[ -f "${LOCAL_REPO}/repodata/repomd.xml" ]]; then
        printf 'repo --name=novaos-local --baseurl=file://%s\n' "${LOCAL_REPO}"
    fi
    cat "${FLATTENED_KS}"
} > "${COMPOSE_KS}"

if ! grep -qE '^\s*(shutdown|reboot)\b' "${COMPOSE_KS}"; then
    echo "ERROR: ${COMPOSE_KS} lacks 'shutdown' or 'reboot'; Anaconda ProgressSpoke will hang after install." >&2
    exit 1
fi
for req_pkg in dracut-live kernel; do
    if ! grep -qE "^\s*${req_pkg}\b" "${COMPOSE_KS}"; then
        echo "ERROR: ${COMPOSE_KS} lacks mandatory LiveOS package '${req_pkg}'." >&2
        exit 1
    fi
done

DRACUT_CONF="${REPO_ROOT}/iso/dracut/90-nova-live.conf"
if [[ ! -f "${DRACUT_CONF}" ]] || ! grep -qE '^\s*hostonly="no"' "${DRACUT_CONF}" || ! grep -qE 'dmsquash-live' "${DRACUT_CONF}"; then
    echo "ERROR: ${DRACUT_CONF} must disable hostonly mode and include LiveOS dracut modules." >&2
    exit 1
fi

LORAX_TEMPLATES_SRC="/usr/share/lorax/templates.d/99-generic"
LORAX_TEMPLATES_ARG=()
if [[ -d "${LORAX_TEMPLATES_SRC}" ]]; then
    LORAX_TEMPLATES_DIR="${OUTPUT_DIR}/lorax-templates"
    rm -rf "${LORAX_TEMPLATES_DIR}"
    cp -a "${LORAX_TEMPLATES_SRC}" "${LORAX_TEMPLATES_DIR}"
    for cfg in \
        "${LORAX_TEMPLATES_DIR}/live/config_files/x86/grub2-efi.cfg" \
        "${LORAX_TEMPLATES_DIR}/live/config_files/x86/grub2-bios.cfg"; do
        if [[ -f "${cfg}" ]]; then
            chmod u+w "${cfg}"
            sed -i 's/^set default="1"$/set default="0"/' "${cfg}"
            sed -i 's/^set timeout=60$/set timeout=5/' "${cfg}"
            python3 - "${cfg}" <<'PYEOF'
import sys
from pathlib import Path

cfg_path = Path(sys.argv[1])
text = cfg_path.read_text(encoding="utf-8")
is_bios = cfg_path.name == "grub2-bios.cfg"
safe_extra = "nomodeset vga=791 quiet rhgb" if is_bios else "nomodeset quiet rhgb"

text = text.replace(
    "menuentry 'Start @PRODUCT@ @VERSION@'",
    "menuentry 'Start Nova OS Live (Wayland)'",
)
text = text.replace(
    "menuentry 'Test this media & start @PRODUCT@ @VERSION@'",
    "menuentry 'Test this media & start Nova OS Live'",
)
text = text.replace(
    "menuentry 'Start @PRODUCT@ @VERSION@ in basic graphics mode'",
    "menuentry 'Start Nova OS Live (Basic Graphics / VirtualBox Safe)'",
)

safe_entry = (
    "menuentry 'Start Nova OS Live (Basic Graphics / VirtualBox Safe)' "
    "--class fedora --class gnu-linux --class gnu --class os {\n"
    f"\tlinux @KERNELPATH@ @ROOT@ @EXTRA@ rd.live.image {safe_extra}\n"
    "\tinitrd @INITRDPATH@\n"
    "}\n"
)
marker = "menuentry 'Test this media & start Nova OS Live'"
if safe_entry not in text.split("submenu")[0] and marker in text:
    text = text.replace(marker, safe_entry + marker, 1)

cfg_path.write_text(text, encoding="utf-8")
PYEOF
            if ! grep -qE '^set default="0"$' "${cfg}"; then
                echo "ERROR: Failed to patch default=\"0\" in ${cfg}" >&2
                exit 1
            fi
        fi
    done
    LORAX_TEMPLATES_ARG=(--lorax-templates "${LORAX_TEMPLATES_DIR}")
fi

if [[ "${DRY_RUN}" -eq 1 ]]; then
    if command -v ksvalidator >/dev/null 2>&1; then
        ksvalidator --version "F42" "${COMPOSE_KS}"
    fi
    echo "[build-live-iso] Dry-run validated compose Kickstart: ${COMPOSE_KS}"
    if [[ "${#LORAX_TEMPLATES_ARG[@]}" -gt 0 ]]; then
        echo "[build-live-iso] Dry-run staged GRUB default=0 template: ${LORAX_TEMPLATES_ARG[1]}"
    fi
    if [[ "${#MISSING_TOOLS[@]}" -gt 0 ]]; then
        echo "  Missing host ISO compose tools: ${MISSING_TOOLS[*]}"
    fi
    exit 0
fi

if [[ "${#MISSING_TOOLS[@]}" -gt 0 ]]; then
    echo "ERROR: Cannot compose Live ISO on this host; missing required Fedora tools: ${MISSING_TOOLS[*]}" >&2
    echo "Install lorax, livemedia-creator, pykickstart, and mock in a dedicated compose environment." >&2
    exit 2
fi

# Do NOT pass --dracut-conf or --dracut-arg here: in Lorax (pylorax.creator.dracut_args),
# either flag replaces DRACUT_DEFAULT (livenet, dmsquash-live, pollcdrom, qemu, --no-hostonly).
# Nova's /etc/dracut.conf.d/90-nova-live.conf drop-in is written inside %post of nova-live.ks
# so DracutChroot preserves DRACUT_DEFAULT while extending it with crypt/btrfs/drivers.
livemedia-creator \
    --ks "${COMPOSE_KS}" \
    --no-virt \
    --tmp "${OUTPUT_DIR}/tmp" \
    --logfile "${OUTPUT_DIR}/livemedia.log" \
    ${LORAX_TEMPLATES_ARG[@]+"${LORAX_TEMPLATES_ARG[@]}"} \
    --resultdir "${OUTPUT_DIR}/compose" \
    --project "Nova-OS-Live" \
    --make-iso \
    --iso-only \
    --iso-name "NovaOS-Live-x86_64.iso" \
    --volid "${VOL_ID}" \
    --releasever "${RELEASEVER}" \
    --nomacboot

FOUND_ISO="$(find "${OUTPUT_DIR}" -maxdepth 4 -type f -name 'NovaOS-Live-x86_64.iso' | head -n 1 || true)"
if [[ -n "${FOUND_ISO}" && "${FOUND_ISO}" != "${OUTPUT_DIR}/NovaOS-Live-x86_64.iso" ]]; then
    mv -f "${FOUND_ISO}" "${OUTPUT_DIR}/NovaOS-Live-x86_64.iso"
fi

if [[ -f "${OUTPUT_DIR}/NovaOS-Live-x86_64.iso" ]]; then
    "${SCRIPT_DIR}/verify-live-iso.sh" --iso "${OUTPUT_DIR}/NovaOS-Live-x86_64.iso" --expect-default-entry 0
fi
}

main "$@"
