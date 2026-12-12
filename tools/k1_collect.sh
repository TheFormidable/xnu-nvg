#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Recoge, en un solo comando y de solo lectura, todo lo que un arranque K1 deja para diagnosticar: propiedades de ioreg
# (NVGRM, NVGA, NVGFB, NVGDisplay), log del sistema filtrado, informes de caídas y pánicos, CPU de WindowServer y un
# resumen con los contadores que importan. No instala, no carga nada, no toca el kernel.
#
#   tools/k1_collect.sh [MINUTOS] [DIR_SALIDA]        (por defecto 60 min, ~/nullmoth-claude/k1/collect-<fecha>)
#   sudo tools/k1_collect.sh --spin [MINUTOS] [DIR]   además: spindump -notarget 10 (para el cuelgue del detach de XnuNvgRM)
#
# Escribe DIR/summary.txt (léelo primero), DIR/*.txt|plist y DIR.tgz (lo que hay que pegar o subir).
set -u
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
SPIN=0
[ "${1:-}" = --spin ] && { SPIN=1; shift; }
MIN=${1:-60}
O=${2:-$HOME/nullmoth-claude/k1/collect-$(date +%Y%m%d-%H%M%S)}
mkdir -p "$O" || { echo "no puedo crear $O"; exit 1; }
S=$O/summary.txt
say() { echo "$*" | tee -a "$S"; }
: > "$S"
say "== k1_collect $(date) · últimos $MIN min · $O"
{ sw_vers; uname -a; echo; nvram boot-args 2>&1; echo; sysctl kern.boottime; uptime; } > "$O/sistema.txt" 2>&1
say "boot-args: $(nvram boot-args 2>/dev/null | cut -f2-)"
say "boot: $(sysctl -n kern.boottime 2>/dev/null | tr -d '\n')"

# 1. kexts de xnu-nvg cargados
kextstat 2>/dev/null | grep -i -E "xnu-nvg|nvg|NVRM|NVDA" > "$O/kexts.txt"
say "kexts xnu-nvg cargados: $(grep -c -i xnu-nvg "$O/kexts.txt")"
sed 's/^/  /' "$O/kexts.txt" | cut -c1-150 | tee -a "$S" >/dev/null

# 2. ioreg completo por clase (plist) y propiedades clave en texto
for c in XnuNvgRM NVGAccelerator NVGFramebuffer NVGDisplayDevice IOAccelerator; do
  ioreg -arxw0 -c "$c" > "$O/ioreg-$c.plist" 2>/dev/null
  ioreg -rxw0 -c "$c" -l > "$O/ioreg-$c.txt" 2>/dev/null
done
ioreg -rxw0 -c XnuNvgRM | grep -E 'xnvg-pat|xnvg-pcie|xnvg-state|xnvg-uvm' > "$O/props-rmp.txt"
ioreg -rxw0 -c NVGFramebuffer | grep -E 'nvg-hdr|gamma-|cursor-|vrr-on|nvg-audio|nvgfb-flips|nvgfb-' > "$O/props-fbr.txt"
ioreg -rxw0 -c NVGAccelerator -l | grep -E 'pace-|nvga-state|nvga-rm-version|pipe-transactions|nvga-present|nvga-wsurf|nvga-slots|nvga-events|nvga-perf|nvga-gpusel|NVGVideoDecode|MetalPluginName|IOAccelTypes|nvga-fbreg' > "$O/props-acc.txt"
plutil -extract 0.xnvg-log raw -o "$O/xnvg-log.txt" "$O/ioreg-XnuNvgRM.plist" 2>/dev/null
say "-- NVG-RMP"; cut -c1-160 "$O/props-rmp.txt" | head -12 | tee -a "$S" >/dev/null
say "-- NVG-FBR"; cut -c1-160 "$O/props-fbr.txt" | head -20 | tee -a "$S" >/dev/null
say "-- NVG-ACC"; cut -c1-160 "$O/props-acc.txt" | head -30 | tee -a "$S" >/dev/null

