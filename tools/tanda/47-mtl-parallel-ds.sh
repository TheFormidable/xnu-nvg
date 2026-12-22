#!/bin/bash
# tools/tanda/47-mtl-parallel-ds.sh OUT: un parallel render encoder conserva pipeline y depth-stencil en el 2.º
# sub-encoder (tools/pixeles/parallel_ds.m, offscreen). Sin 481cf563 en el NVGMetal instalado falla («draw with no
# render pipeline»). Sin sudo; con el cerrojo de la GPU.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd)
C="CHECK"; R="MTL Parallel encoder: pipeline y depth-stencil en el 2.º sub-encoder"
if ! xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation "$X/tools/pixeles/parallel_ds.m" \
    -o "$O/parallel_ds" 2> "$O/parallel_ds.build.log"; then
  echo "$C FAIL $R — parallel_ds no compila (parallel_ds.build.log)"; exit 0; fi
perl -e 'alarm shift; exec @ARGV' 90 "$O/parallel_ds" > "$O/parallel_ds.log" 2>&1; rc=$?
d=$(grep -a '^PARALLEL_DS ' "$O/parallel_ds.log" | tail -1 | cut -c1-200)
case $rc in
  0) echo "$C PASS $R — $d";;
  1) echo "$C FAIL $R — $d";;
  142) echo "$C FAIL $R — la sonda se colgó (90 s)";;
  *) echo "$C FAIL $R — rc $rc: $d (parallel_ds.log)";;
esac
