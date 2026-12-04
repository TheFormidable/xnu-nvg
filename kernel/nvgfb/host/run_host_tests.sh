#!/usr/bin/env bash
# Host unit tests of the NVGFramebuffer core against NVIDIA's official 620.70.06 headers (no GPU, no IOKit).
# usage: run_host_tests.sh <open-gpu-kernel-modules 620.70.06 tree> <out> [nullmoth fork tree]
# With the fork tree, also reports how far the fork's patched nvkms-kapi.h (620-color-range.patch) moves the
# request structs: the reason the bridge build (F1) must be compiled against the fork's header, never mixed.
set -euo pipefail
T=$(cd "$1" && pwd); mkdir -p "$2"; O=$(cd "$2" && pwd)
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
$CC $SAN $W -Wshadow -Wconversion -Wno-sign-conversion $(inc "$T/src/nvidia-modeset/kapi/interface") \
    -c "$X/src/nvgfb_core.c" -o "$O/nvgfb_core.o"
$CC $SAN $W $(inc "$T/src/nvidia-modeset/kapi/interface") -c "$X/host/test_core.c" -o "$O/test_core.o"
$CC $SAN -o "$O/test_core" "$O/nvgfb_core.o" "$O/test_core.o"
"$O/test_core" | tee "$O/test_core.txt"

if [ $# -ge 3 ]; then
  F=$(cd "$3" && pwd)
  FH=$(bash "$X/host/prep_fork_header.sh" "$T" "$F" "$O/forkabi")
  cat > "$O/abi.c" <<'EOF'
#include <stdio.h>
#include "nvkms-kapi.h"
int main(void) { printf("%zu %zu\n", sizeof(struct NvKmsKapiRequestedModeSetConfig), sizeof(struct NvKmsKapiHeadModeSetConfig)); return 0; }
EOF
  $CC $(inc "$T/src/nvidia-modeset/kapi/interface") "$O/abi.c" -o "$O/abi_official"
  $CC $(inc "$FH") "$O/abi.c" -o "$O/abi_fork"
  read -r ro ho < <("$O/abi_official"); read -r rf hf < <("$O/abi_fork")
  echo "abi official: RequestedModeSetConfig=$ro HeadModeSetConfig=$ho"
  echo "abi fork:     RequestedModeSetConfig=$rf HeadModeSetConfig=$hf"
  [ "$ro" != "$rf" ] && echo "abi: DIFFERENT -> the F1 bridge build must use the fork header (NVGFB_KAPI_ABI=nullmoth)"
  # the same core and tests, built with the fork's layout (what the F1 bridge kext is compiled with)
  $CC $SAN $W -DNVGFB_KAPI_ABI_NULLMOTH=1 $(inc "$FH") -c "$X/src/nvgfb_core.c" -o "$O/nvgfb_core_fork.o"
  $CC $SAN $W -DNVGFB_KAPI_ABI_NULLMOTH=1 $(inc "$FH") -c "$X/host/test_core.c" -o "$O/test_core_fork.o"
  $CC $SAN -o "$O/test_core_fork" "$O/nvgfb_core_fork.o" "$O/test_core_fork.o"
  "$O/test_core_fork" | sed 's/^/fork-abi /' | tee "$O/test_core_fork.txt"
fi
