#!/bin/bash
# S10: s10val con cerrojo de GPU, alarm 120 s; si hay FAIL, repite con NVG_SHADER_DUMP.
set -u
WT=$HOME/xnu-nvg-work/wt-metal13; B=$HOME/xnu-nvg-work/medicion/bin
D=$(date +%Y%m%d-%H%M); O=$WT/k1-results/s10val-$D; mkdir -p "$O"
MS=$WT/research/nvvm_graphics/air2nvvm/fixtures/audit-src/audit3.metal; BU=/Library/GPUBundles/NVGMetal.bundle
LK=$HOME/xnu-nvg-work/.gpu-lock; t=0
until mkdir "$LK" 2>/dev/null; do
  [ $t -ge 1800 ] && { echo "cerrojo ocupado 30 min: $(cat "$LK/owner" 2>/dev/null)"; exit 2; }
  echo "cerrojo ocupado por: $(cat "$LK/owner" 2>/dev/null)"; sleep 60; t=$((t+60)); done
echo "Superar el Metal: S10" > "$LK/owner"; echo $$ > "$LK/pid"
trap 'rm -rf "$LK"' EXIT
pgrep -x WindowServer > "$O/ws_pid_antes.txt"
perl -e 'alarm 120; exec @ARGV' "$B/s10val" "$BU" "$MS" > "$O/s10val.txt" 2>&1; echo "rc=$?" >> "$O/s10val.txt"
if grep -q FAIL "$O/s10val.txt"; then
  mkdir -p "$O/dump"
  NVG_SHADER_DUMP="$O/dump" perl -e 'alarm 120; exec @ARGV' "$B/s10val" "$BU" "$MS" > "$O/s10val-dump.txt" 2>&1; echo "rc=$?" >> "$O/s10val-dump.txt"
fi
pgrep -x WindowServer > "$O/ws_pid_despues.txt"
log show --last 10m --style compact 2>/dev/null | grep -i xid > "$O/xid.txt"
echo "xid lineas: $(wc -l < "$O/xid.txt")  WS antes $(cat "$O/ws_pid_antes.txt") despues $(cat "$O/ws_pid_despues.txt")" > "$O/resumen.txt"
(cd "$O" && find . -type f ! -name SHA256SUMS | sort | xargs shasum -a 256 > SHA256SUMS)
echo "OUT=$O"
