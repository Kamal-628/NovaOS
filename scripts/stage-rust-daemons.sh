#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"
MANIFEST_PATH="${REPO_ROOT}/system/Cargo.toml"

STAGING_DESTDIR="${DESTDIR:-}"
STAGING_PREFIX="${PREFIX:-/usr}"
BINDIR_REL=""
PROFILE="release"
JOBS="2"

usage() {
    cat <<'EOF'
Usage: stage-rust-daemons.sh --destdir <dir> [options]

Builds and installs Nova OS Rust system daemons (nova-backupd, nova-perfd,
nova-securityd, nova-updaterd) into a DESTDIR staging tree using offline Cargo.

Options:
  --destdir <dir>       Staging root directory (required; also reads DESTDIR)
  --prefix <path>       Install prefix inside DESTDIR (default: /usr)
  --bindir <relpath>    Binary directory relative to prefix (default: bin)
  --profile <mode>      Cargo profile: release or debug (default: release)
  --jobs <N>            Parallel Cargo build jobs (default: 2)
  -h, --help            Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --destdir)
            STAGING_DESTDIR="${2:-}"
            shift 2
            ;;
        --prefix)
            STAGING_PREFIX="${2:-}"
            shift 2
            ;;
        --bindir)
            BINDIR_REL="${2:-}"
            shift 2
            ;;
        --profile)
            PROFILE="${2:-}"
            shift 2
            ;;
        --jobs)
            JOBS="${2:-}"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

reject_traversal() {
    local label="$1"
    local value="$2"
    if [[ "${value}" =~ (^|/)\.\.(/|$) ]]; then
        echo "ERROR: ${label} must not contain '..' path traversal components: '${value}'" >&2
        exit 1
    fi
}

validate_safe_destdir() {
    local raw="$1"
    if [[ -z "${raw}" ]]; then
        echo "ERROR: --destdir (or DESTDIR environment variable) is required." >&2
        exit 1
    fi
    reject_traversal "--destdir" "${raw}"
    local resolved
    resolved="$(realpath -m -- "${raw}")"
    case "${resolved}" in
        /|/bin|/boot|/dev|/etc|/home|"${HOME}"|/lib|/lib64|/opt|/proc|/root|/run|/sbin|/srv|/sys|/tmp|/usr|/var|"${REPO_ROOT}")
            echo "ERROR: Refusing unsafe staging --destdir '${resolved}'." >&2
            exit 1
            ;;
    esac
    printf '%s' "${resolved}"
}

STAGING_DESTDIR="$(validate_safe_destdir "${STAGING_DESTDIR}")"
reject_traversal "--prefix" "${STAGING_PREFIX}"
reject_traversal "--bindir" "${BINDIR_REL}"

if ! [[ "${JOBS}" =~ ^[1-9][0-9]*$ ]]; then
    echo "ERROR: --jobs must be a positive integer (got '${JOBS}')." >&2
    exit 1
fi

case "${PROFILE}" in
    release)
        CARGO_PROFILE_ARGS=(--release)
        TARGET_SUBDIR="release"
        ;;
    debug)
        CARGO_PROFILE_ARGS=()
        TARGET_SUBDIR="debug"
        ;;
    *)
        echo "ERROR: --profile must be 'release' or 'debug' (got '${PROFILE}')." >&2
        exit 1
        ;;
esac

PREFIX_REL="${STAGING_PREFIX#/}"
PREFIX_REL="${PREFIX_REL%/}"
if [[ -z "${BINDIR_REL}" ]]; then
    if [[ -n "${PREFIX_REL}" ]]; then
        DEST_BINDIR="${STAGING_DESTDIR%/}/${PREFIX_REL}/bin"
    else
        DEST_BINDIR="${STAGING_DESTDIR%/}/bin"
    fi
else
    BINDIR_CLEAN="${BINDIR_REL#/}"
    BINDIR_CLEAN="${BINDIR_CLEAN%/}"
    if [[ -n "${PREFIX_REL}" ]]; then
        DEST_BINDIR="${STAGING_DESTDIR%/}/${PREFIX_REL}/${BINDIR_CLEAN}"
    else
        DEST_BINDIR="${STAGING_DESTDIR%/}/${BINDIR_CLEAN}"
    fi
fi

DAEMONS=(
    nova-backupd
    nova-perfd
    nova-securityd
    nova-updaterd
)

echo "[nova-stage-rust] Building Rust daemons (${PROFILE}, offline, jobs=${JOBS})..."
cargo build \
    --manifest-path "${MANIFEST_PATH}" \
    --offline \
    --locked \
    "${CARGO_PROFILE_ARGS[@]}" \
    --jobs "${JOBS}" \
    -p nova-backup \
    -p nova-performance \
    -p nova-security \
    -p nova-updater \
    --bins

TARGET_DIR="${REPO_ROOT}/system/target/${TARGET_SUBDIR}"
mkdir -p "${DEST_BINDIR}"

echo "[nova-stage-rust] Staging binaries into ${DEST_BINDIR}..."
for bin in "${DAEMONS[@]}"; do
    SRC_BIN="${TARGET_DIR}/${bin}"
    if [[ ! -x "${SRC_BIN}" ]]; then
        echo "ERROR: Expected built binary missing or not executable: ${SRC_BIN}" >&2
        exit 1
    fi
    install -Dm755 "${SRC_BIN}" "${DEST_BINDIR}/${bin}"
    echo "  + ${DEST_BINDIR}/${bin}"
done

echo "[nova-stage-rust] Staged ${#DAEMONS[@]} Rust daemons successfully."
