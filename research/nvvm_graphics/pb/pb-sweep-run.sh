#!/bin/bash
# research/nvvm_graphics/pb/pb-sweep-run.sh TAG [SECONDS] : pb32, the pipeline-state sweep (P17, p17_sweep.c). Launched
# on the Mac as a mode of an allowed script: pb-gkey-run.sh --sweep TAG [SECONDS]. One process under the air2nvvm hook
# in capture mode (it substitutes nothing): 35 graphics pipelines from SPIR-V with dynamic rendering, created and never
# drawn, each varying one piece of state (render-target formats, write masks, blend, depth/stencil, depth output,
# discard, the varyings the fragment reads, topology, rasterizer discard, multisampling, logic op). The driver's GLVC
# of every compile lands in hook-s/ as NNN-<model>-cNNN with configuration NNN; tools/state_sweep.py runs/TAG joins
# them with the "P17 cfg" lines into the table of state keys NVGMetal must compute.
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, s/probe.log, hook-s/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-sweep-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
bash "$X/research/nvvm_graphics/interpose/build_macos.sh" || exit 2
H=$X/build/libair2nvvm_hook.dylib
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D/s" "$D/hook-s" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
( cd "$D/s" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/hook-s/glcache" NVG_PB_GFX=8 \
    NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-s" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET= \
    "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/s/probe.log" 2>&1 )
rc=$?
echo "== s rc=$rc"; grep -E '^(P0 device|P17 [0-9]|P17 cfg [0-9]+ rc=[^0]|PB )' "$D/s/probe.log" | cut -c1-200
echo "captures: $(ls "$D/hook-s" | grep -c '\.icd\.glvc$') GLVC"
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
