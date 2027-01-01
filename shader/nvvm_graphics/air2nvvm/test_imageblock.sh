#!/bin/sh
# Explicit imageblocks in kernels (S11, src/imageblock.cpp): their cells become threadgroup memory. CPU only.
# test_imageblock.sh AIR2NVVM [LLVM_DIS]
set -eu
bin=$1; dis=${2:-llvm-dis}; d=$(dirname "$0")/fixtures/imageblock; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
refused() { want=$1; shift; if e=$("$bin" "$@" -o "$o/r.bc" 2>&1); then echo "FAIL: accepted: $*"; exit 1; fi; echo "$e" | grep -q "$want" || { echo "FAIL: $e"; exit 1; }; }
# one cell per thread: 1024 cells of 8 B, coordinates linearised on the threadgroup's width
"$bin" "$d/shared.ll" --local-size 8,8,1 -o "$o/s.bc" --reflect "$o/s.json"
grep -q '"kind":"shared","global":"nvmtl.imageblock","set":0,"binding":0,"slot":0,"bytes":8192' "$o/s.json"
"$dis" "$o/s.bc" -o - > "$o/s.ll"
grep -q '@nvmtl.imageblock = internal addrspace(3) global \[2048 x i32\]' "$o/s.ll"
[ "$(grep -c 'call i32 @llvm.umin.i32(i32 %[0-9]*, i32 1023)' "$o/s.ll")" = 2 ]
! grep -q 'addrspace(4) @air\|air.imageblock_data' "$o/s.ll"
# k * threads_per_threadgroup + tid with k < 2 (MPS's Lanczos form): two threadgroups per axis, the 16 KiB tile
"$bin" "$d/strided.ll" --local-size 8,8,1 -o "$o/t.bc" --reflect "$o/t.json"
grep -q '"global":"nvmtl.imageblock","set":0,"binding":0,"slot":0,"bytes":16384' "$o/t.json"
"$dis" "$o/t.bc" -o - > "$o/t.ll"
grep -q 'imageblock.stride = mul i32 %[0-9]*, 2' "$o/t.ll"
[ "$(grep -c 'mul i32 %[0-9]*, %imageblock.stride' "$o/t.ll")" = 2 ]
! grep -q 'air.get_imageblock' "$o/t.ll"
# the reflection-only pass (--info-local, as NVGMTLTextures.m and the pipeline's reflection run it) takes them too
for f in shared strided; do "$bin" "$d/$f.ll" --info-local --link-auto -o "$o/i.bc" --reflect "$o/i.json"; grep -q '"status":"ok"' "$o/i.json"; done
# texture.write(slice, region, coord): two loops, one cell load and one texel store; without a region, the whole block
"$bin" "$d/slice.ll" --local-size 8,4,1 --link-auto --heap-index raw -o "$o/c.bc" --reflect "$o/c.json"
"$dis" "$o/c.bc" -o - > "$o/c.ll"
[ "$(grep -c 'call void @llvm.nvvm.surface.store' "$o/c.ll")" = 1 ]
grep -q 'slice.y = phi i32' "$o/c.ll"; grep -q 'slice.x = phi i32' "$o/c.ll"
grep -q 'icmp ult i32 %slice.y, 4' "$o/c.ll"; grep -q 'icmp ult i32 %slice.x, 8' "$o/c.ll"
! grep -q 'imageblock_slice\|addrspace(4) @air' "$o/c.ll"
sed 's/i1 true, <2 x i16> zeroinitializer, <2 x i16> <i16 8, i16 4>/i1 false, <2 x i16> zeroinitializer, <2 x i16> undef/' "$d/slice.ll" > "$o/e.ll"
"$bin" "$o/e.ll" --local-size 8,4,1 --link-auto --heap-index raw -o "$o/e.bc" --reflect "$o/e.json"
"$dis" "$o/e.bc" -o - | grep -q 'icmp ult i32 %slice.x, %'
# the builder is not left at a deleted instruction: the same answer every time (it crashed one run in four)
for i in 1 2 3 4 5 6 7 8; do "$bin" "$d/slice.ll" --classify --link-auto --heap-index raw -o /dev/null | grep -q '"status":"ok"'; done
# what is not carried says so
sed 's/%c = add <2 x i16> %off, %tid/%c = mul <2 x i16> %tid, %tid/' "$d/strided.ll" > "$o/u.ll"; refused "bounded linear" "$o/u.ll" --local-size 8,8,1
sed 's/%done = icmp eq i16 %k1, 2/%done = icmp eq i16 %k1, %k/' "$d/strided.ll" > "$o/v.ll"; refused "bounded linear" "$o/v.ll" --local-size 8,8,1
sed 's/!"explicit", !"air.imageblock_data_size", i32 8,/!"explicit",/' "$d/shared.ll" > "$o/w.ll"; refused "air.imageblock_data_size" "$o/w.ll" --local-size 8,8,1
sed 's/store float %r, ptr addrspace(1) %dst, align 4/store float %r, ptr addrspace(1) %dst, align 4\n  store ptr addrspace(4) %q, ptr addrspace(1) %dst, align 8/' "$d/strided.ll" > "$o/x.ll"; refused "stored to memory" "$o/x.ll" --local-size 8,8,1
echo "test_imageblock: PASS"
