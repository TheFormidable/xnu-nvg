#!/bin/bash
# tools/tanda/45-mtl-ws.sh OUT: WindowServer's cost on NVG-MTL at rest (the D5 work: #240 P3 without CPU copies, #242 the leak,
# #246 staging without zero fill, #248 large allocations reused). CPU from its CPU time and memory from its RSS, over 60 s or more (3 min with NVG_TANDA_LARGA=1).
# Thresholds: < 20 % CPU and < 5 MB/min (12-dic before the fixes: 34-41 % and ~800 MB/min). No sudo, no windows.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
ck() { echo "CHECK $1 MTL $2 — $3"; }
p=$(pgrep -x WindowServer) || { ck FAIL "Presentación / WindowServer" "WindowServer no está"; exit 0; }
secs() { ps -o time= -p "$p" | awk -F'[:.]' '{ if (NF == 4) print $1 * 3600 + $2 * 60 + $3; else print $1 * 60 + $2 }'; }
c0=$(secs); t0=$(date +%s); r0=$(ps -o rss= -p "$p")
echo "t rss_kb cpu_time_s" > "$O/ws-rest.txt"
# quick run: at least 60 s, and as long as the other checks take (run.sh creates NVG_TANDA_STOP when they end), so in a
# full run it adds no waiting. NVG_TANDA_LARGA=1: 3 min. run.sh repeats a quick FAIL with the long one.
paso=${NVG_TANDA_PASO:-5}; min=12; stop=${NVG_TANDA_STOP:-}
[ "${NVG_TANDA_LARGA:-0}" = 1 ] && { min=36; stop=; }
n=0
while [ $n -lt $min ] || { [ -n "$stop" ] && [ ! -f "$stop" ] && [ $n -lt 120 ]; }; do
  sleep "$paso"; n=$((n + 1)); echo "$(( $(date +%s) - t0 )) $(ps -o rss= -p "$p") $(secs)" >> "$O/ws-rest.txt"
done
c1=$(secs); t1=$(date +%s); r1=$(ps -o rss= -p "$p")
[ "$(pgrep -x WindowServer)" = "$p" ] || { ck FAIL "Presentación / WindowServer" "WindowServer se reinició durante la medida"; exit 0; }
[ "$t1" -gt "$t0" ] || t1=$((t0 + 1))
cpu=$(( (c1 - c0) * 100 / (t1 - t0) )); mbmin=$(( (r1 - r0) * 60 / (t1 - t0) / 1024 ))
d="en reposo: ${cpu} % de CPU, RSS $((r1 >> 10)) MB (${mbmin} MB/min)"
if [ "$cpu" -lt 20 ] && [ "$mbmin" -lt 5 ]; then ck PASS "Presentación / WindowServer" "$d"; else ck FAIL "Presentación / WindowServer" "$d (umbral < 20 % y < 5 MB/min)"; fi
