#!/bin/bash
# tools/k1_todo.sh [MetalTest dir]: every automatic check of a K1 boot, in one command, with the installed NVGMetal.
# No sudo. Reads ioreg (PAT, PCIe, framebuffer and accelerator counters), runs every MetalTest test except MetalFX
# (its failure aborts the process), the micro benchmarks and the 3D scene, then tools/k1_collect.sh.
# Output: k1-results/todo-<date>/ plus the collect directory that k1_collect.sh prints.
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/xnu-nvg-work/k1/metaltest-src}
[ -x "$M/build/MetalTest" ] || { echo "k1_todo.sh: no MetalTest in $M/build"; exit 2; }
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_todo.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/todo-$(date +%Y%m%d-%H%M%S); mkdir -p "$D/nuvc" || exit 2
ws0=$(pgrep -x WindowServer | head -1)
{
  sysctl -n kern.bootargs
  ioreg -rxw0 -c XnuNvgRM | grep -E 'xnvg-pat|xnvg-pcie'
  ioreg -rxw0 -c NVGFramebuffer | grep -E 'nvg-hdr|gamma-|cursor-|vbl-|poll-|nvgfb-flips'
  ioreg -rxw0 -c NVGAccelerator | grep -E 'pace-|nvga-copy-stats|pipe-transactions|nvga-lock-waits'
  ioreg -rxw0 -c NVGFramebuffer | grep -E 'IOFBCurrentPixelClock|IOFBTransform'
  "$X/tools/nvg-smi"
  "$X/metal/install/nvgmetal_install.sh" status
} > "$D/ioreg.txt" 2>&1
grep -E 'boot|xnvg-pat|xnvg-pcie|frontal' "$D/ioreg.txt" | cut -c1-200
run() { # name, seconds, MetalTest arguments
  n=$1; t=$2; shift 2
  ( cd "$M" && NVG_S3_DUMP_REFUSED="$D/nuvc" perl -e 'alarm shift; exec @ARGV' "$t" ./build/MetalTest --libs "$M/build" --output "$D/$n.json" "$@" ) > "$D/$n.log" 2>&1
  echo "$n rc=$? $(grep -E '^PASS [0-9]' "$D/$n.log" | cut -c1-40)"; grep -E '^FAIL ' "$D/$n.log" | cut -c1-160
}
ONLY=$("$M/build/MetalTest" --list-tests 2>/dev/null | awk '$1=="tests" && $2 !~ /metalfx/{print $2}' | tr '\n' ',' | sed 's/,$//')
run tests 600 --tests-only --driver-log --only "$ONLY"
# capacidades pendientes (supportsFamily Common1/2/3, Mac2, BC, MSAA, ARGBUF Tier2): las mismas pruebas con los
# claims respondidos SI solo en este proceso (NVGMETAL_PROBE_CLAIMS); lo que pase aqui se enciende en nvgmetal-caps.json
PROBE=FAMILY_COMMON1,FAMILY_COMMON2,FAMILY_COMMON3,FAMILY_MAC2,BC,ARGBUF_TIER2,SAMPLES_2,SAMPLES_4,SAMPLES_8
NVGMETAL_PROBE_CLAIMS=$PROBE run tests-probe 900 --tests-only --driver-log --only "$ONLY"
grep -E '^(PASS|FAIL|UNSUPPORTED) ' "$D/tests-probe.log" | awk '{print $1}' | sort | uniq -c | tr '\n' ' '; echo
diff <(grep -E '^UNSUPPORTED ' "$D/tests.log" | awk '{print $2}' | sort) <(grep -E '^UNSUPPORTED ' "$D/tests-probe.log" | awk '{print $2}' | sort) | sed 's/^/probe-diff /'
run micro 600 --micro-only
run scene 300 --scene-only --preset light --seconds 20 --warmup-seconds 2
grep -E '^(PASS|FAIL) +micro_(bandwidth|cb_roundtrip|texture_upload)|^RESULT' "$D"/micro.log "$D"/scene.log | sed "s|$D/||" | cut -c1-240
echo "WindowServer $ws0 -> $(pgrep -x WindowServer | head -1)"
"$X/tools/k1_collect.sh" 45
echo "results: $D"
