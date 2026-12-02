#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRESET="${1:-dev-debug}"

if ! command -v cmake >/dev/null 2>&1 || ! command -v ninja >/dev/null 2>&1 || ! command -v g++ >/dev/null 2>&1; then
    echo "Missing build tools. Run ./scripts/check-deps.sh to see required Fedora packages." >&2
    exit 1
fi

cmake -S "$ROOT_DIR" --preset "$PRESET"
