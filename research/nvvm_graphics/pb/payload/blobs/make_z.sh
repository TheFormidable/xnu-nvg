#!/bin/bash
# pb6 blob z1, built entirely in the cloud (no Mac, no hook, no driver export): a kernel pb3 never ran
# (payload/inj.ll with +200000), through air2nvvm and air2glvc.py, spliced with pb3's capture of the driver's GLVC of
# the same interface (dp, cgopts, opt, local, record words: the hook's default splice, reproduced byte for byte),
# compiled on the CPU by NVIDIA's GLVCompileNVVMIRToUCode (the CPU NVuc of inj equals the Mac's after normalization)
# and wrapped by pb_blob.py build with the state template of x1 (local size 64) and no GLVC.
# usage: make_z.sh <air2nvvm> <probe_stages> <NVIDIA lib dir> <pb3 hook-d capture dir>
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=$2; L=$3; H=$4; T=../../../tools; t=$(mktemp -d)
sed -e 's/100000/200000/g' -e 's/@inj(/@inj2(/; s/!{ptr @inj,/!{ptr @inj2,/' ../inj.ll > "$t/inj2.ll"
"$A" "$t/inj2.ll" --entry inj2 -o "$t/inj2.bc" --reflect "$t/inj2.json" --local-size 64,1,1 --buffers ssbo
python3 -I "$T/air2glvc.py" "$t/inj2.bc" "$t/inj2.json" "$t/inj2.glvc" --opt 2
python3 -c "import sys; sys.path.insert(0, '$T'); import glvc_splice as G; \
open('$t/inj2.sp.glvc', 'wb').write(G.splice(open('$t/inj2.glvc', 'rb').read(), open('$H/003-5-main.icd.glvc', 'rb').read()))"
NOTRACE=1 STAGES=reload,compile GLVCIN="$t/inj2.sp.glvc" UCOUT="$t/inj2.nvuc" "$P" "$L" 3 | tail -1
python3 "$T/pb_blob.py" build "$t/inj2.nvuc" x1.bin 64,1,1 z1.bin
cp x1.key z1.key
rm -r "$t"
