#!/bin/bash
set -u
D=$1; L=~/xnu-nvg-work/.gpu-lock; t0=$(date +%s)
until mkdir $L 2>/dev/null; do [ $(( $(date +%s)-t0 )) -gt 1800 ] && { echo "sin cerrojo tras 30 min: $(cat $L/owner 2>/dev/null)"; exit 3; }; echo "esperando cerrojo: $(cat $L/owner 2>/dev/null)"; sleep 60; done
echo "Superar el Metal: M31/E1 $(date +%T)" > $L/owner; trap 'rm -rf $L' EXIT
S=$(date '+%Y-%m-%d %H:%M:%S'); echo "inicio $S WS $(pgrep -x WindowServer)" >> $D/meta.txt
[ "${2:-}" = solo-e1 ] || ./bin/bench_eventos 500 > $D/m31-bench_eventos.txt 2>&1
sleep 5
./bin/nvg-gpu -l 1 > $D/e1-nvg-gpu.txt 2>&1 & P=$!
sleep 10; date +%T > $D/e1-carga-inicio.txt
./bin/glbench 4000 ${3:-1500} > $D/e1-glbench.txt 2>&1; date +%T > $D/e1-carga-fin.txt
sleep 35; kill $P 2>/dev/null; wait $P 2>/dev/null
log show --start "$S" --style compact --predicate 'eventMessage CONTAINS "Xid" OR process == "ReportCrash"' 2>/dev/null | grep -v -e '^Timestamp' -e ' log\['  > $D/xid-log.txt
echo "fin $(date +%T) WS $(pgrep -x WindowServer) Xid $(grep -c "Xid "  $D/xid-log.txt)" >>> $D/meta.txt
