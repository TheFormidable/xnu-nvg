#!/bin/bash
# ronda 69 (fc-defined: is_function_constant_defined dentro del kernel, MPS de mediaanalysisd): air2nvvm + bundle en build/r69;
# con cerrojo: nvgmetal_compute y nvgmetal_render (NVG_MESH=1); caché NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda69; O=$X/build/r69
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada; L=$HOME/xnu-nvg-work/.gpu-lock
cd $X; mkdir -p $AP
echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_render ] && [ -x $O/nvgmetal_compute ] || { echo "FALTAN sondas en build/r69" >> $R/estado.txt; exit 3; }
T0=$(date '+%F %T')
(
  until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
  echo "Quitar rechazos ronda69 fc-defined" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
  restaurar() {
    rm -rf $CA/pipelines $CA/s3keys.bin
    [ -d $AP/pipelines ] && mv $AP/pipelines $CA/
    [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/
    rm -rf $L && echo "cerrojo soltado $(date '+%T')" >> $R/estado.txt
  }
  trap restaurar EXIT
  [ -d $CA/pipelines ] && mv $CA/pipelines $AP/
  [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin $AP/
  cd $R
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_compute $O/NVGMetal.bundle $O/nvgmetal_compute.metallib > compute.out 2> compute.err; echo "compute rc=$?" >> estado.txt
  sleep 3
  export NVG_MESH=1
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err; echo "render rc=$?" >> estado.txt
)
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $R/xid.txt 2>&1
rmdir $AP 2>/dev/null
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer)" >> $R/estado.txt
