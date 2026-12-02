#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRESET="${1:-dev-debug}"

if [[ ! -d "$ROOT_DIR/build/$PRESET" ]]; then
    "$ROOT_DIR/scripts/configure.sh" "$PRESET"
fi

cmake --build --preset "$PRESET"

if command -v cargo >/dev/null 2>&1; then
    cargo build --manifest-path "$ROOT_DIR/system/Cargo.toml"
else
    echo "Skipping Rust services build: cargo is not installed."
fi
