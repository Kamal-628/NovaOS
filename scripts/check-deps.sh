#!/usr/bin/env bash
set -euo pipefail

missing_pkgs=()

check_cmd() {
    local cmd="$1"
    local pkg="$2"
    if command -v "$cmd" >/dev/null 2>&1; then
        printf "[OK]      %-16s %s\n" "$cmd" "$(command -v "$cmd")"
    else
        printf "[MISSING] %-16s (Fedora package: %s)\n" "$cmd" "$pkg"
        missing_pkgs+=("$pkg")
    fi
}

check_cmd cmake cmake
check_cmd ninja ninja-build
check_cmd g++ gcc-c++
check_cmd ctest cmake
check_cmd rustc rust
check_cmd cargo cargo

if [[ ! -d /usr/include/qt6/QtQuick ]]; then
    echo "[MISSING] Qt6 C++ headers (Fedora packages: qt6-qtbase-devel qt6-qtdeclarative-devel)"
    missing_pkgs+=(qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtwayland-devel qt6-qtsvg-devel qt6-qttools-devel)
else
    echo "[OK]      Qt6 headers      /usr/include/qt6"
fi

if [[ ! -d /usr/include/gtest ]]; then
    echo "[OPTIONAL] GoogleTest headers missing (Fedora package: gtest-devel)"
else
    echo "[OK]      GTest headers    /usr/include/gtest"
fi

if [[ ${#missing_pkgs[@]} -gt 0 ]]; then
    readarray -t unique_pkgs < <(printf '%s\n' "${missing_pkgs[@]}" | awk '!seen[$0]++')
    echo
    echo "Missing required Fedora build dependencies. Install them manually with:"
    echo "  sudo dnf5 install -y ${unique_pkgs[*]}"
    exit 1
fi

echo
echo "All required build dependencies are present."
