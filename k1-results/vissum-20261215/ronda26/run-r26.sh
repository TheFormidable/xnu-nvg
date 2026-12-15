#!/bin/bash
# ronda 26: compila air2nvvm + bundle + sondas en build/r26, aparta la cache NVGMetal, ejecuta 40-air y 46-mtl-rechazos
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda26; O=$X/build/r26
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $X; mkdir -p $AP
echo "inicio $(date '+%F %T') commit $(git rev-parse HEAD)" > $R/estado.txt
restaurar() {
  [ -d $CA/pipelines ] && mv $CA/pipelines $R/cache-generada-pipelines
  [ -f $CA/s3keys.bin ] && mkdir -p $R/cache-generada && mv $CA/s3keys.bin $R/cache-generada/
  [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> $R/estado.txt
  [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> $R/estado.txt
}
trap restaurar EXIT
mv $CA/pipelines $AP/ && echo "apartado pipelines" >> $R/estado.txt
mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
for p in render compute textures caps icb args rt; do [ -x $O/nvgmetal_$p ] || echo "falta nvgmetal_$p" >> $R/estado.txt; done
export NVG_TANDA_PROBES=$O
perl -e 'alarm 300; exec @ARGV' tools/tanda/40-air.sh $R/40 > $R/40-air.out 2>&1; echo "40-air rc=$?" >> $R/estado.txt
perl -e 'alarm 300; exec @ARGV' tools/tanda/46-mtl-rechazos.sh $R/46 > $R/46-mtl-rechazos.out 2>&1; echo "46 rc=$?" >> $R/estado.txt
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer)" >> $R/estado.txt
