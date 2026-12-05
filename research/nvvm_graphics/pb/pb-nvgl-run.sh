#!/bin/bash
# research/nvvm_graphics/pb/pb-nvgl-run.sh TAG [SECONDS] [--table|--export] : pb40, NVGMetal's compute pipeline layout (set 0 =
# binding 640 uniform buffer dynamic, the 31-entry address table; 48 B of push constants; metal/core/nvg_device.c) on the
# RTX 5050, P19 of test_pipeline_binary.c. Every buffer by device address through the table at a dynamic offset.
#   (pb-gkey-run.sh --nvgl TAG [SECONDS]) round 1, the oracle for the resolved record words of that layout:
#     c1  nvgl.comp and nvgls.comp (table, push words, threadgroup memory) from SPIR-V under the air2nvvm hook in capture
#         mode with NVG_AIR2NVVM_LOWERDUMP=1 (no map: nothing is substituted): each must dispatch 4096/4096, and hook-c1/
#         gets the driver's GLVC, state, NVuc and Lower's descriptor layout entries of this layout (derive_resolved.py)
#     c2  the same with no hook
#   (pb-gkey-run.sh --nvgl2 TAG [SECONDS], --table) round 2: nvglTable and nvglTableShared (air2nvvm/fixtures/metal-src/
#     nvgl.ll) through nvg_shader_compute_pipeline in the probe's process (NVG_PB_SHADER build: libair2nvvm, NVIDIA's
#     compiler, S3), the record words resolved from payload/nvgl/rules.txt and layout.txt (round 1, derived in the cloud):
#     t1  each kernel twice (key donated once, then cached): every dispatch 4096/4096
#     t2  the same in a new process with t1's key file (no donation)
#   (pb-gkey-run.sh --nvgl3 TAG [SECONDS], --export) round 3 (pb40c), after pb40b's Xid 13 (nvglTable from AIR, MMU
#     fault): the driver's own pipelines of that layout exported, to compare their state block with nvg_s3_state_compute
#     (derived from storage-buffer-only exports, pb2-pb8), which may lack the dynamic uniform buffer's constant bank:
#     e1  nvgl.comp and nvgls.comp from SPIR-V with CAPTURE_DATA (the c2 run of round 1, which dispatched 4096/4096),
#         each exported as nvgl-0/nvgls-0.{key,bin}; nvg_s3_keys' compute donor on the same layout, created and
#         exported only (donor-0.{key,bin}, never dispatched). No hook, no AIR, nothing of ours on the GPU.
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, cN|tN/probe.log, hook-c1/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb; RA=$X/research/nvvm_graphics
T=${1:?tag}; S=${2:-60}; TABLE=0; [ "${3:-}" = --table ] && TABLE=1; [ "${3:-}" = --export ] && TABLE=2
D=$P/runs/$T; NV=$P/payload/nvgl
[ -e "$D" ] && { echo "pb-nvgl-run.sh: $D exists"; exit 2; }
if [ $TABLE = 1 ]; then
  [ -f "$NV/rules.txt" ] && [ -f "$NV/layout.txt" ] || { echo "pb-nvgl-run.sh: no payload/nvgl/rules.txt and layout.txt (round 1, derived in the cloud)"; exit 2; }
  mkdir -p "$P/runs"; bash "$RA/air2nvvm/build_macos.sh" > "$P/runs/.build_a2n-$T.log" 2>&1 \
    || { echo "pb-nvgl-run.sh: air2nvvm/build_macos.sh failed"; tail -5 "$P/runs/.build_a2n-$T.log"; exit 2; }
  grep -E '^(AIR2NVVM_BUILD|glvc )' "$P/runs/.build_a2n-$T.log"
  NVG_PB_SHADER=1 bash "$P/build_macos.sh" || exit 2
  # the ICD facade exports nvg_backend_vendor_symbol_v1 (NVIDIA's compiler in this process, pb33): rebuilt from this checkout
  bash "$X/native/build_inproc.sh" > "$P/runs/.build_inproc-$T.log" 2>&1 || { echo "pb-nvgl-run.sh: build_inproc.sh failed"; tail -5 "$P/runs/.build_inproc-$T.log"; exit 2; }
elif [ $TABLE = 2 ]; then
  bash "$P/build_macos.sh" || exit 2
else
  bash "$P/build_macos.sh" || exit 2
  bash "$RA/interpose/build_macos.sh" || exit 2
fi
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; H=$X/build/libair2nvvm_hook.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  [ $TABLE = 0 ] && echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  [ $TABLE != 1 ] && sed -n 's/^\/\* \(nvgls\{0,1\}\.comp: .*\) \*\/$/spirv \1/p' "$P/pb_spv.h"
  [ $TABLE = 1 ] && for f in air2nvvm/fixtures/metal-src/nvgl.ll pb/payload/nvgl/rules.txt pb/payload/nvgl/layout.txt; do
    echo "file $f $(shasum -a256 "$RA/$f" | cut -c1-64)"; done
  [ $TABLE = 1 ] && echo "libair2nvvm $(shasum -a256 "$X/build/libair2nvvm.a" | cut -c1-64)"
  echo "uptime $(sysctl -n kern.boottime 2>/dev/null)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
one() {   # name, then the probe's environment
  local n=$1; shift; mkdir -p "$D/$n"
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/$n/glcache" "$@" "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  local r=$?; echo "== $n rc=$r"; grep -E '^(P0 device|P15 |P19 |PB )' "$D/$n/probe.log" | cut -c1-220
  [ $r = 0 ] || rc=$r
  return $r
}
if [ $TABLE = 0 ]; then
  mkdir -p "$D/hook-c1"
  one c1 NVG_PB_NVGL=1 NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-c1" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
  r=$?; echo "hook c1: $(grep -c 'AIR2NVVM lower' "$D/c1/probe.log") SPIR-V lowerings, $(ls "$D/hook-c1" | grep -c 'lower.txt$') layout dumps"
  [ $r != 3 ] && one c2 NVG_PB_NVGL=1
elif [ $TABLE = 2 ]; then
  one e1 NVG_PB_NVGL=3
  for f in "$D"/e1/*-0.bin; do [ -f "$f" ] && echo "export $(basename "$f") $(wc -c < "$f" | tr -d ' ') bytes $(shasum -a256 "$f" | cut -c1-16)" | tee -a "$D/env.txt"; done
else
  KC=$D/s3keys.bin
  t() { one "$1" NVG_PB_NVGL=2 NVG_PB_KCACHE="$KC" NVG_PB_AIR="$RA/air2nvvm/fixtures/metal-src/nvgl.ll" NVG_PB_ENTRIES=nvglTable,nvglTableShared \
    NVG_PB_TEMPLATES="$RA/air2nvvm/templates" NVG_PB_DP_TEMPLATES="$RA/interpose/dp-templates" NVG_PB_LR_RULES="$NV/rules.txt" NVG_PB_LR_LAYOUT="$NV/layout.txt"; }
  t t1; r=$?
  [ $r != 3 ] && t t2
  [ -f "$KC" ] && echo "s3keys.bin $(wc -c < "$KC" | tr -d ' ') bytes $(shasum -a256 "$KC" | cut -c1-16)" | tee -a "$D/env.txt"
fi
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
