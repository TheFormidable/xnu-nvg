#!/bin/bash
# tools/tanda/10-rmp.sh OUT: NVG-RMP rows with no GPU note yet (tools/paridad_pct.py). Reads only: ioreg, sysctl, this boot's log.
# No sudo, no windows, < 1 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
ck() { echo "CHECK $1 RMP $2 — $3"; }
BA=$(sysctl -n kern.bootargs)
RM=$(lim 20 ioreg -rxw0 -c XnuNvgRM -d1 2>/dev/null); echo "$RM" > "$O/rmp-ioreg.txt"
LOG=$(lim 60 log show --last boot --style compact --predicate 'eventMessage CONTAINS "XnuNvgRM" OR eventMessage CONTAINS "NVRM"' 2>/dev/null)
echo "$LOG" | tail -400 > "$O/rmp-log.txt"
prop() { printf '%s\n' "$RM" | sed -n "s/.*\"$1\" = \"\([^\"]*\)\".*/\1/p" | head -1; }

# PCIe / ReBAR: trained link no narrower than the card's, and BAR1 covering the whole VRAM (resizable BAR)
pcie=$(prop xnvg-pcie); narrow=$(printf '%s\n' "$RM" | sed -n 's/.*"xnvg-pcie-narrow" = \([0-9]*\).*/\1/p' | head -1)
bar1=$(lim 20 ioreg -a -r -c IOPCIDevice -d2 2>/dev/null | python3 -c '
import plistlib, sys
for e in plistlib.loads(sys.stdin.buffer.read()):
    if any(c.get("IOObjectClass") == "XnuNvgRM" for c in e.get("IORegistryEntryChildren", [])):
        m = e.get("IODeviceMemory", [])
        print(" ".join(str(sum(r.get("length", 0) for r in (x if isinstance(x, list) else [x]))) for x in m), "vram", e.get("VRAM,totalMB", ""))
' 2>/dev/null)
echo "BARs (bytes): $bar1" > "$O/rmp-bars.txt"
bar1=$(printf '%s\n' "$bar1" | awk '{print $2}')
vram=$(sed -n 's/.* vram \([0-9]*\).*/\1/p' "$O/rmp-bars.txt")
if [ -z "$pcie" ]; then ck FAIL "Enlace PCIe / ReBAR (xnvg-pcie)" "xnvg-pcie ausente"
elif [ "${narrow:-1}" != 0 ]; then ck FAIL "Enlace PCIe / ReBAR (xnvg-pcie)" "enlace por debajo de la tarjeta: $pcie"
elif [ -n "$bar1" ] && [ -n "$vram" ] && [ $((bar1 >> 20)) -lt "$vram" ]; then
  ck FAIL "Enlace PCIe / ReBAR (xnvg-pcie)" "$pcie; BAR1 $((bar1 >> 20)) MiB < VRAM $vram MiB (sin ReBAR)"
else ck PASS "Enlace PCIe / ReBAR (xnvg-pcie)" "$pcie; BAR1 $( [ -n "$bar1" ] && echo $((bar1 >> 20)) || echo ?) MiB VRAM ${vram:-?} MiB"; fi

# ASPM L1: only asked for with nvgaspm=1
aspm=$(prop xnvg-aspm)
case "$BA" in
  *nvgaspm=1*) case "$aspm" in "L1 on"*) ck PASS "ASPM L1" "$aspm";; *) ck FAIL "ASPM L1" "nvgaspm=1 y xnvg-aspm = '${aspm:-ausente}'";; esac;;
  *) ck SKIP "ASPM L1" "apagado en este arranque (nvgaspm=1 lo pide); xnvg-aspm = '${aspm:-ausente}'";;
esac

# Channel reset: never provoked on Isaac's desktop. A real one in this boot (robust channel recovery) is reported.
rc=$(printf '%s\n' "$LOG" | grep -ciE 'robust channel|RC recovery|channel.*reset')
if [ "$rc" -gt 0 ]; then
  ws=$(pgrep -x WindowServer >/dev/null && echo vivo || echo caído)
  ck "$( [ "$ws" = vivo ] && echo PASS || echo FAIL )" "Reset y recuperación de fallos de canal" "$rc recuperaciones de canal en este arranque, WindowServer $ws"
else ck SKIP "Reset y recuperación de fallos de canal" "no se provoca en el escritorio; ninguna en este arranque"; fi

# BAR1 window from _CRS (no xnvgbar1)
case "$BA" in
  *xnvgbar1=*) ck SKIP "Política de BAR1 grande arranque/apagado" "xnvgbar1 en boot-args: manda él";;
  *) auto=$(printf '%s\n' "$LOG" | grep -oE 'crumb [0-9]+ bar1-auto -?[0-9]+' | tail -1)
     if [ -n "$auto" ] && [ "${auto##* }" != 0 ]; then ck PASS "Política de BAR1 grande arranque/apagado" "sin xnvgbar1: $auto"
     elif [ -n "$auto" ]; then ck FAIL "Política de BAR1 grande arranque/apagado" "sin xnvgbar1 y bar1-auto = 0"
     else ck SKIP "Política de BAR1 grande arranque/apagado" "el log del arranque ya no tiene la miga bar1-auto"; fi;;
esac

# NVML / DVFS / boost: temperature and utilisation published; clocks are not (nvg-smi shows -)
X=$(cd "$(dirname "$0")/../.." && pwd)
lim 20 "$X/tools/nvg-smi" > "$O/nvg-smi.txt" 2>&1
ps=$(lim 20 ioreg -rxw0 -c NVGAccelerator -d1 2>/dev/null | grep '"PerformanceStatistics"' | head -1)
t=$(printf '%s\n' "$ps" | sed -n 's/.*"Temperature(C)"=\([0-9]*\).*/\1/p')
if [ -n "$t" ] && [ "$t" -gt 0 ] && [ "$t" -lt 110 ]; then ck PASS "Telemetría, NVML y energía (DVFS/boost)" "temperatura $t C y uso publicados; relojes/boost no se publican aún"
else ck FAIL "Telemetría, NVML y energía (DVFS/boost)" "sin temperatura en PerformanceStatistics"; fi
