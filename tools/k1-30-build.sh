#!/usr/bin/env bash
# Compatibility entry point. The independent build orchestrator now owns setup and build ordering.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd -P)
[ "$#" -eq 3 ] || { echo "usage: $0 OGKM_TREE VENDOR_LOCAL OUT_DIR" >&2; exit 2; }
export NVG_OGKM_TREE=$(cd "$1" && pwd -P)
export NVG_VENDOR_ROOT=$(cd "$2" && pwd -P)
export NVG_DRIVER_DIR="$NVG_VENDOR_ROOT/620.70.06"
export NVG_VULKAN_HEADERS_DIR="$NVG_VENDOR_ROOT/Vulkan-Headers"
export NVG_BUILD_OUT="$3"
exec bash "$ROOT/tools/build-independent.sh" all
