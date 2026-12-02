#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/.." && pwd)"

BUILD_DIR="${REPO_ROOT}/build/stage-release"
STAGING_DESTDIR=""
KEEP_DESTDIR=0
PREFIX="/usr"
JOBS="2"

usage() {
    cat <<'EOF'
Usage: validate-staging.sh [options]

Configures and builds Nova OS in release staging mode (-DNOVA_USE_BUILD_TREE_PATHS=OFF),
installs C++ targets and Rust release daemons into a temporary DESTDIR, and
verifies the staged runtime filesystem layout and relocatable asset/binary paths.

Options:
  --build-dir <dir>   CMake staging build directory (default: build/stage-release)
  --destdir <dir>     Explicit DESTDIR staging directory (default: temporary mktemp dir)
  --keep-destdir      Do not remove temporary DESTDIR on exit
  --prefix <path>     CMAKE_INSTALL_PREFIX (default: /usr)
  --jobs <N>          Parallel build jobs (default: 2)
  -h, --help          Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir)
            BUILD_DIR="${2:-}"
            shift 2
            ;;
        --destdir)
            STAGING_DESTDIR="${2:-}"
            KEEP_DESTDIR=1
            shift 2
            ;;
        --keep-destdir)
            KEEP_DESTDIR=1
            shift
            ;;
        --prefix)
            PREFIX="${2:-}"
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

if ! [[ "${JOBS}" =~ ^[1-9][0-9]*$ ]]; then
    echo "ERROR: --jobs must be a positive integer (got '${JOBS}')." >&2
    exit 1
fi

reject_traversal() {
    local label="$1"
    local value="$2"
    if [[ "${value}" =~ (^|/)\.\.(/|$) ]]; then
        echo "ERROR: ${label} must not contain '..' path traversal components: '${value}'" >&2
        exit 1
    fi
}

is_protected_dir() {
    local resolved="$1"
    case "${resolved}" in
        /|/bin|/boot|/dev|/etc|/home|"${HOME}"|/lib|/lib64|/opt|/proc|/root|/run|/sbin|/srv|/sys|/tmp|/usr|/var|"${REPO_ROOT}")
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

reject_traversal "--build-dir" "${BUILD_DIR}"
reject_traversal "--prefix" "${PREFIX}"

AUTO_TEMP_DIR=""
if [[ -z "${STAGING_DESTDIR}" ]]; then
    AUTO_TEMP_DIR="$(mktemp -d /tmp/novaos-stage.XXXXXX)"
    STAGING_DESTDIR="${AUTO_TEMP_DIR}"
else
    reject_traversal "--destdir" "${STAGING_DESTDIR}"
fi

STAGING_DESTDIR="$(realpath -m -- "${STAGING_DESTDIR}")"
if is_protected_dir "${STAGING_DESTDIR}"; then
    echo "ERROR: Refusing unsafe --destdir '${STAGING_DESTDIR}'." >&2
    exit 1
fi

if [[ -e "${STAGING_DESTDIR}" && ! -d "${STAGING_DESTDIR}" ]]; then
    echo "ERROR: --destdir exists and is not a directory: ${STAGING_DESTDIR}" >&2
    exit 1
fi

if [[ -d "${STAGING_DESTDIR}" ]]; then
    if [[ -n "$(find "${STAGING_DESTDIR}" -mindepth 1 -maxdepth 1 -print -quit 2>/dev/null)" ]] && \
       [[ ! -f "${STAGING_DESTDIR}/.nova-staging-root" ]]; then
        echo "ERROR: Refusing to overwrite non-empty --destdir not created by Nova staging: ${STAGING_DESTDIR}" >&2
        exit 1
    fi
fi

cleanup() {
    if [[ -n "${AUTO_TEMP_DIR}" && "${KEEP_DESTDIR}" -eq 0 && -d "${AUTO_TEMP_DIR}" ]]; then
        rm -rf "${AUTO_TEMP_DIR}"
    fi
}
trap cleanup EXIT

PREFIX_REL="${PREFIX#/}"
PREFIX_REL="${PREFIX_REL%/}"
if [[ -n "${PREFIX_REL}" ]]; then
    STAGE_ROOT="${STAGING_DESTDIR%/}/${PREFIX_REL}"
else
    STAGE_ROOT="${STAGING_DESTDIR%/}"
fi

echo "[validate-staging] Step 1/5: Configure release staging build (${BUILD_DIR})"
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="${PREFIX}" \
    -DNOVA_USE_BUILD_TREE_PATHS=OFF \
    -DNOVA_INSTALL_DEVEL=OFF \
    -DNOVA_BUILD_TESTS=OFF

