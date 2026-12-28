#!/bin/bash
# tools/tanda/30-acc.sh RESULTS: NVG-ACC rows of tools/paridad_pct.py with GPU < 1 (no sudo, no windows)
set -u
. "$(dirname "$0")/lib-ioreg.sh"
X=$(cd "$(dirname "$0")/../.." && pwd)
P=${NVGMETAL_DIR:-$(. "$(dirname "$0")/lib-probes.sh"; printf %s "$P")}; P=${P:-$X/build/final/nvgmetal}   # the NVGMetal build matching the installed bundle: bundle + GPU probes
acc=$(ior NVGAccelerator); echo "$acc" > "$R/acc-ioreg.txt"
[ -n "$acc" ] || { check FAIL ACC "IOSurface: import/export, page-on/off" "no NVGAccelerator in ioreg"; exit 0; }
# PerformanceStatistics: published and moving (two reads 3 s apart)
ps0=$(printf '%s\n' "$acc" | grep '"PerformanceStatistics"' | head -1); r0=$(num "$(printf '%s\n' "$acc" | grep '"nvga-perf"')" utilization-reads)
# wait for the counter to move, 3 s at most
for i in 1 2 3 4 5 6; do sleep 0.5; acc2=$(ior NVGAccelerator); r1=$(num "$(printf '%s\n' "$acc2" | grep '"nvga-perf"')" utilization-reads); [ -n "$r1" ] && [ "$r1" != "$r0" ] && break; done
if printf '%s' "$ps0" | grep -q 'Device Utilization %' && printf '%s' "$ps0" | grep -q 'vramUsedBytes' && [ "$r1" -gt "$r0" ]; then
  check PASS ACC "PerformanceStatistics y ritmo de telemetría" "keys published, utilization reads $r0 -> $r1"
else check FAIL ACC "PerformanceStatistics y ritmo de telemetría" "utilization reads $r0 -> $r1; $(printf '%s' "$ps0" | cut -c1-120)"; fi
# capture: WindowServer's screen capture (the path screen sharing and screenshots take), silent, to a file
if [ "${NVG_TANDA_SIN_CAPTURA:-0}" = 1 ]; then check SKIP ACC "Captura / screen sharing" "sin captura del escritorio en esta pasada"; else
tmo 30 screencapture -x -t png "$R/acc-capture.png" 2>"$R/acc-capture.err"
sz=$(stat -f %z "$R/acc-capture.png" 2>/dev/null || echo 0)
dims=$(sips -g pixelWidth -g pixelHeight "$R/acc-capture.png" 2>/dev/null | awk '/pixel/{printf "%s ", $2}')
# a black or empty capture compresses to almost nothing: a real desktop at 1080p is well over 100 KB
if [ "$sz" -gt 100000 ]; then check PASS ACC "Captura / screen sharing" "screencapture $dims($sz bytes); Isaac's list: look at acc-capture.png"
else check FAIL ACC "Captura / screen sharing" "screencapture gave $sz bytes ($dims) $(head -1 "$R/acc-capture.err")"; fi
fi
# residency eviction: the driver's pageable memory (NVG_PAGEABLE=1) is what k1_paridad.sh runs; read its last result
pg=$(ls -td "$X"/k1-results/diario-*/ "$X"/k1-results/paridad-*/ 2>/dev/null | head -1)
if [ -n "$pg" ] && grep -qE '^ *[0-9]+ PASS' "$pg"/paridad.out "$pg"/summary.txt 2>/dev/null && ! grep -qE '^ *[0-9]+ FAIL' "$pg"/summary.txt 2>/dev/null; then
  check PASS ACC "Desalojo de residencia" "NVG_PAGEABLE=1 MetalTest in $(basename "$pg")"
else check SKIP ACC "Desalojo de residencia" "no NVG_PAGEABLE=1 run with PASS found (k1_paridad.sh runs it: ${pg:-none})"; fi
check SKIP ACC "Selección de GPU / multi-GPU" "one GPU in this Mac"
# long use: Xid since boot (the RM's own count, xnvg-xid) and WindowServer's age
rm=$(ior XnuNvgRM); xc=$(num "$(printf '%s\n' "$rm" | grep '"xnvg-xid"')" count); xl=$(num "$(printf '%s\n' "$rm" | grep '"xnvg-xid"')" last)
up=$(ps -o etime= -p "$(pgrep -x WindowServer | head -1)" 2>/dev/null | tr -d ' ')
if [ "$xc" = 0 ]; then check PASS ACC "Estabilidad en uso largo (0 Xid)" "0 Xid since boot, WindowServer up $up"
elif [ "$xc" -le "${NVG_TANDA_XID0:-0}" ]; then check SKIP ACC "Estabilidad en uso largo (0 Xid)" "$xc Xid anteriores a esta pasada (último $xl), ninguno nuevo; tras reiniciar se puede comprobar"
else check FAIL ACC "Estabilidad en uso largo (0 Xid)" "$((xc - ${NVG_TANDA_XID0:-0})) Xid nuevos ($xc since boot, last $xl), WindowServer up $up"; fi
# nv12: a two-plane '420v' surface, each plane written by the GPU and read back at its own offset (nvgmetal_present, offscreen)
BD=$P/NVGMetal.bundle; [ -d "$BD" ] || BD=${NVGMETAL_BUNDLE:-/Library/GPUBundles/NVGMetal.bundle}
if [ -x "$P/nvgmetal_present" ] && [ -d "$BD" ]; then
  ( cd "$P" && tmo 120 ./nvgmetal_present "$BD" --frames 1 --no-window ) > "$R/acc-present.log" 2>&1
  nv=$(grep -E 'nv12|420v|420f' "$R/acc-present.log"); nf=$(printf '%s\n' "$nv" | grep -c '^FAIL'); no=$(printf '%s\n' "$nv" | grep -c '^ok')
  if [ "$no" -gt 0 ] && [ "$nf" = 0 ]; then check PASS ACC "Superficies multiplano (nv12 plano 1)" "nvgmetal_present: $no nv12/420v/420f checks ok"
  else check FAIL ACC "Superficies multiplano (nv12 plano 1)" "$no ok, $nf FAIL: $(printf '%s\n' "$nv" | grep '^FAIL' | head -1 | cut -c1-140)"; fi
else check SKIP ACC "Superficies multiplano (nv12 plano 1)" "no nvgmetal_present in $P or no $BD"; fi
