#!/bin/sh
# --tile: the tile functions of fixtures/tile become compute kernels over storage images. test_tile.sh AIR2NVVM [LLVM_DIS]
set -eu
bin=$1; dis=${2:-llvm-dis}; d=$(dirname "$0")/fixtures/tile; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
"$bin" "$d/tile.ll" --tile 32x32 --local-size 32,32,1 -o "$o/t.bc" --reflect "$o/t.json"
grep -q '"slot":120' "$o/t.json"; grep -q '"slot":121' "$o/t.json"
[ "$("$dis" "$o/t.bc" -o - | grep -c 'call .*@llvm.nvvm.surface.load')" = 2 ]
[ "$("$dis" "$o/t.bc" -o - | grep -c 'call .*@llvm.nvvm.surface.store')" = 2 ]
"$bin" "$d/tile.ll" --info-local --link-auto -o "$o/i.bc" --reflect "$o/i.json"   # as NVGMTLTextures.m's sampler reflection
refused() { want=$1; shift; if e=$("$bin" "$@" -o "$o/r.bc" 2>&1); then echo "FAIL: accepted: $*"; exit 1; fi; echo "$e" | grep -q "$want" || { echo "FAIL: $e"; exit 1; }; }
"$bin" "$d/tile_ms.ll" --tile 16x16 --samples 4 --local-size 16,16,1 --heap-index raw -o "$o/m.bc"
"$dis" "$o/m.bc" -o - | grep -q 'call .*@nv.glv.multisample.image.coord_v2i'
sed 's/i32 2, i16 %s)/i32 0, i16 %s)/' "$d/tile_ms.ll" > "$o/p.ll"; refused "per sample" "$o/p.ll" --tile 16x16 --samples 4 --local-size 16,16,1
sed 's/"implicit"/"explicit"/' "$d/tile.ll" > "$o/x.ll"; refused explicit "$o/x.ll" --tile 32x32 --local-size 32,32,1
sed 's/i32 1, <2 x i16> %1, i32 0, i16 0) #3/i32 ptrtoint (ptr @tile_k to i32), <2 x i16> %1, i32 0, i16 0) #3/' "$d/tile.ll" > "$o/c.ll"; refused computed "$o/c.ll" --tile 32x32 --local-size 32,32,1
echo "test_tile: PASS"
