#!/bin/bash
# pb34 blobs: S3 with a mesh stage. ms-1/ms2-1: air2nvvm --glvc of pb31's mt and mt2 (no Python, no driver GLVC: dp and
# cgopts from the model-5268 device template) and the NVuc NVIDIA's compiler makes of it on the CPU, which is pb31's
# dmt-1/dmt2-1 NVuc byte for byte (the binaries that drew 4096/4096); ms-0/ms2-0: g.frag's NVuc from pb31's dmt-0/dmt2-0
# exports. Each NVuc in this library's raw-block blob (s3_blob_tool gfx, nvg_s3_state_graphics). The probe takes the
# NVuc back out of the .bin and, for the mesh, compiles the .glvc in its own process instead (pb-api-run.sh --mesh).
# usage: make_ms.sh <air2nvvm> <probe_stages3> <NVIDIA lib dir> <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=$2; L=$3; S=$4; G=../../..; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
o="--templates $G/air2nvvm/templates --dp-templates $G/interpose/dp-templates --opt 2"
for s in ms:$G/air2nvvm/fixtures/metaltest/mesh.ll:meshTriangle:dmt ms2:../mesh/mt2.ll:meshThreads:dmt2; do
  IFS=: read -r n f e d <<< "$s"
  "$A" "$f" --entry "$e" --local-size 4,1,1 --link 'generated(5colorDv4_f)=0' -o "$t/a.bc" --glvc "$n-1.glvc" $o
  NOTRACE=1 STAGES=reload,compile GLVCIN="$n-1.glvc" UCOUT="$t/$n.raw" "$P" "$L" 3 > /dev/null
  python3 -I $G/tools/nvuc.py norm "$t/$n.raw" "$t/$n-1.nvuc" > /dev/null
  python3 -I - "$d-1.bin" "$t/$n-1.nvuc" "$d-0.bin" "$t/$n-0.nvuc" <<'PY'
import sys; sys.path.insert(0, '../../../tools'); import pb_blob
_, nv, _, _ = pb_blob.parts(pb_blob.inflate(open(sys.argv[1], 'rb').read()))
assert nv == open(sys.argv[2], 'rb').read(), f'{sys.argv[2]}: not the NVuc of {sys.argv[1]}'
_, nv, _, _ = pb_blob.parts(pb_blob.inflate(open(sys.argv[3], 'rb').read()))
open(sys.argv[4], 'wb').write(nv)
PY
  "$S" gfx "$t/$n-0.nvuc" "$n-0.bin"; "$S" gfx "$t/$n-1.nvuc" "$n-1.bin"
done
sha256sum ms-0.bin ms-1.bin ms-1.glvc ms2-0.bin ms2-1.bin ms2-1.glvc | cut -c1-16
