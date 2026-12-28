#!/bin/bash
# tools/medicion/fps.sh [proceso|pid] [segundos]: mientras juegas, ¿al juego lo frena la GPU, el procesador o la pantalla?
# Solo lee: ni sudo ni ajustes. Tras lanzarlo hay 15 s para volver al juego; mide SEGUNDOS (35 por defecto) y luego
# perfila 10 s con sample. Salida en ~/xnu-nvg-work/medicion/fps/<fecha>/ con 99-resumen.txt.
# Fuentes: nvg-gpu (NVML de NVIDIA: uso, relojes, potencia, motivos de reloj), los flips de NVGAccelerator (nvga-present:
# imágenes que llegan a la pantalla), VRAM y PCIe (NVML, y VRAM por proceso al final), PerformanceStatistics, top del proceso y las estadísticas de presentación de
# NVGMetal/Vulkan del registro (presented/shown/dropped).
set -u
WHO=${1:-java}; RUN=${2:-35}; B=$HOME/xnu-nvg-work/medicion/bin
O=$HOME/xnu-nvg-work/medicion/fps/$(date +%Y%m%d-%H%M%S); mkdir -p "$O"
case "$WHO" in
  *[!0-9]*|'') PID=$(ps -axo pid=,pcpu=,comm= | awk -v n="$WHO" '{c=$3; for(i=4;i<=NF;i++)c=c" "$i; b=c; sub(/.*\//,"",b); if(b==n && $2+0>=m){m=$2+0;p=$1}} END{print p}');;
  *) PID=$WHO;;
esac
[ -n "$PID" ] && ps -p "$PID" >/dev/null 2>&1 || { echo "No encuentro el proceso \"$WHO\": abre el juego y pásame su nombre o pid"; exit 2; }
echo "Juego: pid $PID ($(ps -p "$PID" -o comm= | sed 's/.*\///'))  salida: $O"
ps -p "$PID" -o pid=,pcpu=,rss=,etime=,command= > "$O/00-juego.txt"; sw_vers >> "$O/00-juego.txt"
flips() { ioreg -rc NVGAccelerator -l -w0 2>/dev/null | grep -o '"nvga-present" = {[^}]*}' | grep -o '"flips"=[0-9]*' | head -1 | cut -d= -f2; }
hz=$(ioreg -rc NVGFramebuffer -l -w0 2>/dev/null | sed -n 's/.*"IOFBCurrentPixelClock" = \([0-9]*\).*/\1/p' | head -1)
for n in 15 14 13 12 11 10 9 8 7 6 5 4 3 2 1; do printf '\r  vuelve al juego: %2d ' $n; sleep 1; done; printf '\r  midiendo %s s...      \n' "$RUN"
f0=$(flips); t0=$(date +%s)
[ -x "$B/nvg-gpu" ] && { "$B/nvg-gpu" -l 1 > "$O/11-nvml.txt" 2>&1 & G=$!; } || G=
top -l $((RUN / 5 + 1)) -s 5 -pid "$PID" -stats pid,command,cpu,th,mem > "$O/12-top.txt" 2>&1 & T=$!
i=0; while [ $i -lt "$RUN" ]; do
  printf '%s ' "$(date +%T)" >> "$O/13-perf.txt"; ioreg -rc NVGAccelerator -d 1 -w0 2>/dev/null | grep -o '"PerformanceStatistics" = {[^}]*}' >> "$O/13-perf.txt" || echo >> "$O/13-perf.txt"
  sleep 1; i=$((i + 1)); done