echo "[validate-staging] Step 2/5: Build C++ targets (jobs=${JOBS})"
cmake --build "${BUILD_DIR}" --parallel "${JOBS}"

echo "[validate-staging] Step 3/5: Install C++ targets via DESTDIR=${STAGING_DESTDIR}"
if [[ -f "${STAGING_DESTDIR}/.nova-staging-root" ]]; then
    find "${STAGING_DESTDIR}" -mindepth 1 -delete
fi
mkdir -p "${STAGING_DESTDIR}"
: > "${STAGING_DESTDIR}/.nova-staging-root"
DESTDIR="${STAGING_DESTDIR}" cmake --install "${BUILD_DIR}"

echo "[validate-staging] Step 4/5: Build and stage Rust daemons (release, offline, jobs=${JOBS})"
"${SCRIPT_DIR}/stage-rust-daemons.sh" \
    --destdir "${STAGING_DESTDIR}" \
    --prefix "${PREFIX}" \
    --profile release \
    --jobs "${JOBS}"

echo "[validate-staging] Step 5/5: Verify staging layout under ${STAGE_ROOT}"

ERRORS=0
fail() {
    echo "FAIL: $*" >&2
    ERRORS=$((ERRORS + 1))
}

EXPECTED_BINS=(
    nova-shell
    nova-settings
    nova-finder
    nova-terminal
    nova-preview
    nova-backup
    nova-backup-daemon
    nova-backupd
    nova-performance
    nova-performance-daemon
    nova-perfd
    nova-security
    nova-security-daemon
    nova-securityd
    nova-updater
    nova-updater-daemon
    nova-updaterd
)

for bin in "${EXPECTED_BINS[@]}"; do
    p="${STAGE_ROOT}/bin/${bin}"
    if [[ ! -f "${p}" ]]; then
        fail "Missing binary: ${p}"
    elif [[ ! -x "${p}" ]]; then
        fail "Binary is not executable: ${p}"
    fi
done

# Locate Qt6 QML directory (lib64/qt6/qml or lib/qt6/qml depending on GNUInstallDirs)
QML_BASE=""
for candidate in "${STAGE_ROOT}/lib64/qt6/qml" "${STAGE_ROOT}/lib/qt6/qml"; do
    if [[ -d "${candidate}/Nova" ]]; then
        QML_BASE="${candidate}/Nova"
        break
    fi
done

if [[ -z "${QML_BASE}" ]]; then
    fail "Missing Nova QML module root under ${STAGE_ROOT}/lib*/qt6/qml/Nova"
else
    EXPECTED_QML_MODULES=(
        DesignSystem
        AppKit
        Dock
        Launchpad
        Shell
        Settings
        Finder
        Terminal
        Preview
        Performance
        Security
        Updater
        Backup
    )
    for mod in "${EXPECTED_QML_MODULES[@]}"; do
        mod_dir="${QML_BASE}/${mod}"
        if [[ ! -d "${mod_dir}" ]]; then
            fail "Missing QML module directory: ${mod_dir}"
            continue
        fi
        if [[ ! -f "${mod_dir}/qmldir" ]]; then
            fail "Missing qmldir in ${mod_dir}"
        fi
        if ! compgen -G "${mod_dir}/*.qmltypes" >/dev/null; then
            fail "Missing .qmltypes in ${mod_dir}"
        fi
        if ! find "${mod_dir}" -type f -name '*.qml' | grep -q .; then
            fail "No .qml files found in ${mod_dir}"
        fi
        if find "${mod_dir}" -type f \( -name '*.a' -o -name '*.qrc' \) | grep -q .; then
            fail "Dev/build-only .a or .qrc file leaked into QML module ${mod_dir}"
        fi
    done
fi

EXPECTED_DESKTOP_FILES=(
    nova-backup.desktop
    nova-finder.desktop
    nova-performance.desktop
    nova-preview.desktop
    nova-security.desktop
    nova-settings.desktop
    nova-terminal.desktop
    nova-updater.desktop
)

ICON_DIR="${STAGE_ROOT}/share/icons/hicolor/scalable/apps"
APPS_DIR="${STAGE_ROOT}/share/applications"

