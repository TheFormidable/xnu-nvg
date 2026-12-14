#!/bin/bash
# research/nvvm_graphics/pb/pb-api-run.sh TAG [SECONDS] [--cache [KEYFILE] | --gin NAME | --glvc NAME | --mesh | --task | --shader] : native/inproc/nvg_s3_pipeline (what NVGMetal
# calls: NVuc in, VkPipeline out, keys donated and cached) on the blobs pb18/pb25 ran. Launched on the Mac as a mode of an
# allowed script: pb-gkey-run.sh --api TAG [SECONDS] (pb26) and pb-gkey-run.sh --kcache TAG [SECONDS] [KEYFILE] (pb27).
# One process each (P15):
#   c1  m1 then m2 (s1's kernel, and z1's, all air2nvvm, +200000) as compute pipelines of one layout: 4096/4096 each,
#       and one donation for both
#   g1  a3 (pb25's AIR pair) as a graphics pipeline with the twin of a3.twin, twice: 4096/4096 each, one donation
# --cache (pb27, the persistent key cache, nvg_s3_keycache): every process shares runs/TAG/s3keys.bin. c1 and g1 on an
# empty file (one donation each, then saved), then c2 and g2, the same in new processes: no donation, no refusal, the
# keys loaded from the file. With KEYFILE (an earlier round's s3keys.bin, e.g. after a reboot) it is copied in first and
# only c2 and g2 run: no donation and no refusal means the keys survived; refusals mean they did not (and were donated again).
# --gin NAME (pb28, pb-gkey-run.sh --calc): only g1, on payload/blobs/NAME-0/-1 (a3t: a3 compiled with dp and cgopts from
# the device template, no GLVC of the driver: the GLVC computed without SPIR-V), with a3.twin.
# --glvc NAME (pb33, pb-gkey-run.sh --inproc): --gin NAME, with NVIDIA's compiler called in the probe's own process on
# payload/blobs/NAME-0/-1.glvc (air2nvvm --glvc; native/inproc/nvg_s3_compile): the NVuc must be the cloud's, byte for
# byte, and the pipeline runs it.
# --mesh (pb34, pb-gkey-run.sh --meshs3): S3 with a mesh stage (VK_EXT_mesh_shader), nvg_s3_graphics_pipeline on
# payload/blobs/ms (air2nvvm's mt, compiled in the probe's process from ms-1.glvc, with g.frag's NVuc of pb31) and
# then ms2 (mt2) in a second process, both on runs/TAG/s3keys.bin: m1 donates the mesh and fragment keys once (mesh
# donor, twin of g.frag: gl_FragCoord.xy) and draws twice, 4096/4096; m2 must load them and draw with no donation.
# --task (pb38, pb-gkey-run.sh --meshobjs3): S3 with an object (task) stage, nvg_s3_task_pipeline on payload/blobs/tk
# (Metal's objectMain + meshPayload from Apple's AIR, air2nvvm --glvc with NVGMetal's state keys, compiled in the
# probe's process from tk-0/-1.glvc, and g.frag's NVuc of pb31 as tk-2) in t1, then tc (objectChk + meshPayloadChk: the
# triangle is moved unless both payload words arrive) in t2, a new process, both on runs/TAG/s3keys.bin: t1 donates the
# task, mesh and fragment keys once (task donor, twin of g.frag) and draws twice, 4096/4096; t2 loads them, no donation.
# --shader (pb39, pb-gkey-run.sh --shaders3): P18, NVGMetal's shader compiler (metal/shader/nvg_shader.c) in the probe's
# process from Apple's AIR to the pipeline, nothing made in the cloud: libair2nvvm built on the Mac first
# (air2nvvm/build_macos.sh, MacPorts LLVM 20), the probe with NVG_PB_SHADER=1. All on runs/TAG/s3keys.bin, each drawn
# twice, 4096/4096:
#   s1  objectChk + meshPayloadChk + fragPos (meshobj_chk.ll): object + mesh + fragment, the payload's two words checked
#   s2  meshPrim + fragPrim (meshobj.air, Apple's compiler, unmodified): mesh + fragment, primitive id and a per-primitive word
#   s3  a3Vert + a3Frag (payload/a3.ll, pb25's pair): vertex + fragment with two varyings linked by name
#   s4  s1 again in a new process: its keys from the file, no donation
#   s5  a5Vert + a5Frag (payload/a5.ll, pb53): s3 with the interface of Brave's refused fragments (flat uint at location 0,
#       noperspective at 1, gl_FragCoord.xyzw read)
#   s6-s9 (pb54) a5 and a3 with a depth attachment (D16 at 1 sample, D32S8 at 4), created only (NVG_PB_DEPTH)
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, s3keys.bin, c1|g1|c2|g2/probe.log}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}; CACHE=0; KF=; GIN=a3; GONLY=0
if [ "${3:-}" = --cache ]; then CACHE=1; KF=${4:-}; fi
if [ "${3:-}" = --gin ]; then GIN=${4:?blob name}; GONLY=1; fi
MESH=0; if [ "${3:-}" = --mesh ]; then MESH=1; GIN=ms; GONLY=1; CACHE=1; fi
TASK=0; if [ "${3:-}" = --task ]; then MESH=1; TASK=1; GIN=tk; GONLY=1; CACHE=1; fi
SHADER=0; if [ "${3:-}" = --shader ]; then MESH=1; SHADER=1; GIN=tk; GONLY=1; CACHE=1; fi
GLVC=; [ $MESH = 1 ] && GLVC=$P/payload/blobs/$GIN
[ $TASK = 1 ] && for f in tk-2.bin tc-0.bin tc-1.bin tc-2.bin tk-0.glvc tk-1.glvc tc-0.glvc tc-1.glvc; do
  [ -f "$P/payload/blobs/$f" ] || { echo "pb-api-run.sh: no $f"; exit 2; }; done
