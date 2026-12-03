#!/usr/bin/env bash
# Builds real source and binary RPMs for Nova OS in an isolated workspace/tmp buildroot
# using the current uncommitted working tree without modifying the host RPM database.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"

TOPDIR="${REPO_ROOT}/build/rpm"
JOBS="2"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --topdir) TOPDIR="${2:-}"; shift 2 ;;
        --jobs) JOBS="${2:-}"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 [--topdir <dir>] [--jobs <N>]"
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

if ! command -v rpmbuild >/dev/null 2>&1; then
    echo "ERROR: rpmbuild is required to build binary RPMs." >&2
    exit 127
fi

if ! [[ "${JOBS}" =~ ^[1-9][0-9]*$ ]]; then
    echo "ERROR: --jobs must be a positive integer (got '${JOBS}')." >&2
    exit 1
fi

rm -rf "${TOPDIR}"
mkdir -p "${TOPDIR}"/{BUILD,BUILDROOT,RPMS,SOURCES,SPECS,SRPMS,tmp}

echo "[build-rpms] Archiving working tree into source tarballs..."
tar --exclude='.git' \
    --exclude='./build' \
    --exclude='./build/*' \
    --exclude='./system/target' \
    --exclude='./.cache' \
    --transform='s,^\.,novaos-0.1.0,' \
    -czf "${TOPDIR}/SOURCES/novaos-0.1.0.tar.gz" \
    -C "${REPO_ROOT}" .

tar --exclude='.git' \
    --exclude='./build' \
    --exclude='./system/target' \
    --exclude='./.cache' \
    --transform='s,^\.,nova-release-0.1.0,' \
    -czf "${TOPDIR}/SOURCES/nova-release-0.1.0.tar.gz" \
    -C "${REPO_ROOT}" ./installer

cp -f "${SCRIPT_DIR}/novaos.spec" "${TOPDIR}/SPECS/novaos.spec"
cp -f "${SCRIPT_DIR}/nova-release.spec" "${TOPDIR}/SPECS/nova-release.spec"

echo "[build-rpms] Building nova-release binary + source RPMs..."
TMPDIR="${TOPDIR}/tmp" rpmbuild -ba \
    --define "_topdir ${TOPDIR}" \
    --define "_tmppath ${TOPDIR}/tmp" \
    --define "_smp_build_ncpus ${JOBS}" \
    "${TOPDIR}/SPECS/nova-release.spec"

echo "[build-rpms] Building novaos modular binary + source RPMs (jobs=${JOBS})..."
TMPDIR="${TOPDIR}/tmp" rpmbuild -ba \
    --define "_topdir ${TOPDIR}" \
    --define "_tmppath ${TOPDIR}/tmp" \
    --define "_smp_build_ncpus ${JOBS}" \
    "${TOPDIR}/SPECS/novaos.spec"

echo "[build-rpms] Built RPMs:"
find "${TOPDIR}/RPMS" -type f -name '*.rpm' | sort
