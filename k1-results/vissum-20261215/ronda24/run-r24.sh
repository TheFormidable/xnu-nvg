#!/bin/zsh
R=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda24
B=$HOME/xnu-nvg-work/wt-diario/build/siguiente/nvgmetal-build
BUN=/Library/GPUBundles/NVGMetal.bundle
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal
cd $R
WS() { echo "$(pgrep -x WindowServer) $(ps -o lstart= -p $(pgrep -x WindowServer))"; }
T0=$(date '+%Y-%m-%d %H:%M:%S')
{ echo "inicio: $T0"; echo "windowserver before: $(WS)"; } > estado.txt
mkdir -p s3dump cache-generada-r24
mv $CA/pipelines/nvgmetal_render cache-apartada/ && echo "apartado pipelines/nvgmetal_render" >> estado.txt
mv $CA/s3keys.bin cache-apartada/ && echo "apartado s3keys.bin" >> estado.txt
touch marcador; sleep 1
( export NVG_S3_DUMP_REFUSED=$R/s3dump NVG_S3_DUMP_ALL=$R/s3dump
  $B/nvgmetal_render $BUN $B/nvgmetal_render.metallib > render.out 2> render.err & RP=$!
  for i in {1..90}; do kill -0 $RP 2>/dev/null || break; sleep 1; done
  kill -0 $RP 2>/dev/null && { echo "render timeout 90s, kill" >> estado.txt; kill -9 $RP; }
  wait $RP; echo "render rc=$?" >> estado.txt )
T1=$(date '+%Y-%m-%d %H:%M:%S')
find $CA $(getconf DARWIN_USER_CACHE_DIR) $(getconf DARWIN_USER_TEMP_DIR) -newer marcador 2>/dev/null | grep -i "nvg\|render" > cache-nueva.txt
# restaurar: la nueva del run se guarda aparte, la original vuelve a su sitio
[ -d $CA/pipelines/nvgmetal_render ] && mv $CA/pipelines/nvgmetal_render cache-generada-r24
mv cache-apartada/nvgmetal_render $CA/pipelines/ && echo "restaurado pipelines/nvgmetal_render" >> estado.txt
[ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin cache-generada-r24/s3keys.bin && echo "s3keys.bin del run guardado" >> estado.txt
mv cache-apartada/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> estado.txt
grep -n "rog\|amplif" render.err > rog-amplif.txt
/usr/bin/log show --start "$T0" --end "$T1" --style compact --predicate 'process == "nvgmetal_render"' > nvgmetal-log.txt 2>&1
/usr/bin/log show --start "$T0" --end "$T1" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > xid.txt 2>&1
{ echo "fin: $T1"; echo "xid gpu lineas: $(grep -ci xid xid.txt)"; echo "windowserver after: $(WS)"; echo "s3dump: $(ls s3dump | wc -l) ficheros"; } >> estado.txt
