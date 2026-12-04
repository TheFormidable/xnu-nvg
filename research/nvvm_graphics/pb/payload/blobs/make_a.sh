#!/bin/bash
# pb25 blobs a3-0 (a3Frag, fragment) and a3-1 (a3Vert, vertex): S3 graphics end to end, all in the cloud. ../a3.ll
# (hand-written AIR, g3's interface) through air2nvvm (--link uv=0, k=1) and air2glvc.py, spliced with the GLVC that
# NVIDIA's own lowering makes on the CPU of g3.vert/g3.frag (same interface: dp, cgopts, local, records; not opt: the CPU lowering says NVVM_OPT_LEVEL_NONE, the Mac 2),
# compiled on the CPU by GLVCompileNVVMIRToUCode, and wrapped by nvg_s3_blob_build_graphics. Their key files are only
# placeholders carrying the slot (hp's: 1 fragment, 0 vertex): pb25 gives the driver keys donated on the GPU with the
# donor vertex and the twin of a3Frag's live reads, written to a3.twin from air2nvvm's reflection (fragment_twin).
# pb28: a3t-0/a3t-1 are the same AIR compiled with no GLVC of the driver at all: dp and cgopts from the device template
# of the Mac's own captures (interpose/dp-templates, dp_template.py apply), which the CPU lowering leaves at zero and
# which makes the vertex shader NVVM_VERTEX_MODE_AB (the real ICD's choice, with the clip-space cull test) instead of
# the CPU lowering's SINGLE; the fragment's code comes out the same.
# usage: make_a.sh <air2nvvm> <probe_stages> <NVIDIA lib dir> <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=$2; L=$3; S=$4; T=../../../tools; t=$(mktemp -d)
for s in g3v:g3.vert:0 g3f:g3.frag:4; do
  n=${s%%:*}; r=${s#*:}; f=${r%%:*}; m=${r#*:}
  glslangValidator -V --target-env vulkan1.3 "../../$f" -o "$t/$n.spv" > /dev/null
  NOTRACE=1 COPY='creq:8<out:20' STAGES=lower,glvc GLVCOUT="$t/$n.drv.glvc" "$P" "$L" 3 in:0=@"$t/$n.spv" in:70=smain \
    in:78=d$m creq:10=d1200 in:48=L2:700 > "$t/$n.log" 2>&1
done
i=0
for p in a3Frag:g3f:hp-0 a3Vert:g3v:hp-1; do
  e=${p%%:*}; r=${p#*:}; d=${r%%:*}; k=${r#*:}
  "$A" ../a3.ll --entry "$e" -o "$t/$e.bc" --reflect "$t/$e.json" --link 'generated(2uvDv2_f)=0,generated(1kj)=1'
  python3 -I "$T/air2glvc.py" "$t/$e.bc" "$t/$e.json" "$t/$e.glvc" --opt 2
  python3 -c "import sys; sys.path.insert(0, '$T'); import glvc_splice as G; \
open('$t/$e.sp.glvc', 'wb').write(G.splice(open('$t/$e.glvc', 'rb').read(), open('$t/$d.drv.glvc', 'rb').read(), what=('dp', 'cgopts', 'local', 'records')))"
  NOTRACE=1 STAGES=reload,compile GLVCIN="$t/$e.sp.glvc" UCOUT="$t/$e.nvuc" "$P" "$L" 3 | tail -1
  "$S" gfx "$t/$e.nvuc" a3-$i.bin
  cp $k.key a3-$i.key
  m=$([ $e = a3Vert ] && echo 0 || echo 4)
  python3 -I "$T/dp_template.py" apply ../../../interpose/dp-templates "$t/$e.glvc" $m "$t/$e.tp.glvc"
  NOTRACE=1 STAGES=reload,compile GLVCIN="$t/$e.tp.glvc" UCOUT="$t/$e.tp.nvuc" "$P" "$L" 3 | tail -1
  "$S" gfx "$t/$e.tp.nvuc" a3t-$i.bin
  cp $k.key a3t-$i.key
  i=$((i + 1))
done
python3 - "$t/a3Frag.json" > a3.twin <<'PY'
import json, sys
t = json.load(open(sys.argv[1]))['fragment_twin']
print('%d,%d,%d;' % (t['frag_coord'], t['point_coord'], t['builtins']) +
      ','.join('%d:%d:%d:%d:%d:%d' % (i['location'], i['size'], i['read'], i['type'], i['interp'], i['aux']) for i in t['inputs']))
PY
rm -r "$t"
echo "a3.twin $(cat a3.twin)"; sha256sum a3-0.bin a3-1.bin a3t-0.bin a3t-1.bin | cut -c1-16
