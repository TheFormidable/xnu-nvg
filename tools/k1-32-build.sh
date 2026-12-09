#!/usr/bin/env bash
# Compatibility entry point; performs the complete independent build, not a stale K1-30 continuation.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd -P)
[ "$#" -eq 2 ] || { echo "usage: $0 OGKM_TREE OUT_DIR" >&2; exit 2; }
export NVG_OGKM_TREE=$(cd "$1" && pwd -P)
export NVG_BUILD_OUT="$2"
exec bash "$ROOT/tools/build-independent.sh" all
