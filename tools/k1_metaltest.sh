#!/bin/bash
# tools/k1_metaltest.sh [MetalTest dir]: the MetalTest runs the parity thread asked for, in one go, on a K1 with the NVGMetal of #189/#190
# installed. No sudo. Output: k1-results/metaltest-<date>/ (run logs per pass, the refused NVuc dumps, report.json of the five).
# MetalFX is never in --only (it aborts the whole process). Pass 1: the five failing tests with NVG_S3_DUMP_REFUSED. Passes 2-4:
# dispatch_nonuniform_shapes alone, normal, NVG_REGION_DEBUG=1, NVG_REGION_DEBUG=2.
# After it, tools/k1_oracles.sh (pb47 texel-buffer layouts, pb48 tessellation NVuc; see docs/K1-PLAN.md).
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/nullmoth-claude/k1/metaltest-src}
[ -x "$M/build/MetalTest" ] || { echo "k1_metaltest.sh: no MetalTest in $M/build"; exit 2; }
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_metaltest.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/metaltest-$(date +%Y%m%d-%H%M%S); mkdir -p "$D/nuvc" || exit 2
ws0=$(pgrep -x WindowServer | head -1)
run() { # name, env..., -- args
  n=$1; shift
  ( cd "$M" && env "$@" perl -e 'alarm 300; exec @ARGV' ./build/MetalTest --libs "$M/build" --tests-only --driver-log --output "$D/$n.json" --only "${ONLY}" ) > "$D/$n.log" 2>&1
  echo "$n rc=$?"; grep -E '^(PASS|FAIL|SKIP) ' "$D/$n.log" | cut -c1-140
}
ONLY=math_precision,int64_math,dispatch_nonuniform_shapes,texture_buffer_offsets,tessellation_quad
run five NVG_S3_DUMP_REFUSED="$D/nuvc"
ONLY=dispatch_nonuniform_shapes
run dispatch-normal X=1
run dispatch-region1 NVG_REGION_DEBUG=1
run dispatch-region2 NVG_REGION_DEBUG=2
ws1=$(pgrep -x WindowServer | head -1)
echo "WindowServer $ws0 -> $ws1"; ls -la "$D/nuvc"; echo "$D"
