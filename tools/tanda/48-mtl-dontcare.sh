#!/bin/bash
# tools/tanda/48-mtl-dontcare.sh OUT: un adjunto DontCare/DontCare que el pase no escribe conserva lo que tenía
# (tools/pixeles/dontcare_keep.m, offscreen). Sin 6d7982d5 en el NVGMetal instalado falla. Sin sudo; con el cerrojo.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd)
C="CHECK"; R="MTL Adjunto DontCare/DontCare sin escribir: conserva su contenido"
if ! xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation "$X/tools/pixeles/dontcare_keep.m" \
    -o "$O/dontcare_keep" 2> "$O/dontcare_keep.build.log"; then
  echo "$C FAIL $R — dontcare_keep no compila (dontcare_keep.build.log)"; exit 0; fi
perl -e 'alarm shift; exec @ARGV' 90 "$O/dontcare_keep" > "$O/dontcare_keep.log" 2>&1; rc=$?
d=$(grep -a '^DONTCARE_KEEP ' "$O/dontcare_keep.log" | tail -1 | cut -c1-200)
case $rc in
  0) echo "$C PASS $R — $d";;
  1) echo "$C FAIL $R — $d";;
  142) echo "$C FAIL $R — la sonda se colgó (90 s)";;
  *) echo "$C FAIL $R — rc $rc: $d (dontcare_keep.log)";;
esac
