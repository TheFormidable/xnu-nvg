#!/bin/bash
# research/nvvm_graphics/pb/pb-oracle-run.sh TAG [SECONDS] [--sweep|--render|--ca|--local|--switch|--texel|--tess|--atomics|--rq] (pb-gkey-run.sh --oracle | --oracle-sweep): pb41, the oracle of NVGMetal's
# fixed pipeline layouts (metal/core/nvg_device.h: compute {args, empty, heap}, graphics {vertex args, fragment args,
# heap}, 48 B of push constants). layout_oracle.c creates the driver's own SPIR-V pipelines against the device's layouts
# with CAPTURE_DATA and exports every stage's binary; nothing is dispatched or drawn.
#   o1  under the air2nvvm hook in capture mode (NVG_AIR2NVVM_MAP empty: nothing substituted) with LOWERDUMP=1:
#       hook-o1/ gets each compile's driver GLVC, NVuc, state and Lower's layout entries; o1/ the exports
#   --sweep (pb42): o1 runs layout_oracle's sweep variants (oracle/sweep/gen_sweep.py) with no hook: exports only, for
#   the state words that follow a kernel's resources
#   --render (pb43): the same with layout_oracle's render variants (nvg_render's create info: depth, MSAA; and the
#   vertex features of caps_quad_vertex), exports only
#   --ca (pb44): the same with layout_oracle's Core Animation variants (color formats, premultiplied blending, write masks)
#   --local (pb45): the same with layout_oracle's local-memory variants (fragment, vertex and compute)
#   --shared (pb52): the same with layout_oracle's shared-memory sizes (16-96 KiB: NVuc section 60, CoreImage lanczosDown)
#   --switch (pb46): the same with layout_oracle's switch variants (BRX jump tables, NVuc sections 0x10 and 4624)
#   --icb (pb53+pb54): with the hook; push-constant buffer tables (ip_v, ip_vf, ip_c) and VK_EXT_device_generated_commands (ib_g, ib_c, "ORACLE dgc" lines)
#   --atomics (pb49): same run with the hook; 52 compute shaders with ONE atomic each (buffer and shared, result used and ignored);
#   tools/atomic_ops.py reads the op word of each from the dumps' icd.glvc
#   --mesh (pb41m): WITH the hook, NVG_MESH=1: the mesh graphics layout; omesh (mesh + fragment: records of model
#   MeshEXT, its S3 state) and ovst_m (a vertex that stores, on that layout)
#   --rq (pb51): same run with the hook, on a device with VK_KHR_ray_query; one ray query compute shader (oracle/rq): the
#   driver's own state words for a pipeline that traces, to diff with NVGMetal's (NVG_S3_DUMP_ALL of nvgmetal_rt)
#   --widened and --widened-tess (pb50): the device's OWN graphics layout with the tessellation stages (NVG_TESSELLATION=1: set 0's bands,
#   the heap and the push range carry TESS_CONTROL|TESS_EVAL), which has a new fingerprint: --widened runs the plain oracle (pb41's graphics
#   and compute pipelines: the rules of models 0 and 4 under that layout), --widened-tess the tessellated pipelines of --tess plus the
#   resource variants (tq_r, tt_r, ti_r, tq_rx: textures, samplers, heap, table buffer, factor address in push words): models 1 and 2
#   --widened-mesh: --mesh on the widened layout (NVGMetal's default in user processes): otask/omesh records under its fingerprint (graphics-layout-tess)
#   --texel (pb47) and --tess (pb48): WITH the hook (LOWERDUMP, like the plain run): layouts that do not exist in NVGMetal
#   yet. texel: set 0 with texel-buffer bands, or with mutable descriptors (a texture_buffer's [[texture(n)]]); tess: the
#   graphics layout with the tessellation stages, and quad and triangle tessellated pipelines (NVuc of every stage)
# In the cloud: derive_resolved.py --no-lower --c-rules per model gives the rules of each layout, a lower.txt of each
# layout its layout.txt, and the exports each layout's S3 state block.
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, o1/probe.log, o1/*.{key,bin}, hook-o1/}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb; RA=$X/research/nvvm_graphics
T=${1:?tag}; S=${2:-60}; SW=0; MODE=sweep; [ "${3:-}" = --sweep ] && SW=1; [ "${3:-}" = --render ] && { SW=1; MODE=render; }; [ "${3:-}" = --ca ] && { SW=1; MODE=ca; }; [ "${3:-}" = --local ] && { SW=1; MODE=local; }; [ "${3:-}" = --switch ] && { SW=1; MODE=switch; }; [ "${3:-}" = --graphite ] && { SW=1; MODE=graphite; }; [ "${3:-}" = --shared ] && { SW=1; MODE=shared; }; HM=; [ "${3:-}" = --texel ] && HM=texel; [ "${3:-}" = --tess ] && HM=tess; [ "${3:-}" = --atomics ] && HM=atomics; [ "${3:-}" = --icb ] && HM=icb; [ "${3:-}" = --rq ] && HM=rq; [ "${3:-}" = --mesh ] && { export NVG_MESH=1; HM=mesh; }; [ "${3:-}" = --widened ] && export NVG_TESSELLATION=1; [ "${3:-}" = --widened-tess ] && { export NVG_TESSELLATION=1; HM=tess; }; [ "${3:-}" = --widened-mesh ] && { export NVG_MESH=1 NVG_TESSELLATION=1; HM=mesh; }
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-oracle-run.sh: $D exists"; exit 2; }
bash "$P/build_oracle_macos.sh" || exit 2
[ $SW = 1 ] || bash "$RA/interpose/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/layout_oracle; ICD=$X/build/libnvg_vulkan.dylib; H=$X/build/libair2nvvm_hook.dylib
mkdir -p "$D/o1" || exit 2; [ $SW = 1 ] || mkdir -p "$D/hook-o1" || exit 2
{ echo "oracle $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; [ $SW = 1 ] || echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  grep '^/\* .*fnv' "$P/oracle/oracle_spv.h" | sed 's/^\/\* \(.*\) \*\/$/spirv \1/'
  echo "uptime $(sysctl -n kern.boottime 2>/dev/null)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
if [ $SW = 1 ]; then
  ( cd "$D/o1" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/o1/glcache" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" "$MODE" > "$D/o1/probe.log" 2>&1 )
else
  ( cd "$D/o1" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/o1/glcache" NVG_LINK_INTERPOSE="$H" \
      NVG_AIR2NVVM_DIR="$D/hook-o1" NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET= \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" $HM > "$D/o1/probe.log" 2>&1 )
fi
rc=$?
echo "== o1 rc=$rc"; grep -E '^ORACLE ' "$D/o1/probe.log" | cut -c1-200
echo "o1: $([ -d "$D/hook-o1" ] && ls "$D/hook-o1" | grep -c 'lower.txt$' || echo 0) layout dumps, $(ls "$D/o1" | grep -c '\.bin$') exports"
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
