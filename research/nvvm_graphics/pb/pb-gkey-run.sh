#!/bin/bash
# research/nvvm_graphics/pb/pb-gkey-run.sh [--varyings|--live|--twin|--a3|--api|--kcache|--calc|--inproc|--meshs3|--mesh|--meshinj|--meshinj2|--meshobj|--meshobjs3|--shaders3|--nvgl|--nvgl2|--nvgl3|--oracle|--oracle-sweep|--oracle-render|--oracle-ca|--oracle-local|--oracle-switch|--oracle-graphite|--oracle-derive|--meshref|--sweep] TAG [SECONDS] : pb21, which keys a graphics pipeline binary takes. pb20: a
# compute binary takes a key donated with its own layout, but hp (the graphics pair) refuses the donor keys even with
# its own create info (COMPILE_REQUIRED), while the stage keys come out the same. One process each (P14, NVG_PB_GFX=4):
# the keys of P11's create info with the shaders named (gv/gf: hp's own g.vert/g.frag; gv2/gf2: same interface, other
# code; dv/df: nvg_s3_keys' donors), never run, then hp's binaries with those keys, drawn and checked (hp's words).
#   h0 gv,gf (control: should be hp's own keys)   h1 gv,gf2   h2 gv2,gf   h3 gv,df   h4 dv,gf
#   h5 dv,df vertex key only (NVG_PB_DONOR_SLOTS=1)   h6 dv,df fragment key only (=2)
# --varyings (pb22; pb21: the vertex key follows the fragment shader's interface, not its code): r0 draws g3.vert/
# g3.frag (two varyings, a flat uint and a vec2, and gl_FragCoord) from SPIR-V and exports them (P11) and reloads
# (P12); then that pair's binaries with the keys of: r1 g3v,g3f (control)  r2 dv,tf vertex only (tf: g3.frag's
# interface, trivial code)  r3 dv,df vertex only  r4 dv,df fragment only  r5 tv,df fragment only (tv: g3.vert's
# interface)  r6 dv,tf fragment only  r7 tv,tf both  r8 dv,tf both
# --live (pb23; pb22: tf's reads were folded away, k*0 and uv.x*0, and its key came out as the donor's): r0 again, then
# tf2 (reads exactly g3.frag's components, live) and tf3 (one more, uv.y): s1 dv,tf2 vertex only  s2 dv,tf3 vertex
# only  s3 tv,tf2 both  s4 dv,tf2 both  s5 g3v,tf2 vertex only
# --twin (pb24; pb23: a fragment that reads exactly the real one's components live gives a key the pair takes): the
# twins nvg_s3_twin generates from an interface (tw3: g3.frag's, twg: g.frag's): t1 dv,tw3 vertex only  t2 dv,tw3 both
# on r0's g3 pair; t3 dv,twg vertex only  t4 dv,twg both on hp; t5 dv,tw3 vertex only on hp (wrong twin: must fail)
# --a3 (pb25, S3 graphics end to end): payload/blobs/a3-0/a3-1, a Metal vertex/fragment pair written as AIR and
# taken to NVuc in the cloud by air2nvvm and NVIDIA's compiler (make_a.sh), with no SPIR-V of theirs anywhere; on
# P11's create info (g3 set): a0 with the placeholder keys (hp's: must be refused), a1 with keys donated by the donor
# vertex and twj, the twin of a3.twin (air2nvvm's reflection of a3Frag's live reads), a2 the same with tw3 (by hand)
# --api (pb26): pb-api-run.sh, nvg_s3_pipeline end to end (Isaac, 2026-12-04 05:27Z: new rounds are modes of the
# scripts the Mac's allow rule lists)
# --kcache TAG [SECONDS] [KEYFILE] (pb27): pb-api-run.sh --cache, the persistent key cache across processes, and with an
# earlier round's runs/<tag>/s3keys.bin as KEYFILE, across a reboot
# --mesh TAG [SECONDS] (pb30): pb-mesh-run.sh, a mesh pipeline from SPIR-V under the hook in capture mode (the reference)
# --meshinj TAG [SECONDS] (pb31): pb-mesh-run.sh --inj, air2nvvm's Metal mesh functions in its place, then from binaries alone
# --sweep TAG [SECONDS] (pb32): pb-sweep-run.sh, the pipeline-state sweep (the GLVC state keys of 35 pipelines)
# --calc TAG [SECONDS] (pb28): pb-api-run.sh --gin a3t, graphics S3 from a GLVC computed with no GLVC of the driver
# --inproc TAG [SECONDS] (pb33): pb-api-run.sh --glvc a3t, the same pair with NVIDIA's compiler called in the probe's
# process on air2nvvm --glvc's GLVCs (native/inproc/nvg_s3_compile): no NVuc from the cloud, no hook, no SPIR-V of a3
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, hN/probe.log}.
set -u
[ "${1:-}" = --api ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "$@"; }
[ "${1:-}" = --mesh ] && { shift; exec bash "$(dirname "$0")/pb-mesh-run.sh" "${1:?tag}" "${2:-60}"; }
# --meshref TAG [SECONDS] (pb35): pb-mesh-run.sh --sets, the driver's lowering of a task stage with its payload, clip
# distances and the primitive id (with per-primitive data), each from SPIR-V under the hook in capture mode
[ "${1:-}" = --meshref ] && { shift; exec bash "$(dirname "$0")/pb-mesh-run.sh" "${1:?tag}" "${2:-60}" --sets; }
# --meshobj TAG [SECONDS] (pb37): pb-mesh-run.sh --inj3, air2nvvm's Metal object functions and payload in pb35's task pipeline
[ "${1:-}" = --meshobj ] && { shift; exec bash "$(dirname "$0")/pb-mesh-run.sh" "${1:?tag}" "${2:-60}" --inj3; }
# --meshinj2 TAG [SECONDS] (pb36): pb-mesh-run.sh --inj2, air2nvvm's clip distances and primitive id in pb35's pipelines
[ "${1:-}" = --meshinj2 ] && { shift; exec bash "$(dirname "$0")/pb-mesh-run.sh" "${1:?tag}" "${2:-60}" --inj2; }
[ "${1:-}" = --meshinj ] && { shift; exec bash "$(dirname "$0")/pb-mesh-run.sh" "${1:?tag}" "${2:-60}" --inj; }
[ "${1:-}" = --sweep ] && { shift; exec bash "$(dirname "$0")/pb-sweep-run.sh" "${1:?tag}" "${2:-60}"; }
[ "${1:-}" = --calc ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --gin a3t; }
# --meshs3 TAG [SECONDS] (pb34): pb-api-run.sh --mesh, S3 with a mesh stage: air2nvvm's mt and mt2 compiled in the
# probe's process, the mesh key donated once (nvg_s3_keys' mesh donor) and cached for the second process
[ "${1:-}" = --meshs3 ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --mesh; }
# --meshobjs3 TAG [SECONDS] (pb38): pb-api-run.sh --task, S3 with an object (task) stage: air2nvvm's Metal object and
# mesh functions (payload/blobs/tk, tc) compiled in the probe's process, through nvg_s3_task_pipeline, keys cached
[ "${1:-}" = --meshobjs3 ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --task; }
# --shaders3 TAG [SECONDS] (pb39): pb-api-run.sh --shader, NVGMetal's shader compiler in the probe's process from Apple's
# AIR to the pipeline (libair2nvvm built on the Mac with MacPorts LLVM 20, nvg_shader, NVIDIA's compiler, S3)
[ "${1:-}" = --shaders3 ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --shader; }
# --nvgl TAG [SECONDS] (pb40 round 1): pb-nvgl-run.sh, NVGMetal's compute layout (table at binding 640 as a dynamic uniform
# buffer, 48 B push) from SPIR-V under the hook in capture mode with the layout dump: the oracle for its record words
[ "${1:-}" = --nvgl ] && { shift; exec bash "$(dirname "$0")/pb-nvgl-run.sh" "${1:?tag}" "${2:-60}"; }
# --nvgl2 TAG [SECONDS] (pb40 round 2): pb-nvgl-run.sh --table, Metal kernels through nvg_shader_compute_pipeline on that
# layout with the record words resolved from round 1's rules
[ "${1:-}" = --nvgl2 ] && { shift; exec bash "$(dirname "$0")/pb-nvgl-run.sh" "${1:?tag}" "${2:-60}" --table; }
# --nvgl3 TAG [SECONDS] (pb40c, round 3): pb-nvgl-run.sh --export, the driver's nvgl/nvgls/donor pipelines of that layout
# exported (state block of a dynamic uniform buffer layout, after pb40b's Xid 13); nothing of ours on the GPU
[ "${1:-}" = --nvgl3 ] && { shift; exec bash "$(dirname "$0")/pb-nvgl-run.sh" "${1:?tag}" "${2:-60}" --export; }
# --oracle TAG [SECONDS] (pb41): pb-oracle-run.sh, NVGMetal's fixed layouts (metal/core/nvg_device.h) measured: the
# driver's SPIR-V pipelines on them under the hook in capture mode with LOWERDUMP, every binary exported, nothing run
[ "${1:-}" = --oracle ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}"; }
# --oracle-derive TAG (pb41, no GPU): pb-oracle-derive.sh, the rules, layouts and state words of an --oracle run as
# small text (runs/TAG/derived.tar.xz and .b64), so no binary of the driver leaves the Mac
# --oracle-sweep TAG [SECONDS] (pb42): pb-oracle-run.sh --sweep, layout_oracle's sweep variants exported (no hook, no
# dispatch), for the state words that follow a kernel's resources; then --oracle-derive TAG
[ "${1:-}" = --oracle-sweep ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --sweep; }
# --oracle-render TAG [SECONDS] (pb43): pb-oracle-run.sh --render, nvg_render-shaped pipelines (depth, MSAA, caps quads'
# vertex features) exported (no hook, no draw); then --oracle-derive TAG
[ "${1:-}" = --oracle-render ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --render; }
# --oracle-ca TAG [SECONDS] (pb44): pb-oracle-run.sh --ca, the same pipelines with Core Animation's color formats, premultiplied
# blending and write masks (layout_oracle "ca"); then --oracle-derive TAG
[ "${1:-}" = --oracle-ca ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --ca; }
# --oracle-local TAG [SECONDS] (pb45): pb-oracle-run.sh --local, local memory in a fragment, a vertex and a kernel
# (layout_oracle "local"); then --oracle-derive TAG
[ "${1:-}" = --oracle-local ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --local; }
# --oracle-switch TAG [SECONDS] (pb46): pb-oracle-run.sh --switch, a jump-table switch in a fragment, a vertex and a
# kernel (layout_oracle "switch"); then --oracle-derive TAG
[ "${1:-}" = --oracle-switch ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --switch; }
# --oracle-graphite TAG [SECONDS] (pb55): pb-oracle-run.sh --graphite, Brave's Graphite interface exported (layout_oracle
# "graphite": five varyings refused cold, two taken); then --oracle-derive TAG
[ "${1:-}" = --oracle-graphite ] && { shift; exec bash "$(dirname "$0")/pb-oracle-run.sh" "${1:?tag}" "${2:-60}" --graphite; }
[ "${1:-}" = --oracle-derive ] && { shift; exec bash "$(dirname "$0")/pb-oracle-derive.sh" "${1:?tag}"; }
[ "${1:-}" = --inproc ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --glvc a3t; }
[ "${1:-}" = --kcache ] && { shift; exec bash "$(dirname "$0")/pb-api-run.sh" "${1:?tag}" "${2:-60}" --cache ${3:+"$3"}; }
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
VAR=0; [ "${1:-}" = --varyings ] && { VAR=1; shift; }
[ "${1:-}" = --live ] && { VAR=2; shift; }
[ "${1:-}" = --twin ] && { VAR=3; shift; }
[ "${1:-}" = --a3 ] && { VAR=4; shift; }
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-gkey-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; BL=$P/payload/blobs
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in hp-0 hp-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64) key $(od -An -tx1 -v "$BL/$f.key" | tr -d ' \n')"; done
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
SPECS="h0:gv,gf:3 h1:gv,gf2:3 h2:gv2,gf:3 h3:gv,df:3 h4:dv,gf:3 h5:dv,df:1 h6:dv,df:2"; IN=$BL/hp; SET=0
if [ $VAR = 4 ]; then
  SET=3; IN=$BL/a3; SPECS="a0:none:3 a1:dv,twj:3 a2:dv,tw3:3"
