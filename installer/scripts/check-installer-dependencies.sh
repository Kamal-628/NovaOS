#!/usr/bin/env bash
# Audits availability of Fedora Anaconda / Kickstart / Lorax installer tooling.
# Never installs packages, never modifies host state, and reports missing tools honestly.
set -uo pipefail

JSON_MODE=0
STRICT_ISO=0

for arg in "$@"; do
    case "$arg" in
        --json) JSON_MODE=1 ;;
        --strict-iso) STRICT_ISO=1 ;;
        -h|--help)
            echo "Usage: $0 [--json] [--strict-iso]"
            exit 0
            ;;
        *)
            echo "Unknown option: $arg" >&2
            exit 2
            ;;
    esac
done

check_cmd() {
    command -v "$1" >/dev/null 2>&1
}

check_py_mod() {
    python3 -c "import $1" >/dev/null 2>&1
}

check_rpm_or_path() {
    local rpm_name="$1"
    local file_hint="${2:-}"
    if [ -n "$file_hint" ] && [ -e "$file_hint" ]; then
        return 0
    fi
    if command -v rpm >/dev/null 2>&1; then
        rpm -q "$rpm_name" >/dev/null 2>&1 && return 0
    fi
    return 1
}

HAS_PYKICKSTART=0; check_py_mod "pykickstart.parser" && HAS_PYKICKSTART=1
HAS_KSVALIDATOR=0; check_cmd "ksvalidator" && HAS_KSVALIDATOR=1
HAS_ANACONDA=0; check_cmd "anaconda" && HAS_ANACONDA=1
HAS_ANACONDA_WEBUI=0; check_rpm_or_path "anaconda-webui" "/usr/share/cockpit/anaconda-webui/index.html" && HAS_ANACONDA_WEBUI=1
HAS_BLIVET=0; check_py_mod "blivet" && HAS_BLIVET=1
HAS_LORAX=0; check_cmd "lorax" && HAS_LORAX=1
HAS_LIVEMEDIA=0; check_cmd "livemedia-creator" && HAS_LIVEMEDIA=1
HAS_MKKSISO=0; check_cmd "mkksiso" && HAS_MKKSISO=1
HAS_MOCK=0; check_cmd "mock" && HAS_MOCK=1
HAS_BTRFS=0; check_cmd "btrfs" && HAS_BTRFS=1
HAS_CRYPTSETUP=0; check_cmd "cryptsetup" && HAS_CRYPTSETUP=1
HAS_QEMU=0; check_cmd "qemu-system-x86_64" && HAS_QEMU=1

CAN_VALIDATE_KS=0
if [ "$HAS_KSVALIDATOR" -eq 1 ] || [ "$HAS_PYKICKSTART" -eq 1 ]; then
    CAN_VALIDATE_KS=1
fi

CAN_BUILD_ISO=0
if [ "$HAS_LORAX" -eq 1 ] && [ "$HAS_LIVEMEDIA" -eq 1 ] && [ "$HAS_MOCK" -eq 1 ]; then
    CAN_BUILD_ISO=1
fi

if [ "$JSON_MODE" -eq 1 ]; then
    cat <<EOF
{
  "validation": {
    "pykickstart": $([ "$HAS_PYKICKSTART" -eq 1 ] && echo true || echo false),
    "ksvalidator_cli": $([ "$HAS_KSVALIDATOR" -eq 1 ] && echo true || echo false),
    "kickstart_validation_ready": $([ "$CAN_VALIDATE_KS" -eq 1 ] && echo true || echo false)
  },
  "installer_runtime": {
    "anaconda": $([ "$HAS_ANACONDA" -eq 1 ] && echo true || echo false),
    "anaconda_webui": $([ "$HAS_ANACONDA_WEBUI" -eq 1 ] && echo true || echo false),
    "python3_blivet": $([ "$HAS_BLIVET" -eq 1 ] && echo true || echo false)
  },
  "iso_media_build": {
    "lorax": $([ "$HAS_LORAX" -eq 1 ] && echo true || echo false),
    "livemedia_creator": $([ "$HAS_LIVEMEDIA" -eq 1 ] && echo true || echo false),
    "mkksiso": $([ "$HAS_MKKSISO" -eq 1 ] && echo true || echo false),
    "mock": $([ "$HAS_MOCK" -eq 1 ] && echo true || echo false),
    "iso_build_ready": $([ "$CAN_BUILD_ISO" -eq 1 ] && echo true || echo false)
  },
  "storage_and_vm": {
    "btrfs": $([ "$HAS_BTRFS" -eq 1 ] && echo true || echo false),
    "cryptsetup": $([ "$HAS_CRYPTSETUP" -eq 1 ] && echo true || echo false),
    "qemu_system_x86_64": $([ "$HAS_QEMU" -eq 1 ] && echo true || echo false)
  }
}
EOF
else
    status_word() { if [ "$1" -eq 1 ]; then echo "AVAILABLE"; else echo "MISSING"; fi; }
    echo "Nova OS Installer Dependency Audit"
    echo "=================================="
    echo "Validation:"
    echo "  pykickstart (Python) : $(status_word "$HAS_PYKICKSTART")"
    echo "  ksvalidator (CLI)    : $(status_word "$HAS_KSVALIDATOR")"
    echo "Installer Runtime:"
    echo "  anaconda             : $(status_word "$HAS_ANACONDA")"
    echo "  anaconda-webui       : $(status_word "$HAS_ANACONDA_WEBUI")"
    echo "  python3-blivet       : $(status_word "$HAS_BLIVET")"
    echo "ISO Build Tooling (Phase 8):"
    echo "  lorax                : $(status_word "$HAS_LORAX")"
    echo "  livemedia-creator    : $(status_word "$HAS_LIVEMEDIA")"
    echo "  mkksiso              : $(status_word "$HAS_MKKSISO")"
    echo "  mock                 : $(status_word "$HAS_MOCK")"
    echo "Storage & VM Tools:"
    echo "  btrfs-progs          : $(status_word "$HAS_BTRFS")"
    echo "  cryptsetup           : $(status_word "$HAS_CRYPTSETUP")"
    echo "  qemu-system-x86_64   : $(status_word "$HAS_QEMU")"
    echo "Summary:"
    echo "  Kickstart validation ready : $([ "$CAN_VALIDATE_KS" -eq 1 ] && echo YES || echo NO)"
    echo "  Live ISO build ready       : $([ "$CAN_BUILD_ISO" -eq 1 ] && echo YES || echo NO)"
fi

if [ "$STRICT_ISO" -eq 1 ] && [ "$CAN_BUILD_ISO" -ne 1 ]; then
    exit 1
fi
if [ "$CAN_VALIDATE_KS" -ne 1 ]; then
    exit 1
fi
exit 0
