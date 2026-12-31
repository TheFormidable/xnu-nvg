#!/bin/bash
# tools/k1_metaltest.sh [MetalTest dir]: the MetalTest runs the parity thread asked for, in one go, on a K1 with the NVGMetal of #189/#190
# installed. No sudo. Output: k1-results/metaltest-<date>/ (run logs per pass, the refused NVuc dumps, report.json of the runs).
# MetalFX is never in --only (it aborts the whole process). The five tests that failed on 2026-12-11 with NVG_S3_DUMP_REFUSED
# (the region passes of dispatch_nonuniform_shapes are gone: its failure was bigGrid, 2 x 70000 groups, not the regions).
# After it, tools/k1_oracles.sh (pb47 texel-buffer layouts, pb48 tessellation NVuc; see docs/K1-PLAN.md).
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/xnu-nvg-work/k1/metaltest-src}
[ -x "$M/build/MetalTest" ] || { echo "k1_metaltest.sh: no MetalTest in $M/build"; exit 2; }
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_metaltest.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/metaltest-$(date +%Y%m%d-%H%M%S); mkdir -p "$D/nuvc" || exit 2
ws0=$(pgrep -x WindowServer | head -1)
run() { # name, env..., -- args
  n=$1; shift
  ( cd "$M" && env "$@" perl -e 'alarm 300; exec @ARGV' ./build/MetalTest --libs "$M/build" --tests-only --driver-log --output "$D/$n.json" --only "${ONLY}" ) > "$D/$n.log" 2>&1
  echo "$n rc=$?"; grep -E '^(PASS|FAIL|SKIP) ' "$D/$n.log" | cut -c1-140
}
ONLY=math_precision,int64_math,dispatch_nonuniform_shapes,texture_buffer_offsets
run four NVG_S3_DUMP_REFUSED="$D/nuvc" NVG_TEXEL_BUFFER=1   # texture buffers: mutable set 0 bands (opt-in, first run on a GPU)
# tessellation (#204+: vertex/control stages by the driver's compiler from generated SPIR-V, evaluation and fragment from air2nvvm; opt-in, first
# run on a GPU): the widened layout for the whole process; each stage that fails leaves its reason in the log (NVGMetal's log: pipeline errors)
ONLY=tessellation_quad
run tess NVG_TESSELLATION=1 NVG_S3_DUMP_REFUSED="$D/nuvc"
ws1=$(pgrep -x WindowServer | head -1)
echo "WindowServer $ws0 -> $ws1"; ls -la "$D/nuvc"; echo "$D"
