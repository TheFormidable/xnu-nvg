#!/bin/bash
# ronda 66: bundle en build/r68; con cerrojo, nvgmetal_compute con NVG_REFUSED_DIR=refused-r68 (vacío); caché NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda68; O=$X/build/r68; L=$HOME/xnu-nvg-work/.gpu-lock
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $X; mkdir -p $AP
echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_compute ] || { echo "FALTA nvgmetal_compute" >> $R/estado.txt; exit 3; }
rm -rf $HOME/xnu-nvg-work/refused-r68; mkdir -p $HOME/xnu-nvg-work/refused-r68
T0=$(date '+%F %T')
(
  until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
  echo "Quitar rechazos ronda68" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
  restaurar() {
    rm -rf $CA/pipelines $CA/s3keys.bin
    [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> $R/estado.txt
    [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> $R/estado.txt
    rm -rf $L && echo "cerrojo soltado $(date '+%T')" >> $R/estado.txt
  }
  trap restaurar EXIT
  [ -d $CA/pipelines ] && mv $CA/pipelines $AP/ && echo "apartado pipelines" >> $R/estado.txt
  [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> $R/estado.txt
  export NVG_REFUSED_DIR=$HOME/xnu-nvg-work/refused-r68
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_compute $O/NVGMetal.bundle $O/nvgmetal_compute.metallib > $R/compute.out 2> $R/compute.err; echo "compute rc=$?" >> $R/estado.txt
)
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $R/xid.txt 2>&1
rmdir $AP 2>/dev/null
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer)" >> $R/estado.txt
