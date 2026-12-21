#!/bin/bash
# Static inventory for the reviewed NVIDIA driver pack; no GPU or vendor code execution.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
VERSION=${NVG_DRIVER_VERSION:-620.85.02}   # the pinned release being built (driver_versions.py)
DRIVER=$(printenv NVG_DRIVER_DIR || true)
[ -n "$DRIVER" ] || DRIVER="$ROOT/vendor-local/$VERSION"
DRIVER=$(cd "$DRIVER" && pwd -P)
OUT="$ROOT/build/inproc-inventory"
for lib in libEGL_nvidia libnvidia-eglcore libnvidia-glvkspirv; do
  [ -r "$DRIVER/$lib.so.$VERSION" ] || { echo "INPROC_INVENTORY missing $DRIVER/$lib.so.$VERSION" >&2; exit 2; }
done
TOOL="${NVG_READELF:-}"
if [ -z "$TOOL" ]; then
  for name in greadelf llvm-readelf readelf; do
    if command -v "$name" >/dev/null 2>&1; then TOOL=$(command -v "$name"); break; fi
  done
fi
if [ -z "$TOOL" ] && [ -n "${LLVM_CONFIG:-}" ]; then
  TOOL="$(dirname "$LLVM_CONFIG")/llvm-readelf"
fi
if [ -z "$TOOL" ]; then TOOL=/opt/local/libexec/llvm-20/bin/llvm-readelf; fi
command -v "$TOOL" >/dev/null 2>&1 || { echo "INPROC_INVENTORY: set NVG_READELF to GNU or LLVM readelf" >&2; exit 2; }
mkdir -p "$OUT"
# Each invocation records the actual SHA-256 of all discovered libraries.
# Never continue to manifest generation with a failed inventory.
for pair in icd:libEGL_nvidia eglcore:libnvidia-eglcore glvkspirv:libnvidia-glvkspirv; do
  name=${pair%%:*}
  lib=${pair#*:}
  python3 nvprovk.py --driver-dir "$DRIVER" --icd "$lib.so.$VERSION" \
    --readelf "$TOOL" --output "$OUT/$name-report.json"
done
echo "INPROC_INVENTORY PASS $OUT"
