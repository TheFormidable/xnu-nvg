#!/bin/bash
# nvg_shader (NVGMetal's AIR -> NVVM -> S3 compiler, in one process) against the cloud's command chain, byte for byte,
# on the CPU with the unmodified 620.70.06 libraries (Linux, no GPU):
#   command chain: air2nvvm --glvc (same options), metal/core glvc_state_tool (same state), probe_stages3 + nvuc.py norm
#   GPU-validated: the GLVC and NVuc of the pb38 blobs (tk, tc: object + payload mesh, drawn 4096/4096 on the RTX 5050)
#   pairs: the render pipeline's order (fragment first, its links and live reads for the vertex stage) against the same
#          done by hand with the command (links from the fragment's reflection, glvc_state_tool --frag-coord/--in)
# usage: check_shader.sh <NVIDIA lib dir> <probe_stages3> [llvm-config]
set -euo pipefail
L=$1; P=$2; LC=${3:-${LLVM_CONFIG:-llvm-config-18}}
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd); R=$X/research/nvvm_graphics
A2=$R/air2nvvm; TPL=$A2/templates; DPT=$R/interpose/dp-templates; BL=$R/pb/payload/blobs; F=$A2/fixtures
VK=${VULKAN_INCLUDE:-/usr/include}
# nvg_s3_pipeline.c needs VK_KHR_pipeline_binary (Vulkan-Headers 1.4.290 or later; Ubuntu 24.04 has 1.3.275), as the CI clones
grep -q PFN_vkCreatePipelineBinariesKHR "$VK/vulkan/vulkan_core.h" 2>/dev/null || {
  echo "check_shader: $VK/vulkan has no VK_KHR_pipeline_binary: git clone -b v1.4.309 https://github.com/KhronosGroup/Vulkan-Headers and pass VULKAN_INCLUDE=<it>/include" >&2; exit 2; }
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
LLVM_CONFIG=$LC sh "$A2/build.sh" "$t/air2nvvm" 2> /dev/null
LLVM_CONFIG=$LC sh "$A2/build.sh" --lib "$t" 2> /dev/null
cf="-std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -D_GNU_SOURCE -I$VK -I$X/native/inproc -I$X/metal/core -I$A2"
cc $cf -o "$t/gst" "$X/metal/core/glvc_state_tool.c" "$X/metal/core/nvg_glvc_state.c" "$X/metal/core/nvg_rules.c" "$X/metal/core/nvg_sparse.c"
objs=
for f in metal/shader/test_shader.c metal/shader/nvg_shader.c metal/shader/nvg_shader_cache.c native/inproc/nvg_s3_pipeline.c native/inproc/nvg_s3_keys.c \
         native/inproc/nvg_s3_keycache.c native/inproc/nvg_s3_twin.c native/inproc/nvg_s3_tess.c native/inproc/nvg_s3_blob.c native/inproc/nvg_s3_compile.c \
         metal/core/nvg_glvc_state.c metal/core/nvg_rules.c metal/core/nvg_sparse.c; do
  o=$t/$(basename "$f" .c).o; cc $cf -c "$X/$f" -o "$o"; objs="$objs $o"
