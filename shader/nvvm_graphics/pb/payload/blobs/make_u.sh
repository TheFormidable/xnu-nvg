#!/bin/bash
# pb9 blobs, built by native/inproc/nvg_s3_blob.c (s3_blob_tool pack). s1.bin/s2.bin are pb8's exports of s1.comp
# (256 B of threadgroup memory and a barrier) and s2.comp (16 KiB); their state words beyond pb2-pb7's: 0x44 = the
# threadgroup bytes, 0x50 = 0x100, 0x54 = 0x1000000, 0x58 = 0x100, 0x64 = 2, 0x68 = 7.
#   u3  s1's NVuc, the built-in state with all six words: byte for byte s1's export state (hash, tail zeroed) -> expect s1's words
#   u5  s2's NVuc, the same with 0x44 = 0x4000                                        -> 16 KiB
#   u2  s1's NVuc, the built-in state with only 0x44 = 0x100                          -> are 0x50-0x68 needed? (last: may fault)
#   v1  z1's NVuc (w2) with a nonzero hash 0x11111111 0x22222222 0x3333 at 0x2a8      -> pb7's w1 crash: hash + raw blocks?
# usage: make_u.sh <s3_blob_tool>
set -euo pipefail
cd "$(dirname "$0")"
S=$1; t=$(mktemp -d)
for k in s1 s2; do python3 -I ../../../tools/pb_blob.py split $k.bin "$t/$k" > /dev/null; done
Z="w=0x2a8:0 w=0x2ac:0 w=0x2b0:0 w=0x2d0:0 w=0x2d8:0 w=0x2e0:0"
TG="w=0x50:0x100 w=0x54:0x1000000 w=0x58:0x100 w=0x64:2 w=0x68:7"
"$S" pack "$t/s1.nvuc" 64,1,1 u3.bin w=0x44:0x100 $TG any; cp s1.key u3.key
"$S" pack "$t/s2.nvuc" 64,1,1 u5.bin w=0x44:0x4000 $TG any; cp s2.key u5.key
"$S" pack "$t/s1.nvuc" 64,1,1 u2.bin w=0x44:0x100 any; cp s1.key u2.key
"$S" pack z1.nvuc 64,1,1 v1.bin w=0x2a8:0x11111111 w=0x2ac:0x22222222 w=0x2b0:0x3333; cp x1.key v1.key
rm -r "$t"
