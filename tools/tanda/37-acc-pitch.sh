#!/bin/bash
# tools/tanda/37-acc-pitch.sh OUT: NVGA 0.6.43, IOSurface rows of 64 bytes. NVGA gives such planes video memory of the
# driver's 128-byte rows and converts the rows at each page-on/off, so WindowServer's windows import exactly (route P1)
# instead of going through the private image the CPU keeps in step (route P3: old content and flicker, AUDITORIA-VISUAL
# #1/#3). Checks: (1) the kext has it on (ioreg nvga-pitch-rows = driver); (2) no texture of WindowServer this boot went to
# P3 for its row pitch ("rows of N bytes ... not the M bytes"; 475 on 12-dic). Read only: no sudo, no windows, < 2 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
pr=$(ioreg -r -c NVGAccelerator -d 1 2>/dev/null | sed -n 's/.*"nvga-pitch-rows" = "\([a-z]*\)".*/\1/p' | head -1)
if [ "$pr" = driver ]; then echo "CHECK PASS ACC IOSurface: filas de 64 B — NVGA da a esos planos VRAM con filas de 128 B (nvga-pitch-rows = driver)"
else echo "CHECK FAIL ACC IOSurface: filas de 64 B — nvga-pitch-rows = '${pr:-ausente}' (NVGA anterior a 0.6.43 o nvgapitch=0)"; fi
lim 90 /usr/bin/log show --last boot --style compact --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal"' 2>/dev/null \
    | grep -E 'by the CPU route|by the copy route' | cut -c1-400 > "$O/ws-rutas.txt"
n=$(grep -c 'by the CPU route' "$O/ws-rutas.txt"); np=$(grep 'by the CPU route' "$O/ws-rutas.txt" | grep -c 'rows of [0-9]* bytes')
d="$n texturas de WindowServer por P3 este arranque, $np por el pitch (ws-rutas.txt; 12-dic: 475 por el pitch)"
if [ "$np" = 0 ]; then echo "CHECK PASS MTL Presentación / IOSurface 64 B — $d"; else echo "CHECK FAIL MTL Presentación / IOSurface 64 B — $d: $(grep -m1 'rows of' "$O/ws-rutas.txt" | cut -c1-200)"; fi