done
c++ $objs "$t/libair2nvvm.a" -o "$t/ts" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1) -ldl -lpthread
TS() { "$t/ts" "$L" "$TPL" "$DPT" "$@"; }
nvuc() { NOTRACE=1 STAGES=reload,compile GLVCIN="$1" UCOUT="$t/raw" "$P" "$L" 3 > /dev/null; python3 -I "$R/tools/nvuc.py" norm "$t/raw" "$2" > /dev/null; }
blob_nvuc() {   # our raw-block blob (nvg_s3_blob): the inner block is NVDANVVM | NVuc (its size at +0x18) | state
  "$t/sbt" inner "$1" "$t/inner" > /dev/null
  python3 -I -c "import struct, sys; b = open(sys.argv[1], 'rb').read(); assert b[:8] == b'NVDANVVM'
n = struct.unpack_from('<I', b, 8 + 0x18)[0]; open(sys.argv[2], 'wb').write(b[8:8 + n])" "$t/inner" "$2"; }
cc -std=c11 -O2 -I"$VK" "$X/native/inproc/nvg_s3_blob.c" "$X/native/inproc/s3_blob_tool.c" -o "$t/sbt"
n=0; bad=0
same() { n=$((n+1)); if cmp -s "$1" "$2"; then echo "  same: $3"; else bad=$((bad+1)); echo "FAIL $3: $(cmp "$1" "$2" 2>&1 | head -1)"; fi; }

# 1. pb38's object and mesh functions: nvg_shader = the blobs that drew on the GPU
for s in tk:meshobj.air:objectMain:meshPayload tc:meshobj_chk.ll:objectChk:meshPayloadChk; do
  IFS=: read -r b src eo em <<< "$s"
  TS "$t/$b-o" stage "$F/metal-src/$src" object "$eo" 2,1,1 0 0
  TS "$t/$b-m" stage "$F/metal-src/$src" mesh "$em" 4,1,1 3 1
  blob_nvuc "$BL/$b-0.bin" "$t/$b-0.nvuc"; blob_nvuc "$BL/$b-1.bin" "$t/$b-1.nvuc"
  same "$t/$b-o.glvc" "$BL/$b-0.glvc" "$b object GLVC = pb38's"; same "$t/$b-o.nvuc" "$t/$b-0.nvuc" "$b object NVuc = pb38's"
  same "$t/$b-m.glvc" "$BL/$b-1.glvc" "$b mesh GLVC = pb38's"; same "$t/$b-m.nvuc" "$t/$b-1.nvuc" "$b mesh NVuc = pb38's"
done

# 2. a mesh function without an object stage (pb34's mt) and a kernel, against the command chain
lk='generated(5colorDv4_f)=0'
TS "$t/mt" stage "$F/metaltest/mesh.ll" mesh meshTriangle 4,1,1 3 0 "$lk"
"$t/air2nvvm" "$F/metaltest/mesh.ll" --entry meshTriangle --local-size 4,1,1 --link "$lk" --link-auto -o "$t/x.bc" \
  --glvc "$t/mt.c0.glvc" --templates "$TPL" --dp-templates "$DPT" --opt 2
"$t/gst" "$t/mt.c0.glvc" "$t/mt.c.glvc" mesh --frag-coord 3 > /dev/null; nvuc "$t/mt.c.glvc" "$t/mt.c.nvuc"
same "$t/mt.glvc" "$t/mt.c.glvc" "mesh meshTriangle GLVC = command chain"; same "$t/mt.nvuc" "$t/mt.c.nvuc" "mesh meshTriangle NVuc = command chain"
blob_nvuc "$BL/ms-1.bin" "$t/ms-1.nvuc"
cmp -s "$t/mt.nvuc" "$t/ms-1.nvuc" && echo "  (also = pb34's ms-1, the template-state NVuc that drew)" || echo "  (differs from pb34's ms-1: air2nvvm's mesh lane index changed after pb34, S2R SR_LANEID without the &3 mask, as the driver lowers it in pb35)"
TS "$t/k" stage "$F/metaltest/core.air" kernel integerOracle 64,1,1 0 0 - --ssbo 0,1   # a payload kernel (n9: ours on the GPU)
"$t/air2nvvm" "$F/metaltest/core.air" --entry integerOracle --local-size 64,1,1 -o "$t/x.bc" --glvc "$t/k.c.glvc" --templates "$TPL" \
  --dp-templates "$DPT" --opt 2 --ssbo 0,1
nvuc "$t/k.c.glvc" "$t/k.c.nvuc"
same "$t/k.glvc" "$t/k.c.glvc" "kernel integerOracle GLVC = command chain"; same "$t/k.nvuc" "$t/k.c.nvuc" "kernel integerOracle NVuc = command chain"

# 3. vertex + fragment pairs in the render pipeline's order, against the command by hand
for s in a3:$R/pb/payload/a3.ll:a3Frag:a3Vert scene:$F/metaltest/scene.air:geometryFrag:geometry; do
  IFS=: read -r b src fe ve <<< "$s"
  TS "$t/$b" pair "$src" "$fe" vertex "$ve" -
  "$t/air2nvvm" "$src" --entry "$fe" --output-mask 0x1 --link-auto -o "$t/x.bc" --reflect "$t/$b.f.json" --glvc "$t/$b.f0.glvc" \
    --templates "$TPL" --dp-templates "$DPT" --opt 2
  "$t/gst" "$t/$b.f0.glvc" "$t/$b.f.glvc" fragment > /dev/null; nvuc "$t/$b.f.glvc" "$t/$b.f.nvuc"
  read -r links fc ins < <(python3 -I - "$t/$b.f.json" <<'PY'
import json, sys
j = json.load(open(sys.argv[1])); tw = j['fragment_twin']
print(','.join('%s=%d' % (l['name'], l['location']) for l in j['links']) or '-', tw['frag_coord'],
      ' '.join('--in %d:%d' % (i['location'], i['read']) for i in tw['inputs']))
PY
)
  [ "$links" = - ] && links=
  "$t/air2nvvm" "$src" --entry "$ve" ${links:+--link "$links"} --link-auto -o "$t/x.bc" --glvc "$t/$b.v0.glvc" \
    --templates "$TPL" --dp-templates "$DPT" --opt 2
  "$t/gst" "$t/$b.v0.glvc" "$t/$b.v.glvc" vertex --frag-coord "$fc" $ins > /dev/null; nvuc "$t/$b.v.glvc" "$t/$b.v.nvuc"
  same "$t/$b-f.glvc" "$t/$b.f.glvc" "$b fragment GLVC = command"; same "$t/$b-f.nvuc" "$t/$b.f.nvuc" "$b fragment NVuc = command"
  same "$t/$b-v.glvc" "$t/$b.v.glvc" "$b vertex GLVC = command"; same "$t/$b-v.nvuc" "$t/$b.v.nvuc" "$b vertex NVuc = command"
  echo "  $b links $(cat "$t/$b-f.links") twin $(cat "$t/$b.twin")"
done
# 4. a mesh pair with per-primitive outputs (pb39k s2: meshPrim + fragPrim): both NVuc must make S3 graphics blobs (the
#    mesh's carries section kind 77, as the driver's own per-primitive mesh in pb35 and pb36's drawn export)
TS "$t/prim" pair "$F/metal-src/meshobj.air" fragPrim mesh meshPrim 4,1,1
for s in v f; do
  n=$((n+1)); if "$t/sbt" gfx "$t/prim-$s.nvuc" "$t/prim-$s.bin" > /dev/null; then echo "  ok: prim-$s S3 blob"; else bad=$((bad+1)); echo "FAIL prim-$s: no S3 blob"; fi
done
echo "  prim links $(cat "$t/prim-f.links") twin $(cat "$t/prim.twin")"
echo "check_shader: $n comparisons, $bad differ"
[ "$bad" = 0 ]
