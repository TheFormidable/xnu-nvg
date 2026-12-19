#!/bin/bash
# 60 s en reposo: nvg-gpu -l 1 + flips de NVGA + log de pstate + props.
O=$HOME/xnu-nvg-work/medicion/reposo-$(date +%Y%m%d-%H%M); mkdir -p "$O"; B=$HOME/xnu-nvg-work/medicion/bin
flips() { ioreg -rc NVGAccelerator -l -w0 2>/dev/null | grep -o '"nvga-present" = {[^}]*}' | grep -o '"flips"=[0-9]*' | head -1 | cut -d= -f2; }
f0=$(flips); t0=$(date +%s)
perl -e 'alarm 60; exec @ARGV' "$B/nvg-gpu" -l 1 > "$O/l1.txt" 2>/dev/null
f1=$(flips); t1=$(date +%s)
echo "flips $f0 -> $f1 en $((t1-t0)) s: $(( (f1-f0)/(t1-t0) )) /s" > "$O/flips.txt"
"$B/nvg-gpu" 2>/dev/null > "$O/procesos.txt"
log show --last 2m --predicate 'eventMessage CONTAINS "PERF_BOOST" OR eventMessage CONTAINS "0x20802096" OR eventMessage CONTAINS "pstate" OR eventMessage CONTAINS "PSTATE"' 2>/dev/null | tail -30 > "$O/log.txt"
sysctl -n kern.bootargs > "$O/bootargs.txt"
ioreg -rc XnuNvgRM -l -w0 | grep -iE 'perf|pstate|boost|clock' > "$O/ioreg-rm.txt"
ioreg -rc NVGAccelerator -l -w0 | grep -iE 'perf|pstate|boost|clock' | cut -c1-400 > "$O/ioreg-nvga.txt"
echo "$O"
