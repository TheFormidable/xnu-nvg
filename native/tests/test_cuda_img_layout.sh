#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# The CUDA descriptors and constants that phase i of rt_probe writes by hand (native/inproc/rt_probe_cuda_img_abi.h)
# against NVIDIA's cuda.h: native/tests/test_cuda_img_layout.c only has to compile. The CUDA toolkit's headers are
# not kept in this repository: NVG_CUDA_INCLUDE, else vendor-local/cuda-sdk/include (tools/cuda-toolkit.sh DIR sdk).
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
C=${NVG_CUDA_INCLUDE:-$X/vendor-local/cuda-sdk/include}
die() { echo "CUDA_IMG_LAYOUT FAIL: $*"; exit 1; }
[ -f "$C/cuda.h" ] || die "no cuda.h in $C (NVG_CUDA_INCLUDE)"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -I"$C" -I"$X/native/inproc" -c "$X/native/tests/test_cuda_img_layout.c" -o "$T/t.o" \
  || die "rt_probe_cuda_img_abi.h is not what cuda.h says"
echo "CUDA_IMG_LAYOUT PASS (cuda.h of CUDA $(sed -n 's/^#define CUDA_VERSION \([0-9]*\).*/\1/p' "$C/cuda.h" | head -1))"
