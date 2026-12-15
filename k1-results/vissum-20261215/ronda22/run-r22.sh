#!/bin/zsh
# Ronda 22: diagnóstico offscreen (sin sudo/instalación)
R=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda22
B=$HOME/xnu-nvg-work/wt-diario/build/siguiente/nvgmetal-build
BUN=/Library/GPUBundles/NVGMetal.bundle
cd $R
T0=$(date '+%Y-%m-%d %H:%M:%S')
{ echo "inicio: $T0"; echo "windowserver before: $(pgrep -x WindowServer) $(ps -o lstart= -p $(pgrep -x WindowServer))"; } > estado.txt
# 1) textures ws-size
$B/nvgmetal_textures $BUN $B/nvgmetal_textures.metallib --only ws-size > textures.out 2> textures.err &
P=$!; sleep 40
if kill -0 $P 2>/dev/null; then echo "textures vivo a 40s (pid $P): sample+kill" >> estado.txt; sample $P 5 -file $R/textures-sample.txt >/dev/null 2>&1; kill -9 $P; fi
wait $P; echo "textures rc=$?" >> estado.txt
# 2) render con volcado s3
( export NVG_S3_DUMP_REFUSED=$R/s3dump NVG_S3_DUMP_ALL=1
  $B/nvgmetal_render $BUN $B/nvgmetal_render.metallib > render.out 2> render.err & RP=$!
  for i in {1..90}; do kill -0 $RP 2>/dev/null || break; sleep 1; done
  kill -0 $RP 2>/dev/null && { echo "render timeout 90s, kill" >> estado.txt; kill -9 $RP; }
  wait $RP; echo "render rc=$?" >> estado.txt )
T1=$(date '+%Y-%m-%d %H:%M:%S')
/usr/bin/log show --start "$T0" --end "$T1" --style compact --predicate 'process == "nvgmetal_render" OR process == "nvgmetal_textures"' > nvgmetal-log.txt 2>&1
X=$(/usr/bin/log show --start "$T0" --end "$T1" --style compact --predicate 'eventMessage CONTAINS[c] "Xid"' 2>/dev/null | grep -ci xid)
{ echo "fin: $T1"; echo "xid lineas en ventana: $X"; echo "windowserver after: $(pgrep -x WindowServer) $(ps -o lstart= -p $(pgrep -x WindowServer))"; echo "s3dump: $(ls s3dump | wc -l) ficheros"; } >> estado.txt
