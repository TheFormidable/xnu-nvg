#!/bin/bash
# Host test of the shared probe RM client (k1rm.h). Needs the 620.70.06 open kernel tree: test_k1rm.sh [OGKM]
set -euo pipefail
K=$(cd "$(dirname "$0")" && pwd); X=$(cd "$K/../.." && pwd); O=${1:-${OGKM:-/tmp/ogkm-full}}
[ -f "$O/src/common/sdk/nvidia/inc/nvos.h" ] || { echo "K1RM SKIP: no 620.70.06 tree at $O"; exit 0; }
out="${TMPDIR:-/tmp}/test_k1rm.$$"; trap 'rm -f "$out"' EXIT
${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Werror -I "$O/src/common/sdk/nvidia/inc" -I "$O/kernel-open/common/inc" \
  -I "$O/src/nvidia/arch/nvalloc/unix/include" -I "$X/include" -I "$K" "$K/test_k1rm.c" -o "$out"
"$out"
