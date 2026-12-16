#!/bin/bash
# ronda 57: shaders de las apps instaladas por la ruta de NVGMetal (tools/apps_shaders.sh, CPU sin GPU), con cerrojo
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda57; L=$HOME/xnu-nvg-work/.gpu-lock; O=$HOME/xnu-nvg-work/apps-shaders-r57
cd $X; echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD)" > $R/estado.txt
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $R/estado.txt' EXIT
echo "hilo Quitar rechazos: ronda57 shaders de apps (CPU)" > $L/owner; echo "cerrojo tomado $(date +%T)" >> $R/estado.txt
perl -e 'alarm 5400; exec @ARGV' bash $X/tools/apps_shaders.sh $O >> $R/estado.txt 2>&1; echo "apps rc=$?" >> $R/estado.txt
for f in metallibs.json RESUMEN.md functions.tsv causes.tsv metallibs.log; do cp $O/$f $R/ 2>/dev/null; done
tail -3 $O/ws.log > $R/ws-tail.txt 2>/dev/null
