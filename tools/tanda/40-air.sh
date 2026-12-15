#!/bin/bash
# tools/tanda/40-air.sh RESULTADOS: AIR -> NVVM on the GPU (NVG-AIR), the rows closed on the CPU or with an open GPU failure:
# rog (S6), amplification (M10), barycentrics (S7), stencil export (S3), sample positions (M9) from nvgmetal_render;
# stage-in (M8), simdgroup_matrix (S4), function tables (M5), dynamic libraries (M6) from nvgmetal_compute; the audit
# fixtures (S10, audit*.metal: every kernel/fragment to a pipeline) with sondas/airpipes.m; ray tracing (M36, opt-in
# NVGMETAL_RAYTRACING=1). Offscreen only, no sudo, every run under a timeout (< 5 min in all).
R=${1:?carpeta de resultados}; mkdir -p "$R/bin" || exit 2
. "$(dirname "$0")/lib-probes.sh"
probes_ok AIR || exit 0
echo "probes: $P  bundle: $B" > "$R/where.txt"
run_probe render 90 ""
L=$R/render.log
# S6: the pipeline must build (raster_order_group translated); the ordering itself is not announced
# (areRasterOrderGroupsSupported NO, as the reference driver): NVIDIA's own interlock from SPIR-V loses increments
# on this stack too (ronda 25, research/nvvm_graphics/pb/fsi), so a lost-increment count is reported, not failed
if grep -aq '^pipeline rog *ok (areRasterOrderGroupsSupported 0)' "$L"; then
  chk SKIP AIR S6 "rog: pipeline ok, ordering not announced (driver's own interlock does not serialize here, M42): $(grep -a '^rog:' "$L" | head -1 | cut -c1-120)"
else section "$L" AIR S6  rog; fi
section "$L" AIR M10 amplification
section "$L" AIR S7  barycentrics
section "$L" AIR S3  stencil-export
section "$L" AIR M9  sample-positions
run_probe compute 90 ""
L=$R/compute.log
section "$L" AIR M8  stagein
section "$L" AIR S4  simdmat
section "$L" AIR M5  vft
section "$L" AIR M6  'dylib' '^dylib (linked|preloaded):'
grep -aq "objc_release\|zombie\|Segmentation" "$L" && chk FAIL AIR M6 "compute exit: $(grep -a 'objc_release\|zombie\|Segmentation' "$L" | head -1 | cut -c1-150)" \
  || { [ "$(cat "$L.rc")" = 0 ] && chk PASS AIR M6 "compute exits cleanly ($(grep -a '^NVGMETAL_COMPUTE' "$L" | tail -1))"; }
# the audit fixtures through the installed bundle (Apple's front end on the Mac, then ours)
F=$X/research/nvvm_graphics/air2nvvm/fixtures/audit-src
if xcrun clang -fobjc-arc -O1 -w -framework Foundation -framework Metal -framework IOKit "$X/tools/tanda/sondas/airpipes.m" -o "$R/bin/airpipes" > "$R/airpipes.build.txt" 2>&1; then
  for s in audit audit3; do   # audit2* are the dylib fixtures (M6, above)
    to 60 "$R/bin/airpipes" "$B" "$F/$s.metal" a_tile > "$R/airpipes-$s.txt" 2>&1; rc=$?
    l=$(grep -a '^AIRPIPES' "$R/airpipes-$s.txt" | tail -1)
    if [ $rc = 142 ]; then chk FAIL AIR S10 "$s.metal: airpipes hung"
    elif [[ $l == 'AIRPIPES PASS'* ]]; then chk PASS AIR S10 "$s.metal: $l"
    else chk FAIL AIR S10 "$s.metal rc=$rc: ${l:-?}; $(grep -a 'refused' "$R/airpipes-$s.txt" | grep -v expected | head -2 | tr '\n' ';' | cut -c1-200)"; fi
  done
else chk FAIL AIR S10 "airpipes does not build: $(head -1 "$R/airpipes.build.txt")"; fi
# ray tracing (M36: rays failed on the GPU so far; opt-in)
if [ -x "$P/nvgmetal_rt" ]; then
  run_probe rt 60 "" NVGMETAL_RAYTRACING=1
  l=$(grep -a '^NVGMETAL_RT' "$R/rt.log" | tail -1 | cut -c1-200)
  # M36 is on hold (Isaac) and not announced (supportsRaytracing NO): a failure is reported, not counted
  if [[ $l == *PASS* ]]; then chk PASS AIR M36 "$l"; else chk SKIP AIR M36 "en pausa, sin anunciar; rc=$(cat "$R/rt.log.rc"): ${l:-$(grep -a '^FAIL' "$R/rt.log" | head -2 | tr '\n' ';' | cut -c1-200)}"; fi
fi
exit 0
