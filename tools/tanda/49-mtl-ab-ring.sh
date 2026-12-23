#!/bin/bash
# tools/tanda/49-mtl-ab-ring.sh OUT: constantes por cuadro en un anillo de buffers por argument buffer, 3 cuadros en vuelo: cada cuadro lee las suyas
# (tools/pixeles/ab_ring.m, offscreen; las montañas de No Man's Sky). Sin sudo; con el cerrojo.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd)
C="CHECK"; R="MTL Anillo de constantes por argument buffer: sin desfase entre cuadros"
if ! xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation "$X/tools/pixeles/ab_ring.m" \
    -o "$O/ab_ring" 2> "$O/ab_ring.build.log"; then
  echo "$C FAIL $R — ab_ring no compila (ab_ring.build.log)"; exit 0; fi
perl -e 'alarm shift; exec @ARGV' 120 "$O/ab_ring" > "$O/ab_ring.log" 2>&1; rc=$?
d=$(grep -a '^AB_RING ' "$O/ab_ring.log" | tail -1 | cut -c1-200)
case $rc in
  0) echo "$C PASS $R — $d";;
  1) echo "$C FAIL $R — $d";;
  142) echo "$C FAIL $R — la sonda se colgó (120 s)";;
  *) echo "$C FAIL $R — rc $rc: $d (ab_ring.log)";;
esac
