#!/bin/bash
# ronda 65: captura de etapas rechazadas (NVG_REFUSED_DIR) con nvgmetal_render (NVG_MESH=1) y nvgmetal_compute; caché NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda65; O=$X/build/r65; L=$HOME/xnu-nvg-work/.gpu-lock
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $X; mkdir -p $AP
echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_render ] && [ -x $O/nvgmetal_compute ] || { echo "FALTAN sondas en build/r65" >> $R/estado.txt; exit 3; }
rm -rf $HOME/xnu-nvg-work/refused-r65
T0=$(date '+%F %T')
(
  until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
  echo "Quitar rechazos ronda65" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
  restaurar() {
    rm -rf $CA/pipelines $CA/s3keys.bin
    [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> $R/estado.txt
    [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> $R/estado.txt
    rm -rf $L && echo "cerrojo soltado $(date '+%T')" >> $R/estado.txt
  }
  trap restaurar EXIT
  [ -d $CA/pipelines ] && mv $CA/pipelines $AP/ && echo "apartado pipelines" >> $R/estado.txt
  [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> $R/estado.txt
  cd $R
  export NVG_REFUSED_DIR=$HOME/xnu-nvg-work/refused-r65
  export NVG_MESH=1
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err; echo "render rc=$?" >> estado.txt
  sleep 3
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_compute $O/NVGMetal.bundle $O/nvgmetal_compute.metallib > compute.out 2> compute.err; echo "compute rc=$?" >> estado.txt
)
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $R/xid.txt 2>&1
rmdir $AP 2>/dev/null
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer)" >> $R/estado.txt