elif [ $VAR != 0 ]; then
  SET=3; IN=$D/r0/gfx; mkdir -p "$D/r0"
  ( cd "$D/r0" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_GFX=1 NVG_PB_GFX_SET=3 "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/r0/probe.log" 2>&1 )
  r=$?; echo "== r0 g3 pair from SPIR-V rc=$r"; grep -E '^(P1[12] (pipeline|draw|binary [0-9] key)|PB )' "$D/r0/probe.log" | cut -c1-200
  [ $r = 0 ] || rc=$r
  [ -f "$D/r0/gfx-0.bin" ] || { guard_end "$D/env.txt"; g=$?; echo "rc $rc" >> "$D/env.txt"; [ $g = 10 ] && exit 10; exit ${rc/#0/2}; }
  SPECS="r1:g3v,g3f:3 r2:dv,tf:1 r3:dv,df:1 r4:dv,df:2 r5:tv,df:2 r6:dv,tf:2 r7:tv,tf:3 r8:dv,tf:3"
  [ $VAR = 2 ] && SPECS="s1:dv,tf2:1 s2:dv,tf3:1 s3:tv,tf2:3 s4:dv,tf2:3 s5:g3v,tf2:1"
  [ $VAR = 3 ] && SPECS="t1:dv,tw3:1 t2:dv,tw3:3 t3:dv,twg:1:hp t4:dv,twg:3:hp t5:dv,tw3:1:hp"
fi
for spec in $SPECS; do
  n=${spec%%:*}; rest=${spec#*:}; gk=${rest%%:*}; sl=${rest#*:}; in=$IN; set_=$SET
  case $sl in *:hp) sl=${sl%:hp}; in=$BL/hp; set_=0 ;; esac   # :hp, pb24: hp's pair instead of r0's
  mkdir -p "$D/$n"
  gfx=4; [ "$gk" = none ] && gfx=2   # none: the blobs' own key files, no donation
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_TWIN="$(cat "$BL/a3.twin")" NVG_PB_GFX=$gfx NVG_PB_GFX_SET=$set_ NVG_PB_GKEY=$gk NVG_PB_DONOR_SLOTS=$sl NVG_PB_GFX_IN="$in" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  r=$?
  echo "== $n $gk slots=$sl rc=$r"; grep -E '^(P14 |P12 (slot|pipeline|draw)|PB )' "$D/$n/probe.log" | cut -c1-200
  [ $r = 0 ] || rc=$r
  [ $r = 3 ] && break
done
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
