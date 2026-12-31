#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 300
# what broke on macOS 26: mipmapped textures, long shader names, MetalFX's new selectors, and shader reflection
. "$(dirname "$0")/comun"
[ "$(sw_vers -productVersion 2>/dev/null | cut -d. -f1)" -ge 26 ] 2>/dev/null || { echo "solo en macOS 26"; exit 2; }
falta "$B"; falta "$P/nvgmetal_tahoe"
mal=
for p in tahoe reflect; do
  [ -x "$P/nvgmetal_$p" ] || continue
  sonda "$p" "$1" || mal="$mal $p"
  grep -aE '^FAIL|section [^ ]+ FAIL|^NVGMETAL_[A-Z0-9]+ (PASS|FAIL)' "$1/$p.txt" | head -5
done
[ -z "$mal" ] || { echo "FAIL macOS 26:$mal"; exit 1; }
