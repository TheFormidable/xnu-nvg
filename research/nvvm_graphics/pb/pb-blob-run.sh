#!/bin/bash
# research/nvvm_graphics/pb/pb-blob-run.sh TAG [SECONDS] [name:bias ...] (default: pb4's x1 x2 x4 x6; pb5 is
# "y1:100000 y2:100000 y3:100000 y4:100000") : pipeline binaries composed offline (payload/blobs, README
# there) created with no SPIR-V module and no hook (P8), one process each, under the guard of guard.sh (exit 10 on any
# change). Which parts of the blob the driver uses decides whether the path without SPIR-V needs a driver export at all.
# A failed submission or fence (exit 3) stops the remaining processes.
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, <blob>/probe.log}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}; shift $(( $# < 2 ? $# : 2 ))
SPECS=${*:-x1:100000 x2:100000 x4:100000 x6:0}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-blob-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in "$P"/payload/blobs/*.bin; do echo "blob $(basename "$f") $(shasum -a256 "$f" | cut -c1-64)"; done
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc_all=0
for spec in $SPECS; do
  x=${spec%%:*}; bias=${spec#*:}
  mkdir -p "$D/$x"
  ( cd "$D/$x" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_INJ_IN="$P/payload/blobs/$x" NVG_PB_INJ_BIAS=$bias \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$x/probe.log" 2>&1 )
  rc=$?
  echo "== $x (expects +$bias if only the NVuc decides) rc=$rc"; grep -E '^(P8 (pipeline|dispatch|binary)|PB )' "$D/$x/probe.log" | cut -c1-200
  [ $rc = 0 ] || rc_all=$rc
  [ $rc = 3 ] && break
done
guard_end "$D/env.txt"; g=$?
echo "rc $rc_all" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc_all