if [ "${3:-}" = --glvc ]; then GIN=${4:?blob name}; GONLY=1; GLVC=$P/payload/blobs/$GIN; [ -f "$GLVC-0.glvc" ] && [ -f "$GLVC-1.glvc" ] || { echo "pb-api-run.sh: no $GIN-0/-1.glvc"; exit 2; }; fi
[ -f "$P/payload/blobs/$GIN-0.bin" ] && [ -f "$P/payload/blobs/$GIN-1.bin" ] || { echo "pb-api-run.sh: no $GIN-0/-1.bin"; exit 2; }
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-api-run.sh: $D exists"; exit 2; }
[ -n "$KF" ] && { case "$KF" in /*) ;; *) KF=$P/$KF;; esac; [ -f "$KF" ] || { echo "pb-api-run.sh: no $KF"; exit 2; }; }
if [ $SHADER = 1 ]; then
  mkdir -p "$P/runs"; bash "$X/research/nvvm_graphics/air2nvvm/build_macos.sh" > "$P/runs/.build_a2n-$T.log" 2>&1 \
    || { echo "pb-api-run.sh: air2nvvm/build_macos.sh failed"; tail -5 "$P/runs/.build_a2n-$T.log"; exit 2; }
  grep -E '^(AIR2NVVM_BUILD|glvc )' "$P/runs/.build_a2n-$T.log"
  NVG_PB_SHADER=1 bash "$P/build_macos.sh" || exit 2
else
  bash "$P/build_macos.sh" || exit 2
fi
# pb33: the ICD facade must export nvg_backend_vendor_symbol_v1 (native/inproc/nvg_icd.c): rebuilt from this checkout
[ -n "$GLVC" ] && { mkdir -p "$P/runs"; bash "$X/native/build_inproc.sh" > "$P/runs/.build_inproc-$T.log" 2>&1 || { echo "pb-api-run.sh: build_inproc.sh failed"; tail -5 "$P/runs/.build_inproc-$T.log"; exit 2; }; }
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; BL=$P/payload/blobs
mkdir -p "$D" || exit 2
KC=; if [ $CACHE = 1 ]; then KC=$D/s3keys.bin; [ -n "$KF" ] && cp "$KF" "$KC"; fi
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in m1 m2 $GIN-0 $GIN-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64)"; done
  [ $MESH = 1 ] && [ $TASK = 0 ] && [ $SHADER = 0 ] && for f in ms-0 ms-1 ms2-0 ms2-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64)"; done
  [ $MESH = 1 ] && [ $TASK = 0 ] && [ $SHADER = 0 ] && for f in ms-1 ms2-1; do echo "glvc $f $(shasum -a256 "$BL/$f.glvc" | cut -c1-64)"; done
  [ $SHADER = 1 ] && for f in air2nvvm/fixtures/metal-src/meshobj.air air2nvvm/fixtures/metal-src/meshobj_chk.ll pb/payload/a3.ll pb/payload/a5.ll; do
    echo "air $f $(shasum -a256 "$X/research/nvvm_graphics/$f" | cut -c1-64)"; done
  [ $SHADER = 1 ] && echo "libair2nvvm $(shasum -a256 "$X/build/libair2nvvm.a" | cut -c1-64)"
  [ $TASK = 1 ] && for f in tk-0 tk-1 tk-2 tc-0 tc-1 tc-2; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64)"; done
  [ $TASK = 1 ] && for f in tk-0 tk-1 tc-0 tc-1; do echo "glvc $f $(shasum -a256 "$BL/$f.glvc" | cut -c1-64)"; done
  [ -n "$GLVC" ] && [ $MESH = 0 ] && for i in 0 1; do echo "glvc $GIN-$i $(shasum -a256 "$GLVC-$i.glvc" | cut -c1-64)"; done
  [ -n "$KF" ] && echo "keyfile $KF $(shasum -a256 "$KF" | cut -c1-64)"
  echo "uptime $(sysctl -n kern.boottime 2>/dev/null)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
one() {   # name, then the probe's environment
  local n=$1; shift; mkdir -p "$D/$n"
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_KCACHE="$KC" "$@" "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  local r=$?; echo "== $n rc=$r"; grep -E '^(P15 |P18 |P8 [a-z0-9]+ dispatch|PB )' "$D/$n/probe.log" | cut -c1-220
  [ $r = 0 ] || rc=$r
  return $r
}
run_c() { one "$1" NVG_PB_API=1 NVG_PB_INJ_IN="$BL/m1,$BL/m2" NVG_PB_INJ_BIAS=0,200000 NVG_PB_INJ_KERN=s1,inj; }
run_g() { one "$1" NVG_PB_GFX=5 NVG_PB_GFX_SET=3 NVG_PB_GFX_IN="$BL/$GIN" NVG_PB_TWIN="$(cat "$BL/a3.twin")" ${GLVC:+NVG_PB_GLVC_IN=$GLVC}; }
run_m() { one "$1" NVG_PB_GFX=9 NVG_PB_GFX_IN="$BL/$2" NVG_PB_GLVC_IN="$BL/$2" NVG_PB_TWIN="3,0,0"; }
run_t() { one "$1" NVG_PB_GFX=9 NVG_PB_MESH_SET=task NVG_PB_GFX_IN="$BL/$2" NVG_PB_GLVC_IN="$BL/$2" NVG_PB_TWIN="3,0,0"; }
RA=$X/research/nvvm_graphics
run_s() { local n=$1 air=$2 ents=$3; shift 3; one "$n" NVG_PB_GFX=10 NVG_PB_AIR="$RA/$air" NVG_PB_ENTRIES="$ents" \
  NVG_PB_TEMPLATES="$RA/air2nvvm/templates" NVG_PB_DP_TEMPLATES="$RA/interpose/dp-templates" "$@"; }
if [ $SHADER = 1 ]; then
  run_s s1 air2nvvm/fixtures/metal-src/meshobj_chk.ll objectChk,meshPayloadChk,fragPos NVG_PB_MESH_SET=task
  run_s s2 air2nvvm/fixtures/metal-src/meshobj.air meshPrim,fragPrim NVG_PB_MESH_SET=prim
  run_s s3 pb/payload/a3.ll a3Vert,a3Frag NVG_PB_GFX_SET=3
  run_s s4 air2nvvm/fixtures/metal-src/meshobj_chk.ll objectChk,meshPayloadChk,fragPos NVG_PB_MESH_SET=task
  run_s s5 pb/payload/a5.ll a5Vert,a5Frag NVG_PB_GFX_SET=3
  run_s s6 pb/payload/a5.ll a5Vert,a5Frag NVG_PB_GFX_SET=3 NVG_PB_DEPTH=124,1,250
  run_s s7 pb/payload/a5.ll a5Vert,a5Frag NVG_PB_GFX_SET=3 NVG_PB_DEPTH=130,4,260
  run_s s8 pb/payload/a3.ll a3Vert,a3Frag NVG_PB_GFX_SET=3 NVG_PB_DEPTH=124,1,250
  run_s s9 pb/payload/a3.ll a3Vert,a3Frag NVG_PB_GFX_SET=3 NVG_PB_DEPTH=130,4,260
elif [ $TASK = 1 ]; then
  run_t t1 tk && run_t t2 tc
elif [ $MESH = 1 ]; then
  run_m m1 ms && run_m m2 ms2
elif [ $GONLY = 1 ]; then
  run_g g1
elif [ -z "$KF" ]; then
  run_c c1; r=$?
  [ $r != 3 ] && { run_g g1; r=$?; }
fi
if [ $CACHE = 1 ] && [ $rc = 0 ] && [ $MESH = 0 ]; then
  run_c c2; r=$?
  [ $r != 3 ] && run_g g2
fi
[ -n "$KC" ] && [ -f "$KC" ] && echo "s3keys.bin $(wc -c < "$KC" | tr -d ' ') bytes $(shasum -a256 "$KC" | cut -c1-16)" | tee -a "$D/env.txt"
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
