#!/bin/bash
# tools/tanda/30-acc.sh OUT: NVG-ACC rows with no full GPU note yet (tools/paridad_pct.py). ioreg, one offscreen screencapture,
# one offscreen VideoToolbox decode (vthw --metal) and the summary k1_rendimiento.sh left in this boot. No sudo, no windows, < 3 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
X=$(cd "$(dirname "$0")/../.." && pwd)
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
ck() { echo "CHECK $1 ACC $2 — $3"; }
boot=$(sysctl -n kern.boottime | sed -n 's/.*sec = \([0-9]*\).*/\1/p')
# the newest k1-results/<prefix>-*/summary.txt written in this boot
this_boot() { for d in $(ls -dt "$X"/k1-results/$1-* 2>/dev/null); do [ "$(stat -f %m "$d/summary.txt" 2>/dev/null || echo 0)" -gt "$boot" ] && { echo "$d/summary.txt"; return; }; done; }

# PerformanceStatistics: what Activity Monitor and nvg-smi read, twice, 2 s apart
ps1=$(lim 20 ioreg -rxw0 -c NVGAccelerator -d1 2>/dev/null | grep '"PerformanceStatistics"' | head -1); sleep 2
ps2=$(lim 20 ioreg -rxw0 -c NVGAccelerator -d1 2>/dev/null | grep '"PerformanceStatistics"' | head -1)
printf '%s\n%s\n' "$ps1" "$ps2" > "$O/acc-perf.txt"
k() { printf '%s\n' "$2" | sed -n "s/.*\"$1\"=\([0-9]*\).*/\1/p" | head -1; }
used=$(k vramUsedBytes "$ps2"); free=$(k vramFreeBytes "$ps2"); dev=$(k "Device Utilization %" "$ps2"); t=$(k "Temperature(C)" "$ps2")
if [ -n "$used" ] && [ "$used" -gt 0 ] && [ -n "$free" ] && [ -n "$dev" ]; then
  ck PASS "PerformanceStatistics y ritmo de telemetría" "VRAM usada $((used >> 20)) MiB, libre $((free >> 20)) MiB, uso $dev %, ${t:-?} C"
else ck FAIL "PerformanceStatistics y ritmo de telemetría" "faltan claves: usada '${used:-}' libre '${free:-}' uso '${dev:-}'"; fi

# Capture: the screen through WindowServer's capture path, to a file (nothing on screen)
rm -f "$O/captura.png"; lim 30 screencapture -x -t png "$O/captura.png" 2> "$O/captura.err"
sz=$(stat -f %z "$O/captura.png" 2>/dev/null || echo 0)
w=$(sips -g pixelWidth "$O/captura.png" 2>/dev/null | awk '/pixelWidth/{print $2}')
if [ "$sz" -gt 51200 ] && [ -n "$w" ]; then ck PASS "Captura / screen sharing" "screencapture ${w} px de ancho, $((sz >> 10)) KiB (OBS/Zoom sin probar)"
else ck FAIL "Captura / screen sharing" "screencapture sin imagen útil ($sz B): $(head -c 120 "$O/captura.err")"; fi

# Residency eviction: the driver's paging is the default since 14-dic; k1_rendimiento.sh ran MetalTest with it ("base")
s=$(this_boot rendimiento)
if [ -z "$s" ]; then ck SKIP "Desalojo de residencia" "no hay k1-results/rendimiento-* de este arranque"
else
  cp "$s" "$O/acc-rendimiento-summary.txt"
  b=$(grep -m1 '^base rc=' "$s"); p=$(printf '%s\n' "$b" | sed -n 's/.* PASS \([0-9]*\).*/\1/p'); f=$(printf '%s\n' "$b" | sed -n 's/.* FAIL \([0-9]*\).*/\1/p')
  rf=$(grep -c 'NVG_HEAP32_.*REFUSED' "$s")
  if [ -n "$p" ] && [ "${p:-0}" -gt 0 ] && [ "${f:-1}" = 0 ] && [ "$rf" = 0 ]; then ck PASS "Desalojo de residencia" "MetalTest con paginación del driver: $b, 0 rechazos del RM"
  else ck FAIL "Desalojo de residencia" "${b:-sin línea base}; rechazos NVG_HEAP32 $rf"; fi
fi

# Two-plane surfaces: an H.264 clip through VideoToolbox with NVGMetal's decoder; every frame's luma and chroma planes are
# compared with FFmpeg's md5 (vthw), so a wrong plane 1 fails it
V=$X/metal/video/gpu
if lim 120 clang -fobjc-arc -O1 -I"$V" "$V/vthw.m" -o "$O/vthw" -framework Foundation -framework VideoToolbox -framework CoreMedia \
     -framework CoreVideo -framework Metal 2> "$O/vthw-build.txt"; then
  ( cd "$V" && lim 60 "$O/vthw" --metal corpus/h264_high.264 ) > "$O/vthw.txt" 2>&1
  r=$(grep -a '^corpus/' "$O/vthw.txt" | tail -1)
  case "$r" in
    *"hardware yes"*": PASS") ck PASS "Superficies multiplano (nv12 plano 1)" "$r";;
    "") ck FAIL "Superficies multiplano (nv12 plano 1)" "vthw sin resultado: $(tail -1 "$O/vthw.txt" | cut -c1-140)";;
    *) ck FAIL "Superficies multiplano (nv12 plano 1)" "$r";;
  esac
else ck SKIP "Superficies multiplano (nv12 plano 1)" "vthw no compila: $(head -1 "$O/vthw-build.txt" | cut -c1-140)"; fi

# Xids this boot: XnuNvgRM counts the ones the RM reported (xnvg-xid); the log is the fallback
c=$(lim 20 ioreg -rxw0 -c XnuNvgRM -d1 2>/dev/null | sed -n 's/.*"xnvg-xid" = {.*"count"=\([0-9]*\).*/\1/p' | head -1)
src=xnvg-xid
[ -n "$c" ] || { c=$(lim 60 log show --last boot --predicate 'eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep -c 'Xid'); src=log; }
up=$(( $(date +%s) - boot ))
if [ "$c" = 0 ]; then ck PASS "Estabilidad en uso largo (0 Xid)" "0 Xid en $((up / 60)) min de arranque ($src)"
else ck FAIL "Estabilidad en uso largo (0 Xid)" "$c Xid en $((up / 60)) min ($src)"; fi
