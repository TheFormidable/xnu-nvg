#!/bin/bash
# ronda 62 (M11 object en ICB + texturas en object, 1128e638): air2nvvm + bundle en build/r62; con cerrojo: variantes object, nvgmetal_render (NVG_MESH=1), nvgmetal_compute, nvgmetal_icb; caché NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda62; O=$X/build/r62; S=$HOME/xnu-nvg-work/apps-shaders-r62
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada; L=$HOME/xnu-nvg-work/.gpu-lock
cd $X; mkdir -p $AP $R/s3dump $R/cache-generada
echo "inicio $(date '+%F %T') commit $(git rev-parse --short HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_object ] && [ -x $O/nvgmetal_render ] && [ -x $O/nvgmetal_compute ] || { echo "FALTAN sondas en build/r62" >> $R/estado.txt; exit 3; }
T0=$(date '+%F %T')
(
  until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
  echo "Quitar rechazos ronda62 object-icb/tex" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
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
  cd $R
  export NVG_MESH=1
  perl -e 'alarm 300; exec @ARGV' sh $X/metal/frontal/tools/run_object_variants.sh $O $O/NVGMetal.bundle $R/variantes > variantes.txt 2>&1; echo "variantes rc=$?" >> estado.txt
  sleep 3
  NVG_S3_DUMP_ALL=$R/s3dump perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err; echo "render rc=$?" >> estado.txt
  unset NVG_MESH; sleep 3
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_compute $O/NVGMetal.bundle $O/nvgmetal_compute.metallib > compute.out 2> compute.err; echo "compute rc=$?" >> estado.txt
  sleep 3
  perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_icb $O/NVGMetal.bundle $O/nvgmetal_icb.metallib > icb.out 2> icb.err; echo "icb rc=$?" >> estado.txt
)
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $R/xid.txt 2>&1
echo "fin GPU $(date '+%T') ws $(pgrep -x WindowServer) s3dump $(ls $R/s3dump | wc -l)" >> $R/estado.txt
rmdir $AP 2>/dev/null
echo "fin $(date '+%F %T')" >> $R/estado.txt
