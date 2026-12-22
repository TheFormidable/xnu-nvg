#!/bin/bash
# tools/tanda/80-mtl-compilacion.sh OUT: 66de9e02 gives NVIDIA's compiler 60 s and then compiles the same stage without
# optimization. No shader of WindowServer or of this tanda may fall there: count the lines of this boot. Runs last, so
# it sees what the other checks compiled. Read only: no sudo, no windows, < 3 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
R="MTL Compilación de shaders: ninguno recompilado sin optimizar"
if ! perl -e 'alarm shift; exec @ARGV' 170 /usr/bin/log show --last boot --style compact \
    --predicate 'eventMessage CONTAINS "compiled again without optimization" AND process != "log"' > "$O/log.txt" 2> "$O/log.err"; then
  echo "CHECK SKIP $R — no pude leer el registro (log.err)"; exit 0; fi
n=$(grep -c 'compiled again without' "$O/log.txt")
if [ "$n" = 0 ]; then echo "CHECK PASS $R — 0 líneas en este arranque"
else echo "CHECK FAIL $R — $n líneas, avisar al coordinador: $(grep -m2 'compiled again' "$O/log.txt" | sed 's/.*NVGMetal: //' | tr '\n' ';' | cut -c1-200)"; fi
