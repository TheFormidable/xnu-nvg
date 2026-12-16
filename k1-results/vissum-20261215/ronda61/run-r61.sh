#!/bin/bash
# ronda 59 (CPU): air2nvvm + ws_pipelines recompilados y ws_pipelines sobre los 731 metallibs de apps de la ronda 57, con cerrojo
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda61; L=$HOME/xnu-nvg-work/.gpu-lock; S=$HOME/xnu-nvg-work/apps-shaders-r61
cd $X; echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
rm -rf $S; mkdir -p $S
bash metal/shader/ws_pipelines_build.sh $S/wsp > $R/wsp-build.log 2>&1; echo "wsp build rc=$?" >> $R/estado.txt
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $R/estado.txt' EXIT
echo "Quitar rechazos ronda61 CPU" > $L/owner; echo "cerrojo tomado $(date +%T)" >> $R/estado.txt
WS_PIPELINES_ALL=1 perl -e 'alarm 5400; exec @ARGV' python3 metal/shader/ws_pipelines.py $S/wsp/ws_pipelines $X/build/libnvg_vulkan.dylib $HOME/xnu-nvg-work/apps-shaders-r57/ml $S/ws 4 > $S/ws.log 2>&1; echo "ws_pipelines rc=$?" >> $R/estado.txt
for f in RESUMEN.md functions.tsv causes.tsv; do cp $S/ws/$f $R/ 2>/dev/null || cp $S/$f $R/ 2>/dev/null; done
tail -40 $S/ws.log > $R/ws-tail.txt
echo "fin $(date '+%F %T')" >> $R/estado.txt
