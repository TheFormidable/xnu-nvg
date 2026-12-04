#!/bin/bash
# pb7 blobs, built by native/inproc/nvg_s3_blob.c (the code NVGMetal links), all from z1.nvuc (pb6's kernel, +200000,
# compiled on the CPU by NVIDIA's compiler; absolute section pointers as the compiler returns them):
#   w1  raw-block zstd frame (no compressor), x1's state, x1's key        -> does the driver's decoder take raw blocks?
#   w2  as w1 with the built-in compute state (hash at +0x2a8 zero)      -> is a state with no driver export enough?
#   w3  as w2 with a key of our own (nvg_s3_key of the NVuc's SHA-256)   -> does the driver accept a key it never made?
# usage: make_w.sh <s3_blob_tool>   (cc -std=c11 native/inproc/nvg_s3_blob.c native/inproc/s3_blob_tool.c -o s3_blob_tool)
set -euo pipefail
cd "$(dirname "$0")"
S=$1; t=$(mktemp -d)
python3 -I ../../../tools/pb_blob.py split x1.bin "$t/x1" > /dev/null
"$S" build z1.nvuc 64,1,1 w1.bin "$t/x1.state"; cp x1.key w1.key
"$S" build z1.nvuc 64,1,1 w2.bin; cp x1.key w2.key
"$S" build z1.nvuc 64,1,1 w3.bin
"$S" key "$(python3 -I -c "import sys,hashlib; sys.path.insert(0,'../../../tools'); import nvuc; \
print(hashlib.sha256(nvuc.normalize(open('z1.nvuc','rb').read())[0]).hexdigest())")" w3.key
rm -r "$t"
