#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 900
# Metal 4 (macOS 26): render, compute, ray tracing and motion, sparse, tensors, MetalFX and MPSGraph
. "$(dirname "$0")/comun"
[ "$(sw_vers -productVersion 2>/dev/null | cut -d. -f1)" -ge 26 ] 2>/dev/null || { echo "Metal 4 solo existe en macOS 26"; exit 2; }
falta "$B"; falta "$P/nvgmetal_metal4"
mal=
for p in metal4 metal4x metal4rt motion metal4sparse tensor metal4fx mpsg; do
  [ -x "$P/nvgmetal_$p" ] || continue
  sonda "$p" "$1" || mal="$mal $p"
  grep -aE 'section [^ ]+ FAIL|^NVGMETAL_[A-Z0-9]+ (PASS|FAIL)' "$1/$p.txt"
done
[ -z "$mal" ] || { echo "FAIL Metal 4:$mal"; exit 1; }
