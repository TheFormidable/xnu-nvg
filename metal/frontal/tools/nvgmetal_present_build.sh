#!/bin/bash
# Build the F3 presentation probe on the Mac (CPU only: nothing is loaded, installed or run on the GPU).
#   metal/frontal/tools/nvgmetal_present_build.sh OUT_DIR
# Writes OUT_DIR/nvgmetal_present (public Metal, IOSurface, AppKit and QuartzCore only). Run it in a GPU window:
#   OUT_DIR/nvgmetal_present OUT_DIR/NVGMetal.bundle [NVGAccelerator] [--frames N] [--no-window]
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS only" >&2; exit 2; }
[ $# -eq 1 ] || { echo "usage: $0 OUT_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
OUT=$1; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
xcrun --sdk macosx clang -arch "$(uname -m)" -mmacosx-version-min=26.0 -O1 -g -fobjc-arc -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -Wno-unused-parameter "$here/nvgmetal_present.m" \
  -framework Foundation -framework AppKit -framework Metal -framework QuartzCore -framework IOSurface -framework IOKit \
  -o "$OUT/nvgmetal_present"
echo "NVGMETAL_PRESENT_BUILD PASS $OUT/nvgmetal_present"
