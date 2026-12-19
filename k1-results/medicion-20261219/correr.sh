#!/bin/bash
# Corre la tanda de medición con cerrojo de GPU y alarm de 300 s por herramienta.
set -u
B=$HOME/xnu-nvg-work/medicion/bin; O=$HOME/xnu-nvg-work/medicion/out-$(date +%Y%m%d-%H%M); mkdir -p "$O"
LK=$HOME/xnu-nvg-work/.gpu-lock; t=0
until mkdir "$LK" 2>/dev/null; do
  [ $t -ge 1200 ] && { echo "cerrojo ocupado 20 min: $(cat "$LK/owner" 2>/dev/null)"; exit 2; }
  echo "cerrojo ocupado por: $(cat "$LK/owner" 2>/dev/null)"; sleep 60; t=$((t+60)); done
echo "Superar el Metal: medicion" > "$LK/owner"; echo $$ > "$LK/pid"
trap 'rm -rf "$LK"' EXIT
pgrep -x WindowServer > "$O/ws_pid_antes.txt"
r() { local n=$1; shift; echo "== $n: $*"; ( perl -e 'alarm 300; exec @ARGV' "$@" ) > "$O/$n.txt" 2>&1; echo "rc=$?" >> "$O/$n.txt"; tail -3 "$O/$n.txt"; }
cd "$B"
r nvg-gpu ./nvg-gpu
r nvg-gpu-json ./nvg-gpu -j
r bench_pipelines ./bench_pipelines 32 16
r bench_eventos ./bench_eventos 2000
NVG_DONE_SPIN_US=0 r bench_eventos_spin0 ./bench_eventos 2000
r bench_vt ./bench_vt
r glbench ./glbench 4000 300
pgrep -x WindowServer > "$O/ws_pid_despues.txt"
log show --last 15m --style compact 2>/dev/null | grep -i xid > "$O/xid.txt"; echo "xid lineas: $(wc -l < "$O/xid.txt")"
echo "WS antes $(cat "$O/ws_pid_antes.txt") despues $(cat "$O/ws_pid_despues.txt")"
echo "OUT=$O"