[ -x "$B/nvg-gpu" ] && "$B/nvg-gpu" > "$O/14-procesos.txt" 2>&1   # VRAM por proceso: el juego frente al escritorio
f1=$(flips); t1=$(date +%s); [ -n "$G" ] && kill "$G" 2>/dev/null; wait "$T" 2>/dev/null
echo "  perfil del juego (10 s)..."; sample "$PID" 10 1 -file "$O/20-sample.txt" > "$O/20-sample.log" 2>&1
log show --start "$(date -r "$t0" '+%Y-%m-%d %H:%M:%S')" --style compact --predicate "processID == $PID AND (eventMessage CONTAINS \"presented\" OR eventMessage CONTAINS \"NVG\")" > "$O/30-log.txt" 2>&1 || true
S=$((t1 - t0)); [ $S -gt 0 ] || S=1
avg() { awk -v c="$2" '!/^#/ && $c ~ /^-?[0-9.]+$/ && $c >= 0 { s += $c; n++ } END { if (n) printf "%.1f", s / n; else printf "-" }' "$1"; }
{
  echo "segundos medidos: $S"
  [ -n "$f0" ] && [ -n "$f1" ] && echo "imágenes a la pantalla por segundo (flips de NVGA): $(( (f1 - f0) / S ))"
  [ -n "$hz" ] && echo "reloj de píxel de la pantalla: $hz"
  if [ -s "$O/11-nvml.txt" ]; then
    echo "NVML: uso GPU medio $(avg "$O/11-nvml.txt" 8) %, memoria $(avg "$O/11-nvml.txt" 9) %, reloj gráfico $(avg "$O/11-nvml.txt" 5) MHz, potencia $(avg "$O/11-nvml.txt" 3) W, temperatura $(avg "$O/11-nvml.txt" 2) C"
    echo "NVML: VRAM usada media $(avg "$O/11-nvml.txt" 12) MiB (libre $(avg "$O/11-nvml.txt" 13) MiB), PCIe hacia la GPU $(avg "$O/11-nvml.txt" 15) KB/s y desde ella $(avg "$O/11-nvml.txt" 14) KB/s (mucho tráfico con la VRAM llena = recursos en RAM del sistema)"
    echo "NVML motivos de reloj vistos: $(awk '!/^#/{print $NF}' "$O/11-nvml.txt" | sort | uniq -c | sort -rn | head -4 | tr '\n' ' ')"
  else echo "NVML: sin nvg-gpu (compila con tools/medicion/compilar.sh)"; fi
  echo "PerformanceStatistics: uso medio $(grep -o '"Device Utilization %"=[0-9]*' "$O/13-perf.txt" | cut -d= -f2 | awk '{s+=$1;n++} END{if(n) printf "%d %% (%d lecturas)", s/n, n; else print "-"}')"
  [ -s "$O/14-procesos.txt" ] && { echo "VRAM por proceso (NVML):"; grep -E 'VRAM' "$O/14-procesos.txt" | sort -k4 -rn | head -6; }
  echo "CPU del juego (top, %): $(awk -v p="$PID" '$1==p {print $3}' "$O/12-top.txt" | tail -n +2 | tr '\n' ' ')"
  echo "presentación (registro): $(grep -Eo 'presented [0-9]+[^,]*, shown [0-9]+[^,]*, dropped [0-9]+' "$O/30-log.txt" | tail -1)"
  g=$(avg "$O/11-nvml.txt" 8 2>/dev/null); c=$(awk -v p="$PID" '$1==p {print $3}' "$O/12-top.txt" | tail -n +2 | awk '{s+=$1;n++} END{if(n) printf "%d", s/n; else print 0}')
  if [ "${g%.*}" != "-" ] && [ "${g%.*}" -ge 90 ] 2>/dev/null; then echo "LECTURA: la GPU va al máximo (>= 90 %): limita la GPU"
  elif [ "${g%.*}" -lt 60 ] 2>/dev/null && [ "$c" -ge 90 ]; then echo "LECTURA: GPU con margen y un núcleo del juego lleno: limita el procesador (mira 20-sample.txt)"
  else echo "LECTURA: ni GPU ni CPU al máximo: mira si los flips coinciden con el refresco (límite de pantalla o sincronía)"; fi
} > "$O/99-resumen.txt" 2>&1
cat "$O/99-resumen.txt"; echo "Todo en: $O (dime los FPS que marcaba el juego)"
