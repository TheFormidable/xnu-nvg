#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Every Metal 4 GPU probe, one after the other under the GPU lock, with the bundle of metal/frontal/build_macos.sh's
# output directory (nothing is installed). Prints each probe's failures and verdict; the full logs stay in <out>/.
#   tools/metal4_pruebas.sh [probe ...]   (default: all; METAL4_OUT: the output directory, else the worktree's sibling "out")
here=$(cd "$(dirname "$0")" && pwd)
OUT=$(cd "${METAL4_OUT:-$here/../../../../out}" && pwd) || exit 2
lock=$OUT/../../.gpu-lock
[ -x "$OUT/nvgmetal_metal4" ] || { echo "no hay sondas en $OUT"; exit 2; }
until mkdir "$lock" 2>/dev/null; do echo "GPU ocupada: $(cat "$lock/owner" 2>/dev/null)"; sleep 5; done
trap 'rm -rf "$lock"' EXIT
echo 'metal4_pruebas' > "$lock/owner"
[ $# -gt 0 ] || set -- metal4 metal4x metal4rt motion metal4sparse tensor metal4fx mpsg
for p in "$@"; do
  log=$OUT/probe-$p.log
  NVGMETAL_RAYTRACING=1 perl -e 'alarm 120; exec @ARGV' "$OUT/nvgmetal_$p" "$OUT/NVGMetal.bundle" > "$log" 2>&1
  rc=$?
  echo "== $p (rc=$rc)"
  grep -E 'section [^ ]+ FAIL|^NVGMETAL_[A-Z0-9]+ (PASS|FAIL)|Xid|^256x256x256|^temporal:|^framegen:|^mpsg|^apple |^depth [0-9]|^color-map|^indirect-threads|^stitched' "$log"
  grep -m3 -E 'not done|command buffer:|refus' "$log" | cut -c1-200
done
