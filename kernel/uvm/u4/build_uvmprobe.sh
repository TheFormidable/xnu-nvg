#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# K-UVM U4: build uvmprobe on the Mac (any boot; it touches nothing). Same compiler line as k1-run.sh prepare's k1ladder.
#   kernel/uvm/u4/build_uvmprobe.sh [OGKM_TREE]      -> build/uvmprobe
set -euo pipefail
[ "$(uname -s)" = Darwin ] || { echo "build_uvmprobe.sh: macOS only"; exit 2; }
X=$(cd "$(dirname "$0")/../../.." && pwd)
OGKM=${1:-$HOME/nullmoth-claude/deps/ogkm620}
[ -f "$OGKM/kernel-open/nvidia-uvm/uvm_ioctl.h" ] || { echo "build_uvmprobe.sh: no 620.70.06 tree at $OGKM"; exit 2; }
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror \
  -I "$OGKM/src/common/sdk/nvidia/inc" -I "$OGKM/kernel-open/common/inc" \
  -I "$OGKM/src/nvidia/arch/nvalloc/unix/include" -I "$OGKM/kernel-open/nvidia-uvm" -I "$X/include" \
  "$X/kernel/uvm/u4/uvmprobe.c" "$X/native/rmt_xnvg.c" "$X/native/rmt_fable.c" "$X/native/rmt_table.c" \
  -framework IOKit -framework CoreFoundation -o "$X/build/uvmprobe"
shasum -a 256 "$X/build/uvmprobe"
echo "UVMPROBE BUILD PASS"
