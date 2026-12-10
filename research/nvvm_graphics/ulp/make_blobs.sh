#!/bin/bash
# Wrap the probe's NVuc (build.sh's nv/ and nva/) into compute pipeline binaries for gpu_run.c: NVDANVVM + NVuc + the
# 748-byte state of pb4's x1 export with local size 64 and no GLVC (pb5/pb6), then NVG_S3_PAD = 4096 zero bytes (u1: 15 of
# 145 tail-less blobs crashed pipeline creation at eglcore +0xc930a1, pb16/pb17's crash), key of x1
# (pb/payload/blobs/README.md).
# usage: make_blobs.sh <build out dir> <blob dir>   -> <blob dir>/<entry>[_a].{bin,key}, list.txt (entry fn type mode)
set -euo pipefail
D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools; X1=$D/../pb/payload/blobs/x1
O=$1; B=$2
mkdir -p "$B"
: > "$B/list.txt"
python3 -c "
import json
for k in json.load(open('$O/manifest.json')): print(k['entry'], k['fn'], k['type'], k['mode'])" | while read -r e fn ty md; do
  for v in nv nva; do
    s=""; [ $v = nva ] && s=_a
    [ -f "$O/$v/$e.nvuc" ] || continue
    python3 "$T/pb_blob.py" build "$O/$v/$e.nvuc" "$X1.bin" 64,1,1 "$B/$e$s.bin" 4096
    cp "$X1.key" "$B/$e$s.key"
    echo "$e$s $fn $ty $md" >> "$B/list.txt"
  done
done
echo "$(wc -l < "$B/list.txt") blobs in $B"
