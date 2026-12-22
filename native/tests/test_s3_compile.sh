#!/bin/sh
# nvg_s3_compile against the CPU harness (cloud: the unmodified 620.70.06 libraries in <lib dir>, no GPU): the GLVCs
# air2nvvm --glvc writes for pb31's two mesh functions and a compute and a graphics pair of the payload, with the
# pipeline-state keys spliced by nvg-core where the stage has them, each compiled in process and by probe_stages3;
# the NVuc (normalized) must be the same bytes.
# usage: test_s3_compile.sh <lib dir> <air2nvvm> <probe_stages3>
set -eu
L=$1; A=$2; P=$3
here=$(cd "$(dirname "$0")/.." && pwd); R=$(cd "$here/.." && pwd); G=$R/shader/nvvm_graphics
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
cc -std=c11 -O1 -g -Wall -Wextra -Werror -o "$t/tc" "$here/inproc/test_s3_compile.c" "$here/inproc/nvg_s3_compile.c" "$here/inproc/nvg_s3_blob.c" -ldl -lpthread
o="--templates $G/air2nvvm/templates --dp-templates $G/interpose/dp-templates --opt 2"
F=$G/air2nvvm/fixtures/metaltest
"$A" "$F/mesh.ll" --entry meshTriangle --local-size 4,1,1 --link 'generated(5colorDv4_f)=0' -o "$t/a.bc" --glvc "$t/0.glvc" $o
"$A" "$G/pb/payload/mesh/mt2.ll" --entry meshThreads --local-size 4,1,1 --link 'generated(5colorDv4_f)=0' -o "$t/a.bc" --glvc "$t/1.glvc" $o
"$A" "$F/core.air" --entry integerOracle --local-size 64,1,1 --ssbo 0,1 -o "$t/a.bc" --glvc "$t/2.glvc" $o
"$A" "$F/scene.air" --entry bloom --local-size 8,8,1 -o "$t/a.bc" --glvc "$t/3.glvc" $o
"$A" "$F/raster2.air" --entry stageInFrag --set 1 --link 'generated(5colorDv4_f)=0' -o "$t/a.bc" --glvc "$t/4.glvc" $o
"$A" "$F/raster2.air" --entry stageInVert --link 'generated(5colorDv4_f)=0' -o "$t/a.bc" --glvc "$t/5.glvc" $o
NVG_S3_ROUNDS=${NVG_S3_ROUNDS:-100} "$t/tc" "$L" "$t" "$t/0.glvc" "$t/1.glvc" "$t/2.glvc" "$t/3.glvc" "$t/4.glvc" "$t/5.glvc"
bad=0
for i in 0 1 2 3 4 5; do
    NOTRACE=1 STAGES=reload,compile GLVCIN="$t/$i.glvc" UCOUT="$t/$i.raw.nvuc" "$P" "$L" 3 >/dev/null
    python3 -I "$G/tools/nvuc.py" norm "$t/$i.raw.nvuc" "$t/$i.ref.nvuc" >/dev/null
    if cmp -s "$t/$i.nvuc" "$t/$i.ref.nvuc"; then echo "same NVuc as the harness: $i.glvc ($(wc -c < "$t/$i.nvuc") bytes)"; else echo "FAIL $i.glvc: NVuc differs from the harness"; bad=1; fi
done
exit $bad
