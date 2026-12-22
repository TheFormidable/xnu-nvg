#!/bin/bash
# tools/tanda/39-acc-f4.sh OUT: NVGA F4 (Terminal not redrawing, 22-dic): WindowServer reads the app's IOSurface before
# the app's first Metal write (tools/f4sonda). With the installed NVGA of reinicio17 the 8 writes are lost; with
# 099179263 (reinicio18) none. No sudo; the only tanda check that shows a window (256x256, about 10 s). GPU lock held.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd)
C="CHECK"; R="ACC IOSurface: lector antes que el primer escritor (F4)"
if ! xcrun clang -fobjc-arc -O1 -framework Cocoa -framework Metal -framework IOSurface -framework QuartzCore \
    -framework IOKit "$X/tools/f4sonda/f4sonda.m" -o "$O/f4sonda" 2> "$O/build.log"; then
  echo "$C FAIL $R — f4sonda no compila (build.log)"; exit 0; fi
perl -e 'alarm shift; exec @ARGV' 90 "$O/f4sonda" > "$O/f4sonda.log" 2>&1; rc=$?
d=$(grep -a '^F4SONDA ' "$O/f4sonda.log" | tail -1 | cut -c1-200)
case $rc in
  0) echo "$C PASS $R — $d";;
  1) echo "$C FAIL $R — $d";;
  142) echo "$C FAIL $R — la sonda se colgó (90 s)";;
  *) echo "$C SKIP $R — rc $rc: $d";;
esac
