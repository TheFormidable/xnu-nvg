#!/bin/bash
# ronda 58: escrituras texturecube (aabc9cd8). 1) compila sin cerrojo; 2) nvgmetal_compute con cerrojo y caché NVGMetal apartada; 3) ws_pipelines (CPU) sobre los 3 metallibs de generateCubeMipmaps
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda58; O=$X/build/r58; L=$HOME/xnu-nvg-work/.gpu-lock
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada; S=$HOME/xnu-nvg-work/apps-shaders-r58
cd $X; mkdir -p $AP $R/cache-generada
echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_compute ] && [ -f $O/nvgmetal_compute.metallib ] || { echo "FALTA nvgmetal_compute" >> $R/estado.txt; exit 3; }
T0=$(date '+%F %T')
(
  until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
  echo "Quitar rechazos ronda58 cube-write" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
  restaurar() {
    [ -d $CA/pipelines ] && mv $CA/pipelines $R/cache-generada/pipelines
    [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin $R/cache-generada/
    [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> $R/estado.txt
    [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> $R/estado.txt
    rm -rf $L && echo "cerrojo soltado $(date '+%T')" >> $R/estado.txt
  }
  trap restaurar EXIT
  mv $CA/pipelines $AP/ && echo "apartado pipelines" >> $R/estado.txt
  mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> $R/estado.txt
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_compute $O/NVGMetal.bundle $O/nvgmetal_compute.metallib > $R/compute.out 2> $R/compute.err; echo "compute rc=$?" >> $R/estado.txt
)
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $R/xid.txt 2>&1
rm -rf $S; mkdir -p $S/ml
for h in 1068de3f 36702d27 e507ca8b; do ln -s $HOME/xnu-nvg-work/apps-shaders-r57/ml/$h*.metallib $S/ml/; done
bash metal/shader/ws_pipelines_build.sh $S/wsp > $R/wsp-build.log 2>&1; echo "wsp build rc=$?" >> $R/estado.txt
WS_PIPELINES_ALL=1 perl -e 'alarm 1200; exec @ARGV' python3 metal/shader/ws_pipelines.py $S/wsp/ws_pipelines $X/build/libnvg_vulkan.dylib $S/ml $S/ws 4 > $S/ws.log 2>&1; echo "ws_pipelines rc=$?" >> $R/estado.txt
for f in RESUMEN.md functions.tsv causes.tsv; do cp $S/ws/$f $R/ 2>/dev/null || cp $S/$f $R/ 2>/dev/null; done
tail -40 $S/ws.log > $R/ws-tail.txt
rmdir $AP 2>/dev/null
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer)" >> $R/estado.txt
