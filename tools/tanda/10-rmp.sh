#!/bin/bash
# tools/tanda/10-rmp.sh RESULTS: NVG-RMP rows of tools/paridad_pct.py with GPU < 1, from ioreg and this boot's log (no sudo)
set -u
. "$(dirname "$0")/lib-ioreg.sh"
rm=$(ior XnuNvgRM); echo "$rm" > "$R/rmp-ioreg.txt"; ba=$(sysctl -n kern.bootargs)
[ -n "$rm" ] || { check FAIL RMP "Arranque RM/GSP, canales, memoria" "no XnuNvgRM in ioreg"; exit 0; }
p=$(prop "$rm" xnvg-pcie); n=$(prop "$rm" xnvg-pcie-narrow)
if [ -n "$p" ]; then check PASS RMP "Enlace PCIe / ReBAR (xnvg-pcie)" "$p narrow=$n"; else check FAIL RMP "Enlace PCIe / ReBAR (xnvg-pcie)" "xnvg-pcie missing"; fi
a=$(prop "$rm" xnvg-aspm)
case "$a" in
  *"L1 on"*) check PASS RMP "ASPM L1" "$a" ;;
  *firmware*) check SKIP RMP "ASPM L1" "nvgaspm=0 in boot-args: $a" ;;
  *"does not support L1"*) check SKIP RMP "ASPM L1" "hardware: $a (the RM leaves it off, as it must)" ;;
  *) check FAIL RMP "ASPM L1" "${a:-xnvg-aspm missing}" ;;
esac
if printf '%s' "$ba" | grep -q xnvgbar1; then check SKIP RMP "Política de BAR1 grande arranque/apagado" "xnvgbar1 in boot-args: the _CRS path is not used"
else
  l=$(earlyboot 'eventMessage CONTAINS "BAR1 placement" OR eventMessage CONTAINS "BAR1 placed" OR eventMessage CONTAINS[c] "bar1-auto" OR eventMessage CONTAINS[c] "_CRS"' | grep -v 'com.apple.log' | tail -3 | cut -c1-200); echo "$l" > "$R/rmp-bar1.txt"
  wc=$(prop "$rm" xnvg-pat-wc)
  if [ -n "$l" ] && ! printf '%s' "$l" | grep -qiE 'fail|refus|no window'; then check PASS RMP "Política de BAR1 grande arranque/apagado" "$(echo "$l" | tail -1 | cut -c40-180) pat-wc=$wc"
  else check FAIL RMP "Política de BAR1 grande arranque/apagado" "no bar1-auto line or it failed: $(echo "$l" | tail -1 | cut -c40-180)"; fi
fi
x=$(printf '%s\n' "$rm" | grep '"xnvg-xid"' | cut -c1-200); echo "$x" >> "$R/rmp-ioreg.txt"
xc=$(num "$x" count)
rc=$(lastboot 'eventMessage CONTAINS "NVRM: Xid"' | grep -ciE 'recover|reset|rc ')
if [ "${xc:-0}" = 0 ]; then check SKIP RMP "Reset y recuperación de fallos de canal" "0 Xid this boot: no channel fault to recover (not provoked)"
elif pgrep -x WindowServer >/dev/null; then check PASS RMP "Reset y recuperación de fallos de canal" "$xc Xid this boot, $rc recovery lines, WindowServer alive"
else check FAIL RMP "Reset y recuperación de fallos de canal" "$xc Xid and no WindowServer"; fi
s=$(tmo 30 "$(dirname "$0")/../nvg-smi" 2>&1); echo "$s" > "$R/rmp-smi.txt"
acc=$(ior NVGAccelerator); perf=$(printf '%s\n' "$acc" | grep '"nvga-perf"' | cut -c1-600); echo "$perf" >> "$R/rmp-smi.txt"
if printf '%s' "$perf" | grep -q '"temperature"="ok"' && printf '%s' "$perf" | grep -q '"vram"="ok"'; then
  # boost: utilization under a short offscreen load (MetalTest compute, if built), read twice
  M=${METALTEST:-$HOME/xnu-nvg-work/k1/metaltest-src}
  if [ "${NVG_TANDA_LARGA:-0}" = 1 ] && [ -x "$M/build/MetalTest" ]; then   # the load reading is only detail: long run
    ( cd "$M" && tmo 60 ./build/MetalTest --libs "$M/build" --tests-only --only math_precision > "$R/rmp-load.log" 2>&1 ) &
    sleep 3; u=$(tmo 10 "$(dirname "$0")/../nvg-smi" 2>&1 | grep -iE 'util|%' | head -3 | tr '\n' ' '); wait
    check PASS RMP "Telemetría, NVML y energía (DVFS/boost)" "temperature/vram ok; under load: $u"
  else check PASS RMP "Telemetría, NVML y energía (DVFS/boost)" "temperature/vram ok (load reading: long run with MetalTest)"; fi
else check FAIL RMP "Telemetría, NVML y energía (DVFS/boost)" "nvga-perf: $(printf '%s' "$perf" | cut -c1-160)"; fi
check SKIP RMP "Detach y apagado limpios" "needs a shutdown: Isaac's list (sudo spindump -notarget 10 if it hangs)"
