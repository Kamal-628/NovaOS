#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PRESET="${1:-dev-debug}"
BIN="$ROOT_DIR/build/$PRESET/desktop/nova-shell/nova-shell"

if [[ ! -x "$BIN" ]]; then
    echo "nova-shell binary not found at $BIN. Run ./scripts/build.sh first." >&2
    exit 1
fi

exec "$BIN"
