#!/bin/bash
# tools/k1_paridad.sh [MetalTest dir]: what the K1 of 13-dic measures for the parity left (docs/K1-PLAN.md "Paridad 13-dic"), in one go,
# on a K1 with NVGMetal installed. No sudo, no kexts, no reboot.
#   1. kernel side: bar1-auto, xnvg-aspm, xnvg-pm, NVGFB's transforms/HDR (ioreg and this boot's log)
#   2. pb53+pb54 (ICB by GPU): pb-oracle-run.sh --icb with the air2nvvm hook (push-constant tables; device generated commands)
#   3. residency eviction: MetalTest's four tests with NVG_PAGEABLE=1 (the driver's pageable memory); NVG_HEAP32_* lines say what
#      the RM still refuses (the VA reservation after the 0xa3000000 heap)
# Output: k1-results/paridad-<date>/ (summary.txt first: paste it in the thread; commit and push the directory).
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-$HOME/xnu-nvg-work/k1/metaltest-src}
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_paridad.sh: this is not a K1 boot"; exit 2; }
T=$(date +%Y%m%d-%H%M%S); D=$X/k1-results/paridad-$T; mkdir -p "$D" || exit 2
S=$D/summary.txt
{ echo "== boot-args: $(sysctl -n kern.bootargs)"
  echo "== XnuNvgRM"; ioreg -rxw0 -c XnuNvgRM | grep -E '"xnvg-(aspm|pm|pcie|pat|bar1)' | cut -c1-200
  echo "== NVGFramebuffer"; ioreg -rxw0 -c NVGFramebuffer | grep -E '"(nvg-hdr|IOFBScalerInfo|IOFBTransform)"' | cut -c1-200
  echo "== log (this boot)"
  log show --last boot --style compact --predicate 'eventMessage CONTAINS[c] "bar1-auto" OR eventMessage CONTAINS[c] "aspm" OR eventMessage CONTAINS[c] "suspend" OR eventMessage CONTAINS[c] "resume" OR eventMessage CONTAINS[c] "NVGFB: HDR" OR eventMessage CONTAINS[c] "rotation" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "stalling for detach"' 2>/dev/null | tail -60 | cut -c1-220
} > "$S" 2>&1
echo "== pb53+pb54" >> "$S"
bash "$X/shader/nvvm_graphics/pb/pb-oracle-run.sh" "pb53-$T" 300 --icb > "$D/pb53.out" 2>&1
run=$X/shader/nvvm_graphics/pb/runs/pb53-$T
[ -d "$run" ] && tar -C "$run" -cJf "$D/pb53.tar.xz" .
grep -E '^ORACLE (PASS|FAIL|probe|dgc|ip_|ib_|layout)' "$run/o1/probe.log" 2>/dev/null | cut -c1-160 >> "$S"
echo "== NVG_PAGEABLE=1" >> "$S"
if [ -x "$M/build/MetalTest" ]; then
  ( cd "$M" && env NVG_PAGEABLE=1 perl -e 'alarm 300; exec @ARGV' ./build/MetalTest --libs "$M/build" --tests-only --driver-log \
      --output "$D/pageable.json" --only math_precision,int64_math,dispatch_nonuniform_shapes,texture_buffer_offsets ) > "$D/pageable.log" 2>&1
  echo "rc=$?" >> "$S"
  grep -E '^(PASS|FAIL|SKIP) |NVG_HEAP32|pageable' "$D/pageable.log" | sort | uniq -c | head -40 | cut -c1-200 >> "$S"
else echo "no MetalTest in $M/build" >> "$S"; fi
cat "$S"; echo "$D"
