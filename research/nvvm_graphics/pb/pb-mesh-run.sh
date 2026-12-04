#!/bin/bash
# research/nvvm_graphics/pb/pb-mesh-run.sh TAG [SECONDS] : pb30, the reference for native mesh shaders. Launched on the Mac
# as a mode of an allowed script: pb-gkey-run.sh --mesh TAG [SECONDS]. P16 (NVG_PB_GFX=6): g.mesh (a mesh shader drawing
# g.vert's fullscreen triangle) with g.frag from SPIR-V, VK_EXT_mesh_shader, CAPTURE_DATA; one mesh workgroup drawn and
# checked ((x + 64*y)*3 + 1, 4096/4096), its binaries exported as mesh-<i>.{key,bin} (which slot a mesh binary's key
# carries), then a pipeline from those binaries alone, drawn and checked (P12). Two processes:
#   m0  under the air2nvvm hook in capture mode (no map: it substitutes nothing): the driver's own GLVC of the mesh
#       stage (its dp/cgopts template, its index and attribute writes, attribute_properties) and NVuc in hook-m0/
#   m1  the same with no hook
# --inj (pb31, pb-gkey-run.sh --meshinj TAG [SECONDS]): Metal mesh functions translated by air2nvvm in place of g.mesh,
# payload/mesh/{mt,mt2}.glvc (make_mesh.sh: no SPIR-V and no GLVC of the driver; dp/cgopts from the model-5268 template).
# For each N of mt, mt2:
#   dN  under the hook, map "5268 main" -> N.glvc, NVG_AIR2NVVM_SPLICE=state: P16 must draw 4096/4096 with air2nvvm's
#       mesh code (and P12 again from its exported binaries, which carry that code); NVuc in hook-dN/
#   eN  no hook, NVG_PB_GFX=7: P12 alone from dN's mesh-<i> files, no SPIR-V module: 4096/4096 again
# --sets (pb35, pb-gkey-run.sh --meshref TAG [SECONDS]): the reference for what Metal mesh functions still lack, one
# variant of P16 per set (NVG_PB_MESH_SET), each under the hook in capture mode (c<set>) and then with no hook (n<set>):
#   task  g.task + gmt.mesh: an object stage writing a payload the mesh reads (Metal's object functions)
#   clip  gmc.mesh: two clip distances per vertex (Metal's clip_distance)
#   prim  gmp.mesh + gp.frag: the primitive id and a per-primitive output read by the fragment (primitive_id)
# each must draw 4096/4096; the driver's GLVCs, NVuc and lowering dumps of every stage land in hook-c<set>/, and the
# c runs trace every GLV* call (NVG_AIR2NVVM_TRACE: which GLVDestroy* the ICD calls on what, for nvg_s3_compile).
# --inj2 (pb36, pb-gkey-run.sh --meshinj2 TAG [SECONDS]): Apple's AIR of meshobj.metal through air2nvvm in pb35's
# pipelines (payload/mesh/make_mesh2.sh), under the hook with NVG_AIR2NVVM_SPLICE=state, then from binaries alone:
#   dclip / eclip  mc.glvc (meshClip) for gmc.mesh
#   dprim / eprim  mp.glvc (meshPrim) for gmp.mesh and fp.glvc (fragPrim) for gp.frag
# each must draw 4096/4096 with air2nvvm's code (fragPrim adds the primitive id and pk, both 0).
# --inj3 (pb37, pb-gkey-run.sh --meshobj TAG [SECONDS]): Metal object functions (NVIDIA's task stage) and the payload
# read, air2nvvm's GLVCs (payload/mesh/make_mesh3.sh) in pb35's task pipeline under the hook (NVG_AIR2NVVM_SPLICE=state:
# meshUsesTaskShader and the other state keys from the driver's GLVC), then from binaries alone:
#   dobj / eobj  to.glvc (objectMain) for g.task and mpl.glvc (meshPayload) for gmt.mesh: Apple's AIR as compiled
#   dchk / echk  tc.glvc (objectChk: thread 1 sets the grid and payload) and mpc.glvc (meshPayloadChk: moved by
#                base + other - 7, so both payload words must arrive)
# each must draw 4096/4096 with air2nvvm's task and mesh code (no grid: nothing drawn).
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, m0/ m1/ probe.log and binaries, hook-m0/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}; INJ=0; [ "${3:-}" = --inj ] && INJ=1; SETS=0; [ "${3:-}" = --sets ] && SETS=1; INJ2=0; [ "${3:-}" = --inj2 ] && INJ2=1; INJ3=0; [ "${3:-}" = --inj3 ] && INJ3=1
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-mesh-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
bash "$X/research/nvvm_graphics/interpose/build_macos.sh" || exit 2
H=$X/build/libair2nvvm_hook.dylib
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  [ $INJ3 = 1 ] && for n in to mpl tc mpc; do echo "$n.glvc $(shasum -a256 "$P/payload/mesh/$n.glvc" | cut -c1-64)"; done
  [ $INJ2 = 1 ] && for n in mc mp fp; do echo "$n.glvc $(shasum -a256 "$P/payload/mesh/$n.glvc" | cut -c1-64)"; done
  [ $INJ = 1 ] && for n in mt mt2; do echo "$n.glvc $(shasum -a256 "$P/payload/mesh/$n.glvc" | cut -c1-64)"; done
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
if [ $INJ3 = 1 ]; then
  { echo "5267 main $P/payload/mesh/to.glvc"; echo "5268 main $P/payload/mesh/mpl.glvc"; } > "$D/obj.map"
  { echo "5267 main $P/payload/mesh/tc.glvc"; echo "5268 main $P/payload/mesh/mpc.glvc"; } > "$D/chk.map"
  for m in obj chk; do
    one d$m NVG_PB_MESH_SET=task NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-d$m" NVG_AIR2NVVM_MAP="$D/$m.map" \
        NVG_AIR2NVVM_SPLICE=state NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
    r=$?; grep -E '^AIR2NVVM (SUBSTITUTE|map)' "$D/d$m/probe.log" | cut -c1-200
    [ $r = 3 ] && break
    if [ -f "$D/d$m/mesh-0.bin" ]; then one e$m NVG_PB_GFX=7 NVG_PB_MESH_SET=task NVG_PB_GFX_IN="$D/d$m/mesh"; r=$?; [ $r = 3 ] && break
    else echo "== e$m skipped: d$m wrote no mesh-0"; fi
  done
