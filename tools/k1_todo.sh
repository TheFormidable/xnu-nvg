#!/bin/bash
# tools/k1_todo.sh [MetalTest dir]: every automatic check of a K1 boot, in one command, with the installed NVGMetal.
# No sudo. Reads ioreg (PAT, PCIe, framebuffer and accelerator counters), runs every MetalTest test except MetalFX
# (its failure aborts the process), the micro benchmarks and the 3D scene, then tools/k1_collect.sh.
# Output: k1-results/todo-<date>/ plus the collect directory that k1_collect.sh prints.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/nullmoth-claude/k1/metaltest-src}
[ -x "$M/build/MetalTest" ] || { echo "k1_todo.sh: no MetalTest in $M/build"; exit 2; }
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_todo.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/todo-$(date +%Y%m%d-%H%M%S); mkdir -p "$D/nuvc" || exit 2
ws0=$(pgrep -x WindowServer | head -1)
{
  sysctl -n kern.bootargs
  ioreg -rxw0 -c XnuNvgRM | grep -E 'xnvg-pat|xnvg-pcie'
  ioreg -rxw0 -c NVGFramebuffer | grep -E 'nvg-hdr|gamma-|cursor-|vbl-|poll-|nvgfb-flips'
  ioreg -rxw0 -c NVGAccelerator | grep -E 'pace-|nvga-copy-stats|pipe-transactions'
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
run micro 600 --micro-only
run scene 300 --scene-only --preset light --seconds 20 --warmup-seconds 2
grep -E '^(PASS|FAIL) +micro_(bandwidth|cb_roundtrip|texture_upload)|^RESULT' "$D"/micro.log "$D"/scene.log | sed "s|$D/||" | cut -c1-240
echo "WindowServer $ws0 -> $(pgrep -x WindowServer | head -1)"
"$X/tools/k1_collect.sh" 45
echo "results: $D"
