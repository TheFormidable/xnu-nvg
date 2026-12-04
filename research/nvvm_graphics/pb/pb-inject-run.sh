#!/bin/bash
# research/nvvm_graphics/pb/pb-inject-run.sh TAG [SECONDS] : air2nvvm's NVuc into the GPU through VK_KHR_pipeline_binary,
# with no SPIR-V and no hook at pipeline creation. Four processes under the guard of guard.sh (exit 10 on any change):
#   f  control, no hook: P1..P7 as the driver compiles them (P7 = inj.comp, g*3 + 1); exports f/inj-0
#   d  the air2nvvm hook substitutes payload/inj.glvc (air2nvvm's GLVC of payload/inj.ll, + 100000) for inj.comp
#      (map by the SPIR-V's FNV-1a, splice dp,cgopts,opt,local,records as in rounds 9..10); P7 must give g*3 + 100001
#      and its exported d/inj-0 carries air2nvvm's NVuc (the hook also captures it in hook-d/)
#   e  no hook: P8 from d/inj-0 alone, no SPIR-V module: must give g*3 + 100001 again
#   g  no hook: P8 from f/inj-0 (the driver's own binary): g*3 + 1
# A failed submission or fence (exit 3) stops the remaining processes. NVIDIA's disk cache is off in every process.
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, f/ d/ e/ g/ probe.log and binaries, hook-d/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-inject-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
bash "$X/research/nvvm_graphics/interpose/build_macos.sh" || exit 2
. "$P/guard.sh"
H=$X/build/libair2nvvm_hook.dylib; B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
INJ_FNV=$(sed -n 's/.*inj.comp: [0-9]* bytes, FNV-1a \([0-9a-f]*\).*/\1/p' "$P/pb_spv.h")
[ -n "$INJ_FNV" ] || { echo "pb-inject-run.sh: no inj FNV in pb_spv.h"; exit 2; }
mkdir -p "$D" || exit 2
echo "5 fnv:$INJ_FNV $P/payload/inj.glvc" > "$D/inj.map"
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "hook $(shasum -a256 "$H" | cut -c1-64)"; echo "inj.glvc $(shasum -a256 "$P/payload/inj.glvc" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc_all=0
one() {  # one <x> [env...]
  local x=$1; shift
  mkdir -p "$D/$x"
  ( cd "$D/$x" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/$x/glcache" "$@" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$x/probe.log" 2>&1 )
  local rc=$?
  echo "== $x rc=$rc"; grep -E '^(P[0-9]|PB |AIR2NVVM (SUBSTITUTE|interposed|map))' "$D/$x/probe.log" | grep -v ' ascii:' | cut -c1-240
  echo "lowerings in $x: $(grep -c 'AIR2NVVM lower' "$D/$x/probe.log")"
  [ $rc = 0 ] || rc_all=$rc
  [ $rc = 3 ] && return 1
  return 0
}
mkdir -p "$D/hook-d"
one f && \
one d NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-d" NVG_AIR2NVVM_MAP="$D/inj.map" NVG_AIR2NVVM_LOWERDUMP=1 \
      NVG_INPROC_QUIET= NVG_PB_INJ_BIAS=100000 && \
{ [ -f "$D/d/inj-0.bin" ] && one e NVG_PB_INJ_IN="$D/d/inj-0" NVG_PB_INJ_BIAS=100000 || echo "== e skipped: d wrote no inj-0"; } && \
{ [ -f "$D/f/inj-0.bin" ] && one g NVG_PB_INJ_IN="$D/f/inj-0" NVG_PB_INJ_BIAS=0 || echo "== g skipped: f wrote no inj-0"; }
guard_end "$D/env.txt"; g=$?
{ echo "rc $rc_all"; } >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc_all