elif [ $INJ2 = 1 ]; then
  echo "5268 main $P/payload/mesh/mc.glvc" > "$D/clip.map"
  { echo "5268 main $P/payload/mesh/mp.glvc"; echo "4 main $P/payload/mesh/fp.glvc"; } > "$D/prim.map"
  for m in clip prim; do
    one d$m NVG_PB_MESH_SET=$m NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-d$m" NVG_AIR2NVVM_MAP="$D/$m.map" \
        NVG_AIR2NVVM_SPLICE=state NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
    r=$?; grep -E '^AIR2NVVM (SUBSTITUTE|map)' "$D/d$m/probe.log" | cut -c1-200
    [ $r = 3 ] && break
    if [ -f "$D/d$m/mesh-0.bin" ]; then one e$m NVG_PB_GFX=7 NVG_PB_MESH_SET=$m NVG_PB_GFX_IN="$D/d$m/mesh"; r=$?; [ $r = 3 ] && break
    else echo "== e$m skipped: d$m wrote no mesh-0"; fi
  done
elif [ $SETS = 1 ]; then
  for m in task clip prim; do
    one c$m NVG_PB_MESH_SET=$m NVG_AIR2NVVM_TRACE=1 NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-c$m" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
    r=$?; [ $r = 3 ] && break
    one n$m NVG_PB_MESH_SET=$m; r=$?; [ $r = 3 ] && break
    ls "$D/hook-c$m" | grep -v glcache | head -12
  done
elif [ $INJ = 1 ]; then
  for n in mt mt2; do
    echo "5268 main $P/payload/mesh/$n.glvc" > "$D/$n.map"
    one d$n NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-d$n" NVG_AIR2NVVM_MAP="$D/$n.map" NVG_AIR2NVVM_SPLICE=state \
        NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
    r=$?; grep -E '^AIR2NVVM (SUBSTITUTE|map)' "$D/d$n/probe.log" | cut -c1-200
    [ $r = 3 ] && break
    if [ -f "$D/d$n/mesh-0.bin" ]; then one e$n NVG_PB_GFX=7 NVG_PB_GFX_IN="$D/d$n/mesh"; r=$?; [ $r = 3 ] && break
    else echo "== e$n skipped: d$n wrote no mesh-0"; fi
  done
else
  one m0 NVG_LINK_INTERPOSE="$H" NVG_AIR2NVVM_DIR="$D/hook-m0" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=
  r=$?
  [ $r != 3 ] && one m1
  ls "$D/hook-m0" | head -20
fi
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
