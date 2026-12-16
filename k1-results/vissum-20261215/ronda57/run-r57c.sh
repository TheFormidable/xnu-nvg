#!/bin/bash
# ronda 57 intento 3: solo ws_pipelines sobre la extracción ya hecha (CPU), con cerrojo
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda57; L=$HOME/xnu-nvg-work/.gpu-lock; O=$HOME/xnu-nvg-work/apps-shaders-r57
cd $X; echo "intento3 inicio $(date '+%F %T') commit $(git rev-parse --short HEAD)" >> $R/estado.txt
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $R/estado.txt' EXIT
echo "Quitar rechazos ronda57c CPU" > $L/owner; echo "cerrojo tomado $(date +%T)" >> $R/estado.txt
WS_PIPELINES_ALL=1 perl -e 'alarm 5400; exec @ARGV' python3 metal/shader/ws_pipelines.py $O/wsp/ws_pipelines $X/build/libnvg_vulkan.dylib $O/ml $O/ws 4 > $O/ws.log 2>&1; echo "ws_pipelines rc=$?" >> $R/estado.txt
for f in RESUMEN.md functions.tsv causes.tsv; do cp $O/ws/$f $R/ 2>/dev/null || cp $O/$f $R/ 2>/dev/null; done
tail -40 $O/ws.log > $R/ws-tail.txt
echo "intento3 fin $(date +%T)" >> $R/estado.txt
