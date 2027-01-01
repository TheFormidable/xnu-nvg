#!/bin/bash
# shader/nvvm_graphics/pb/pb-run.sh TAG [SECONDS] : the S3 probe (test_pipeline_binary.c) on the RTX 5050 through this
# checkout's build/libnvg_vulkan.dylib, in three processes, all under the guard of guard.sh
# (exit 10 on any change):
#   a  P0 P1 P2 P4   export the pipeline and shader-object binaries, re-import them in the same process
#   b  P0 P1 P2 P3 P4  the same plus a pipeline from binaries with no SPIR-V module (NVG_PB_NOSPIRV=1)
#   c  P5            a new process: a pipeline from a's pb-0.{key,bin} alone, no SPIR-V module
# With PB_HOOK=1 every process runs under the air2nvvm hook in capture mode (NVG_LINK_INTERPOSE, no map): the hook
# saves the driver's GLVC and NVuc of every compile and the lowering input with its pipeline layout (LOWERDUMP) in
# <run>/hook-<x>/, and logs each SPIR-V lowering, so the blobs
# can be searched for the NVuc and b/c show whether a binary re-import lowers any SPIR-V. NVIDIA's disk cache is off.
# Results: shader/nvvm_graphics/pb/runs/TAG/{env.txt, a/ b/ c/ with probe.log, pb-*.key/bin, so-0.bin}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/shader/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
H=""
if [ "${PB_HOOK:-0}" = 1 ]; then bash "$X/shader/nvvm_graphics/interpose/build_macos.sh" || exit 2; H=$X/build/libair2nvvm_hook.dylib; fi
mkdir -p "$D" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  [ -n "$H" ] && echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"
  env | grep -E '^(NVG_|PB_)' | sed 's/^/env /'; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc_all=0
one() {  # one <x> [env...]
  local x=$1; shift
  mkdir -p "$D/$x" "$D/hook-$x"
  ( cd "$D/$x" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/hook-$x/glcache" \
      ${H:+NVG_LINK_INTERPOSE=$H NVG_AIR2NVVM_DIR=$D/hook-$x NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1} "$@" \
      "$X/tools/run_to.sh" "$S" "$B" "$ICD" > "$D/$x/probe.log" 2>&1 )
  local rc=$?
  echo "== $x rc=$rc"; grep -E '^(P[0-9]|PB )' "$D/$x/probe.log" | cut -c1-240
  [ -n "$H" ] && echo "hook $x: $(grep -c 'AIR2NVVM lower' "$D/$x/probe.log") SPIR-V lowerings"
  [ $rc = 0 ] || rc_all=$rc
  [ $rc = 3 ] && return 1   # uncertain GPU state: no further process
  return 0
}
one a && one b NVG_PB_NOSPIRV=1 && { [ -f "$D/a/pb-0.bin" ] && one c NVG_PB_IN="$D/a/pb-0" NVG_PB_NOSPIRV=1 || echo "== c skipped: a wrote no pb-0"; }
echo "rc $rc_all" >> "$D/env.txt"
guard_end "$D/env.txt" || exit 10
exit $rc_all
