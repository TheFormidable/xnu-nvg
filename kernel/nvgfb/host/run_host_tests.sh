#!/usr/bin/env bash
# Host unit tests of NVGFramebuffer core against selected NVIDIA KAPI headers (no GPU, no IOKit).
# usage: run_host_tests.sh <selected supported OGKM tree> <out>
set -euo pipefail
T=$(cd "$1" && pwd); mkdir -p "$2"; O=$(cd "$2" && pwd)
NVERSION=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
case "$NVERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported NVIDIA KAPI version: $NVERSION" >&2; exit 2;; esac
NVG_KAPI_VERSION_DEFINE="-DNVGFB_KAPI_VERSION=\"$NVERSION\""
X=$(cd "$(dirname "$0")/.." && pwd)
CC=${CC:-gcc}
inc() {
  local k=$1
  # NVIDIA's headers are third-party: -isystem keeps their own warnings out of our -Werror
  echo "-I$X/include -isystem $k -isystem $T/src/nvidia-modeset/interface -isystem $T/src/common/inc \
        -isystem $T/src/common/sdk/nvidia/inc -isystem $T/kernel-open/common/inc \
        -isystem $T/src/common/unix/common/inc -isystem $T/src/common/shared/inc"
}
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -g -O1"
W="-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers"
# core: the strict warnings the kext build uses on our code
$CC $SAN $W "$NVG_KAPI_VERSION_DEFINE" -Wshadow -Wconversion -Wno-sign-conversion $(inc "$T/src/nvidia-modeset/kapi/interface") \
    -c "$X/src/nvgfb_core.c" -o "$O/nvgfb_core.o"
$CC $SAN $W "$NVG_KAPI_VERSION_DEFINE" -Wshadow -Wconversion -Wno-sign-conversion $(inc "$T/src/nvidia-modeset/kapi/interface") \
    -c "$X/src/nvgfb_gc.c" -o "$O/nvgfb_gc.o"
$CC $SAN $W "$NVG_KAPI_VERSION_DEFINE" $(inc "$T/src/nvidia-modeset/kapi/interface") -c "$X/host/test_core.c" -o "$O/test_core.o"
$CC $SAN -o "$O/test_core" "$O/nvgfb_core.o" "$O/nvgfb_gc.o" "$O/test_core.o"
"$O/test_core" | tee "$O/test_core.txt"
# gamma, hardware cursor and scanout reserve (nvgfb_gc)
$CC $SAN $W "$NVG_KAPI_VERSION_DEFINE" $(inc "$T/src/nvidia-modeset/kapi/interface") -c "$X/host/test_gc.c" -o "$O/test_gc.o"
$CC $SAN -o "$O/test_gc" "$O/nvgfb_core.o" "$O/nvgfb_gc.o" "$O/test_gc.o"
"$O/test_gc" | tee "$O/test_gc.txt"
# the cursor scaling alone, as a black box (docs/reescritura/nvgfb_cursor_scale.md)
$CC $SAN $W -I "$X/include" "$X/host/test_cursor_scale.c" -o "$O/test_cursor_scale"
"$O/test_cursor_scale" | tee "$O/test_cursor_scale.txt"
# HDR capability of the sink from its EDID (nvgfb_hdr), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -Wshadow -Wconversion -pedantic -I "$X/include" "$X/src/nvgfb_hdr.c" "$X/host/test_hdr.c" -o "$O/test_hdr"
"$O/test_hdr" | tee "$O/test_hdr.txt"
# rotated detailed timings WindowServer composites (nvgfb_dtrot.h), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -Wshadow -Wconversion -pedantic -I "$X/include" "$X/host/test_dtrot.c" -o "$O/test_dtrot"
"$O/test_dtrot" | tee "$O/test_dtrot.txt"
# one thread call of a kind at a time without losing a request (nvgfb_once.h, C-144), pure
$CC $SAN -std=c11 -Wall -Wextra -Werror -Wshadow -Wconversion -pedantic -I "$X/include" "$X/host/test_once.c" -o "$O/test_once" -lpthread
"$O/test_once" | tee "$O/test_once.txt"
# pieces to be rewritten, as black boxes (docs/reescritura/nvgfb_{vibrance,rotsizes,timing}.md)
$CC $SAN $W "$X/host/test_vibrance.c" -o "$O/test_vibrance"
"$O/test_vibrance" | tee "$O/test_vibrance.txt"
for t in rotsizes timing; do
  ${CXX:-g++} $SAN -std=c++17 -Wall -Wextra -Werror "$X/host/test_$t.cpp" -o "$O/test_$t"
  "$O/test_$t" | tee "$O/test_$t.txt"
done
sh "$X/host/check_console_reserve.sh"   # C-161
