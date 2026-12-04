#!/bin/bash
# research/nvvm_graphics/pb/pb-mesh-run.sh TAG [SECONDS] : pb30, the reference for native mesh shaders. Launched on the Mac
# as a mode of an allowed script: pb-gkey-run.sh --mesh TAG [SECONDS]. P16 (NVG_PB_GFX=6): g.mesh (a mesh shader drawing
# g.vert's fullscreen triangle) with g.frag from SPIR-V, VK_EXT_mesh_shader, CAPTURE_DATA; one mesh workgroup drawn and
# checked ((x + 64*y)*3 + 1, 4096/4096), its binaries exported as mesh-<i>.{key,bin} (which slot a mesh binary's key
# carries), then a pipeline from those binaries alone, drawn and checked (P12). Two processes:
#   m0  under the air2nvvm hook in capture mode (no map: it substitutes nothing): the driver's own GLVC of the mesh
#       stage (its dp/cgopts template, its index and attribute writes, attribute_properties) and NVuc in hook-m0/
#   m1  the same with no hook
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, m0/ m1/ probe.log and binaries, hook-m0/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-mesh-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
bash "$X/research/nvvm_graphics/interpose/build_macos.sh" || exit 2
H=$X/build/libair2nvvm_hook.dylib
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
one() {   # name, then the probe's environment
  local n=$1; shift; mkdir -p "$D/$n" "$D/hook-$n"
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/hook-$n/glcache" NVG_PB_GFX=6 "$@" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  local r=$?; echo "== $n rc=$r"; grep -E '^(P0 device|P1[126] |PB )' "$D/$n/probe.log" | cut -c1-220
  [ $r = 0 ] || rc=$r
  return $r
}
one m0 NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-m0" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
r=$?
[ $r != 3 ] && one m1
ls "$D/hook-m0" | head -20
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
