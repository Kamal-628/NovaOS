#!/usr/bin/env bash
# Runs the end-to-end Nova OS RPM -> local repository -> Live ISO -> QEMU smoke pipeline
# inside an isolated Fedora builder container (see iso/Containerfile.fedora) without altering the host.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"

JOBS="${NOVA_BUILD_JOBS:-2}"
RUN_HOST_CONTAINER=0
IMAGE_NAME="novaos-builder:fedora43"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --container) RUN_HOST_CONTAINER=1; shift ;;
        --image) IMAGE_NAME="${2:-}"; shift 2 ;;
        --jobs) JOBS="${2:-2}"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 [--container] [--image <name>] [--jobs <N>]"
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

if [[ "${RUN_HOST_CONTAINER}" -eq 1 ]]; then
    RUNTIME=""
    if command -v podman >/dev/null 2>&1; then
        RUNTIME="podman"
    elif command -v docker >/dev/null 2>&1; then
        RUNTIME="docker"
    else
        echo "ERROR: Neither podman nor docker is available." >&2
        exit 127
    fi

    if ! "${RUNTIME}" image exists "${IMAGE_NAME}" >/dev/null 2>&1; then
        "${RUNTIME}" build -f "${REPO_ROOT}/iso/Containerfile.fedora" -t "${IMAGE_NAME}" "${REPO_ROOT}"
    fi
    exec "${RUNTIME}" run --rm --privileged \
        -v "${REPO_ROOT}:/work:Z" -w /work \
        -e "NOVA_BUILD_JOBS=${JOBS}" \
        "${IMAGE_NAME}" \
        ./iso/scripts/build-in-container.sh --jobs "${JOBS}"
fi

cd "${REPO_ROOT}"
./packages/rpm/build-rpms.sh --jobs "${JOBS}"
./packages/rpm/create-local-repo.sh --rpm-dir "${REPO_ROOT}/build/rpm/RPMS" --out-dir "${REPO_ROOT}/build/rpm-repo"
./installer/scripts/validate-kickstart.sh
./iso/scripts/build-live-iso.sh --output-dir "${REPO_ROOT}/build/iso"
