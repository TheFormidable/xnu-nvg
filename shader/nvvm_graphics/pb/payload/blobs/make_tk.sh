#!/bin/bash
# pb38 blobs: S3 with an object (task) stage, from Apple's AIR alone. tk (objectMain + meshPayload) and tc (objectChk +
# meshPayloadChk), air2nvvm --glvc of fixtures/metal-src/meshobj.air and meshobj_chk.ll (pb37's GLVCs), each with its
# pipeline-state keys set by metal/core's nvg_glvc_with_state (glvc_state_tool) as NVGMetal sets them: the object stage
# as a compute stage's, the mesh stage behind an object stage (meshUsesTaskShader true: the payload read is the driver's
# ISBERD.ATTR.32 [0x20]) with g.frag's reads (gl_FragCoord.xy), the P11 target R32Uint. <n>-0: the task NVuc, <n>-1:
# the mesh NVuc, NVIDIA's compiler on the CPU; <n>-2: g.frag's NVuc from pb31's dmt-0 export. Each NVuc in this
# library's raw-block blob (s3_blob_tool gfx). The probe compiles <n>-0/-1.glvc in its own process instead
# (pb-api-run.sh --task) and calls nvg_s3_task_pipeline.
# usage: make_tk.sh <air2nvvm> <glvc_state_tool> <probe_stages3> <NVIDIA lib dir> <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
A=$1; T=$2; P=$3; L=$4; S=$5; G=../../..; F=$G/air2nvvm/fixtures/metal-src; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
o="--templates $G/air2nvvm/templates --dp-templates $G/interpose/dp-templates --opt 2"
python3 -I - dmt-0.bin "$t/f.nvuc" <<'PY'
import sys; sys.path.insert(0, '../../../tools'); import pb_blob
_, nv, _, _ = pb_blob.parts(pb_blob.inflate(open(sys.argv[1], 'rb').read()))
open(sys.argv[2], 'wb').write(nv)
PY
for s in tk:objectMain:meshPayload:meshobj.air tc:objectChk:meshPayloadChk:meshobj_chk.ll; do
  IFS=: read -r n eo em src <<< "$s"
  "$A" "$F/$src" --entry "$eo" --local-size 2,1,1 -o "$t/o.bc" --glvc "$t/o.glvc" $o
  "$A" "$F/$src" --entry "$em" --local-size 4,1,1 -o "$t/m.bc" --glvc "$t/m.glvc" $o
  "$T" "$t/o.glvc" "$n-0.glvc" object > /dev/null
  "$T" "$t/m.glvc" "$n-1.glvc" mesh --frag-coord 3 --object-stage > /dev/null
  for i in 0 1; do
    NOTRACE=1 STAGES=reload,compile GLVCIN="$n-$i.glvc" UCOUT="$t/$i.raw" "$P" "$L" 3 > /dev/null
    python3 -I $G/tools/nvuc.py norm "$t/$i.raw" "$t/$i.nvuc" > /dev/null
    "$S" gfx "$t/$i.nvuc" "$n-$i.bin"
  done
  "$S" gfx "$t/f.nvuc" "$n-2.bin"
done
sha256sum tk-0.bin tk-1.bin tk-2.bin tk-0.glvc tk-1.glvc tc-0.bin tc-1.bin tc-0.glvc tc-1.glvc | cut -c1-16