# 3. log del sistema: lo nuestro, y WindowServer aparte
P='process == "kernel" AND (eventMessage CONTAINS[c] "NVG" OR eventMessage CONTAINS[c] "XnuNvgRM" OR eventMessage CONTAINS[c] "Xid")'
log show --last "${MIN}m" --style compact --predicate "$P" > "$O/log-kernel.txt" 2>&1
log show --last "${MIN}m" --style compact --predicate 'eventMessage CONTAINS "NVGMetal" OR eventMessage CONTAINS "NVGA" OR eventMessage CONTAINS "nvg-core"' > "$O/log-nvgmetal.txt" 2>&1
log show --last "${MIN}m" --style compact --predicate 'process == "WindowServer" AND (messageType == error OR messageType == fault)' > "$O/log-ws-errores.txt" 2>&1
log show --last "${MIN}m" --style compact --predicate 'process == "WindowServer" OR process == "SkyLight" OR process == "CoreDisplay"' > "$O/log-ws.txt" 2>&1
say "-- contadores del log (últimos $MIN min)"
cnt() { printf '%6s  %s\n' "$(cat "$O"/log-*.txt 2>/dev/null | grep -c -E "$1")" "$2" | tee -a "$S" >/dev/null; }
cnt 'Xid' 'Xid (errores de GPU)'
cnt 'SPILLED' 'imágenes a memoria de sistema (SPILLED)'
cnt 'rescued after' 'VRAM -2 rescatado (rescued after)'
cnt 'IOSurface [0-9]+ plane [0-9]+.*refused' 'rechazos de import IOSurface'
cnt 'unrecognized selector|not implemented by NVGMetal|SPI-STUB' 'selectores no implementados'
cnt 'stalling for detach' 'stalling for detach'
cnt 'Unable to find display pipe' 'pipe de pantalla no encontrado'
cnt 'another task.s write was still out' 'escritor atascado (leído tal cual)'
cnt 'hazard' 'mensajes hazard'
cnt 'NVG_GUEST_HEAP_FATAL|nvg_realloc|nvg_free' 'heap del guest'
grep -h -E "unrecognized selector|not implemented by NVGMetal" "$O"/log-*.txt 2>/dev/null | sed -E 's/^[^ ]+ +[^ ]+ +[^ ]+ +//' | sort | uniq -c | sort -rn | head -15 > "$O/selectores-faltantes.txt"
[ -s "$O/selectores-faltantes.txt" ] && { say "-- selectores que faltan (top)"; cut -c1-160 "$O/selectores-faltantes.txt" | tee -a "$S" >/dev/null; }

# 4. caídas y pánicos desde el arranque
BT=$(sysctl -n kern.boottime | sed -E 's/.*sec = ([0-9]+).*/\1/')
mkdir -p "$O/informes"
for d in /Library/Logs/DiagnosticReports "$HOME/Library/Logs/DiagnosticReports" /Library/Logs/DiagnosticReports/Retired; do
  [ -d "$d" ] || continue
  find "$d" -maxdepth 1 -type f \( -name '*.ips' -o -name '*.panic' -o -name '*.crash' -o -name '*.spin' \) -newermt "@${BT:-0}" -exec cp -p {} "$O/informes/" \; 2>/dev/null
done
say "-- informes de caída/pánico desde el arranque: $(ls "$O/informes" | wc -l | tr -d ' ')"
ls -1 "$O/informes" | sed 's/^/  /' | tee -a "$S" >/dev/null

# 5. CPU ahora (¿WindowServer por software? ~300 % = sí; ~3 % = GPU)
top -l 2 -n 8 -o cpu -stats pid,command,cpu 2>/dev/null | tail -10 > "$O/top.txt"
say "-- CPU ahora"; tee -a "$S" < "$O/top.txt" >/dev/null
ws=$(top -l 2 -n 30 -o cpu -stats command,cpu 2>/dev/null | awk '/^WindowServer/ {v=$2} END {print v}')
say "WindowServer CPU: ${ws:-?} %"

# 6. spindump del cuelgue (solo con --spin y root)
if [ "$SPIN" = 1 ]; then
  if [ "$(id -u)" = 0 ]; then
    spindump -notarget 10 -o "$O/spindump.txt" > "$O/spindump.log" 2>&1
    say "spindump: $(wc -l < "$O/spindump.txt" 2>/dev/null) líneas ($O/spindump.txt); buscar IOServiceTerminate / XnuNvgRM"
  else say "spindump: hace falta sudo"; fi
fi

# 7. APFS: desmontajes sucios del arranque (solo informativo)
log show --last "${MIN}m" --style compact --predicate 'process == "kernel" AND eventMessage CONTAINS[c] "apfs" AND eventMessage CONTAINS[c] "unclean"' > "$O/apfs.txt" 2>&1
say "apfs unclean: $(grep -c . "$O/apfs.txt")"

tar -czf "$O.tgz" -C "$(dirname "$O")" "$(basename "$O")" 2>/dev/null && say "listo: $O.tgz  (y $S)"
