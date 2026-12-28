#!/usr/bin/env bash
# Non-destructive Nova OS Kickstart syntax & safety validator.
# Uses `ksvalidator` if available, otherwise falls back to `python3 -m pykickstart` / API.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
KS_VERSION="${NOVA_KS_VERSION:-F42}"

if [ "$#" -gt 0 ]; then
    FILES=("$@")
else
    mapfile -t FILES < <(find "${REPO_ROOT}/installer/kickstart" -maxdepth 1 -type f -name '*.ks' | sort)
fi

if [ "${#FILES[@]}" -eq 0 ]; then
    echo "ERROR: No Kickstart files found to validate." >&2
    exit 1
fi

VALIDATOR_MODE=""
if command -v ksvalidator >/dev/null 2>&1; then
    VALIDATOR_MODE="ksvalidator"
elif python3 -c "import pykickstart.parser, pykickstart.version" >/dev/null 2>&1; then
    VALIDATOR_MODE="pykickstart"
else
    echo "ERROR: Neither 'ksvalidator' nor Python module 'pykickstart' is installed." >&2
    exit 127
fi

echo "Using Kickstart validator mode: ${VALIDATOR_MODE} (version=${KS_VERSION})"

FAILED=0
for ks_file in "${FILES[@]}"; do
    if [ ! -f "${ks_file}" ]; then
        echo "FAIL: Missing Kickstart file: ${ks_file}" >&2
        FAILED=1
        continue
    fi

    # 1. Static safety checks (ignore comment lines)
    if grep -nE '^\s*clearpart\b.*--all\b' "${ks_file}" | grep -vE '^\s*[0-9]+:#' >/dev/null 2>&1; then
        echo "FAIL [safety]: ${ks_file} contains forbidden 'clearpart --all'" >&2
        FAILED=1
    fi

    if grep -nE '^\s*[^#].*(/dev/(sd[a-z][0-9]*|nvme[0-9]+n[0-9]+(p[0-9]+)?|vd[a-z][0-9]*|hd[a-z][0-9]*)|--ondisk=)' "${ks_file}" >/dev/null 2>&1; then
        echo "FAIL [safety]: ${ks_file} contains forbidden hardcoded block device or --ondisk" >&2
        FAILED=1
    fi

    if grep -nE '^\s*[^#].*(--passphrase=|--password=)' "${ks_file}" >/dev/null 2>&1 \
        || grep -nE '^\s*rootpw\b' "${ks_file}" | grep -vqE '^[0-9]+:\s*rootpw\s+--lock\s*$'; then
        echo "FAIL [safety]: ${ks_file} contains hardcoded secret/password directive" >&2
        FAILED=1
    fi

    if [[ "$(basename "${ks_file}")" == *live* ]]; then
        if ! grep -qE '^\s*(shutdown|reboot)\b' "${ks_file}"; then
            echo "FAIL [live-unattended]: ${ks_file} must set 'shutdown' or 'reboot' so Anaconda ProgressSpoke exits cleanly" >&2
            FAILED=1
        fi
        for req_pkg in dracut-live kernel; do
            if ! grep -qE "^\s*${req_pkg}\b" "${ks_file}"; then
                echo "FAIL [live-packages]: ${ks_file} must include '${req_pkg}' in %packages" >&2
                FAILED=1
            fi
        done
    fi

    # 2. Syntax validation via ksvalidator or python3-kickstart
    if [ "${VALIDATOR_MODE}" = "ksvalidator" ]; then
        if ! ksvalidator --version "${KS_VERSION}" "${ks_file}"; then
            echo "FAIL [syntax]: ksvalidator rejected ${ks_file}" >&2
            FAILED=1
            continue
        fi
    else
        if ! python3 - "${ks_file}" "${KS_VERSION}" <<'PYEOF'
import sys
import pykickstart.parser as kp
import pykickstart.version as kv

path, ver = sys.argv[1], sys.argv[2]
handler_ver = kv.stringToVersion(ver)
parser = kp.KickstartParser(kv.makeVersion(handler_ver))
parser.readKickstart(path)
PYEOF
        then
            echo "FAIL [syntax]: pykickstart rejected ${ks_file}" >&2
            FAILED=1
            continue
        fi
    fi

    echo "PASS: ${ks_file}"
done

exit "${FAILED}"