for df in "${EXPECTED_DESKTOP_FILES[@]}"; do
    p="${APPS_DIR}/${df}"
    if [[ ! -f "${p}" ]]; then
        fail "Missing desktop file: ${p}"
        continue
    fi
    exec_val="$(sed -n 's/^Exec=//p' "${p}" | head -n1 | awk '{print $1}')"
    icon_val="$(sed -n 's/^Icon=//p' "${p}" | head -n1)"
    if [[ -z "${exec_val}" || ! -x "${STAGE_ROOT}/bin/${exec_val}" ]]; then
        fail "Desktop entry ${df} references missing or non-executable binary '${exec_val}'"
    fi
    if [[ -z "${icon_val}" || ! -f "${ICON_DIR}/${icon_val}.svg" ]]; then
        fail "Desktop entry ${df} references missing scalable SVG icon '${icon_val}.svg'"
    fi
done

EXPECTED_ICONS=(
    nova-logo.svg
    app-settings.svg
    app-files.svg
    app-launchpad.svg
    app-terminal.svg
    app-browser.svg
    app-notes.svg
    app-preview.svg
    app-performance.svg
    app-security.svg
    app-updater.svg
    app-backup.svg
)
for icon in "${EXPECTED_ICONS[@]}"; do
    if [[ ! -f "${ICON_DIR}/${icon}" ]]; then
        fail "Missing scalable icon: ${ICON_DIR}/${icon}"
    fi
done

WALLPAPERS_DIR="${STAGE_ROOT}/share/novaos/wallpapers"
for wp in nova-aurora-dark.svg nova-aurora-light.svg; do
    if [[ ! -f "${WALLPAPERS_DIR}/${wp}" ]]; then
        fail "Missing wallpaper: ${WALLPAPERS_DIR}/${wp}"
    fi
done

if [[ ! -f "${STAGE_ROOT}/share/novaos/brand-tokens.json" ]]; then
    fail "Missing brand tokens: ${STAGE_ROOT}/share/novaos/brand-tokens.json"
fi

DOC_DIR=""
for candidate in "${STAGE_ROOT}/share/doc/NovaOS" "${STAGE_ROOT}/share/doc/novaos"; do
    if [[ -d "${candidate}" ]]; then
        DOC_DIR="${candidate}"
        break
    fi
done
if [[ -z "${DOC_DIR}" ]]; then
    fail "Missing documentation directory under ${STAGE_ROOT}/share/doc/"
else
    for doc in ARCHITECTURE.md DEPENDENCIES.md FEATURE_MATRIX.md ROADMAP.md TESTING.md README.md; do
        if [[ ! -f "${DOC_DIR}/${doc}" ]]; then
            fail "Missing installed documentation file: ${DOC_DIR}/${doc}"
        fi
    done
fi

# Verify zero development-only artifacts leaked into runtime staging
if find "${STAGING_DESTDIR}" -type f \( -name '*.a' -o -name '*.h' -o -name '*.hpp' \) | grep -q .; then
    fail "Development static libraries or headers leaked into runtime DESTDIR:"
    find "${STAGING_DESTDIR}" -type f \( -name '*.a' -o -name '*.h' -o -name '*.hpp' \) >&2
fi
if [[ -d "${STAGE_ROOT}/include" ]]; then
    fail "Development include directory exists in runtime staging: ${STAGE_ROOT}/include"
fi

# Verify no hardcoded source or build-tree paths remain in staged binaries or assets
if grep -rIl -F "${REPO_ROOT}" "${STAGING_DESTDIR}" >/dev/null 2>&1 || \
   grep -rIlE '/home/[^/]+/Projects/NovaOS|build/dev-debug|build/stage-release' "${STAGING_DESTDIR}" >/dev/null 2>&1; then
    fail "Hardcoded developer workspace or build-tree paths found in staged artifacts:"
    grep -rIlE "${REPO_ROOT}|/home/[^/]+/Projects/NovaOS|build/dev-debug|build/stage-release" "${STAGING_DESTDIR}" >&2 || true
fi

if [[ "${ERRORS}" -ne 0 ]]; then
    echo "[validate-staging] FAILED with ${ERRORS} error(s)." >&2
    exit 1
fi

echo "[validate-staging] PASS: All ${#EXPECTED_BINS[@]} binaries, ${#EXPECTED_QML_MODULES[@]} QML modules, ${#EXPECTED_DESKTOP_FILES[@]} desktop entries, ${#EXPECTED_ICONS[@]} icons, wallpapers, brand tokens, and docs verified."
if [[ "${KEEP_DESTDIR}" -eq 1 ]]; then
    echo "[validate-staging] Preserved staging directory: ${STAGING_DESTDIR}"
fi
