#!/usr/bin/env bash
# Validates Fedora RPM .spec files safely without installing anything on the host.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"

if ! command -v rpmspec >/dev/null 2>&1; then
    echo "ERROR: rpmspec is required to validate RPM spec files." >&2
    exit 127
fi

WORK_DIR="$(mktemp -d /tmp/nova-rpmspec.XXXXXX)"
cleanup() {
    rm -rf "${WORK_DIR}"
}
trap cleanup EXIT

mkdir -p "${WORK_DIR}/SOURCES" "${WORK_DIR}/SPECS" "${WORK_DIR}/SRPMS"

# Create empty placeholder source archives inside temporary topdir so rpmbuild -bs / rpmspec -P
# can parse and validate metadata without modifying the workspace or host RPM database.
tar -czf "${WORK_DIR}/SOURCES/novaos-0.1.0.tar.gz" --files-from /dev/null
tar -czf "${WORK_DIR}/SOURCES/nova-release-0.1.0.tar.gz" --files-from /dev/null

FAILED=0
for spec in "${SCRIPT_DIR}"/*.spec; do
    name="$(basename "${spec}")"
    echo "[validate-specs] Checking ${name}"
    if ! rpmspec -P --define "_topdir ${WORK_DIR}" "${spec}" >/dev/null; then
        echo "FAIL: rpmspec parse failed for ${spec}" >&2
        FAILED=1
        continue
    fi
    if command -v rpmbuild >/dev/null 2>&1; then
        if ! rpmbuild -bs --define "_topdir ${WORK_DIR}" "${spec}" >/dev/null; then
            echo "FAIL: SRPM packaging check failed for ${spec}" >&2
            FAILED=1
            continue
        fi
    fi
    if command -v rpmlint >/dev/null 2>&1; then
        rpmlint "${spec}" || true
    fi
    echo "PASS: ${name}"
done

exit "${FAILED}"
