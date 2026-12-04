#!/bin/bash
# payload/inj.glvc from payload/inj.ll (hand-written AIR of a Metal kernel) through air2nvvm and air2glvc.py, the
# same path as MetalTest's kernels (--buffers ssbo, 64 threads, opt 2). Cloud only (needs the air2nvvm build).
# usage: build_inj_glvc.sh <air2nvvm> [<probe_stages> <NVIDIA lib dir>]   (with probe_stages: also a CPU compile check)
set -euo pipefail
cd "$(dirname "$0")"
A=${1:?air2nvvm}; T=../tools; t=$(mktemp -d)
"$A" payload/inj.ll --entry inj -o "$t/inj.bc" --reflect "$t/inj.json" --local-size 64,1,1 --buffers ssbo
python3 -I "$T/air2glvc.py" "$t/inj.bc" "$t/inj.json" payload/inj.glvc --opt 2
if [ $# -ge 3 ]; then
  NOTRACE=1 STAGES=reload,compile GLVCIN=payload/inj.glvc UCOUT="$t/inj.nvuc" "$2" "$3" 3 | tail -1
  python3 -I "$T/nvuc.py" info "$t/inj.nvuc" | grep -o "'instructions': [0-9]*"
fi
rm -r "$t"
echo "payload/inj.glvc $(sha256sum payload/inj.glvc | cut -c1-16)"
