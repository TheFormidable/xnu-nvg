#!/bin/bash
# pb29 blobs: threadgroup memory with no GLVC of the driver for it, and 16/8-bit threadgroup stores. ../tgw.ll,
# ../tgu.ll and ../tgb.ll (AIR written by hand, the kernels in their headers: s1's words, g*3 + 1 of the lane mirrored
# within each group of 64, through a threadgroup array of 32-bit words, of ushort, and of uchar with the low and high
# bytes of a value in two halves) through air2nvvm (which retypes a block with sub-word stores [N x i16] / [N x i8],
# NVIDIA's own form for shared 16/8-bit arrays) and air2glvc.py; the shared array words by
# glvc_splice.own_shared_words (word 31 the element stride, word 26 4), the storage-buffer words spliced from pb3's
# capture of inj's interface (same layout, shared='ours'); compiled on the CPU; wrapped with the threadgroup size;
# x1's key (P7's layout).
#   tg0 tgw: 32-bit words, STS [l.X4]          -> s1     tg1 tgu: STS.U16 [2l]        -> s1
#   tg2 tgb: STS.U8 [l] and [l + 64]           -> s1
# usage: make_tg.sh <air2nvvm> <probe_stages> <NVIDIA lib dir> <pb3 hook-d capture dir> <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=$2; L=$3; H=$4; S=$5; T=../../../tools; t=$(mktemp -d)
i=0
for n in tgw:256 tgu:128 tgb:128; do
  e=${n%%:*}; tg=${n#*:}
  "$A" ../$e.ll --entry $e -o "$t/$e.bc" --reflect "$t/$e.json" --local-size 64,1,1 --buffers ssbo > /dev/null
  python3 -I "$T/air2glvc.py" "$t/$e.bc" "$t/$e.json" "$t/$e.glvc" --opt 2 > /dev/null
  python3 -c "import sys; sys.path.insert(0, '$T'); import glvc_splice as G; \
open('$t/$e.sp.glvc', 'wb').write(G.splice(G.own_shared_words(open('$t/$e.glvc', 'rb').read()), \
open('$H/003-5-main.icd.glvc', 'rb').read(), shared='ours'))"
  NOTRACE=1 STAGES=reload,compile GLVCIN="$t/$e.sp.glvc" UCOUT="$t/$e.nvuc" "$P" "$L" 3 | tail -1
  "$S" build "$t/$e.nvuc" 64,1,1 tg$i.bin tg=$tg; cp x1.key tg$i.key
  i=$((i + 1))
done
rm -r "$t"
sha256sum tg0.bin tg1.bin tg2.bin | cut -c1-16
