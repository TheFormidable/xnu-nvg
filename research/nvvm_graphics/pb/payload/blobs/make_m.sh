#!/bin/bash
# pb18 blobs, all by nvg_s3_blob with NVG_S3_PAD (8d80fbb), all under x1's key (one driver key for every compute
# binary), to see whether two of ours with different kernels can share one key in a process:
#   m1  s1's NVuc (threadgroup 256 B), built-in state       -> s1's words
#   m2  z1's NVuc (+200000), built-in state                 -> g*3 + 1 + 200000
#   hp-0, hp-1  pb12's fragment and vertex NVuc rebuilt with the padding, the driver's keys
# usage: make_m.sh <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
S=$1; t=$(mktemp -d)
python3 -I ../../../tools/pb_blob.py split s1.bin "$t/s1" > /dev/null
"$S" build "$t/s1.nvuc" 64,1,1 m1.bin tg=256; cp x1.key m1.key
"$S" build z1.nvuc 64,1,1 m2.bin; cp x1.key m2.key
for i in 0 1; do
  python3 -I ../../../tools/pb_blob.py split gfx-$i.bin "$t/g$i" > /dev/null
  "$S" gfx "$t/g$i.nvuc" hp-$i.bin; cp gfx-$i.key hp-$i.key
done
rm -r "$t"
