#!/bin/bash
# pb13 blobs. pb12's exports gfx-0 (fragment, key slot 1) and gfx-1 (vertex, slot 0) are kept here.
#   h-0, h-1  their NVuc rebuilt by nvg_s3_blob_build_graphics (raw blocks, built-in graphics state, no GLVC tail),
#             the driver's keys                                               -> P12 draws 4096/4096?
#   k1        u3 (s1's NVuc, pb9) with x1's key: a driver key of another shader -> is the key tied to the binary?
#   k2        w2 (z1's NVuc, pb7) with s1's key                                  -> the same, the other way
#   w2+x6, x6+w2 (pb-blob-run.sh, no files): w2 (+200000) and x6 (+0) share x1's key; one after the other in one
#             process: does the second pipeline run its own NVuc, or the binary the first put in the driver's cache?
# usage: make_h.sh <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
S=$1; t=$(mktemp -d)
for i in 0 1; do
  python3 -I ../../../tools/pb_blob.py split gfx-$i.bin "$t/g$i" > /dev/null
  "$S" gfx "$t/g$i.nvuc" h-$i.bin; cp gfx-$i.key h-$i.key
done
cp u3.bin k1.bin; cp x1.key k1.key
cp w2.bin k2.bin; cp s1.key k2.key
rm -r "$t"
