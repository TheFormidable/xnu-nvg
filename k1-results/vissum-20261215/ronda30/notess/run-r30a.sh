#!/bin/bash
# ronda 30 A: build/r29 sin recompilar, NVG_TESSELLATION=0; nvgmetal_render con NVG_MESH=1 y volcado S3, cache NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda30/notess; O=$X/build/r29
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $X; mkdir -p $AP $R/s3dump $R/cache-generada
echo "inicio $(date '+%F %T') commit $(git rev-parse HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
restaurar() {
  [ -d $CA/pipelines ] && mv $CA/pipelines $R/cache-generada/pipelines
  [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin $R/cache-generada/
  [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> $R/estado.txt
  [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> $R/estado.txt
}
trap restaurar EXIT
mv $CA/pipelines $AP/ && echo "apartado pipelines" >> $R/estado.txt
mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> $R/estado.txt
cd $R
export NVG_MESH=1 NVG_TESSELLATION=0 NVG_S3_DUMP_ALL=$R/s3dump
perl -e 'alarm 90; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err
echo "render rc=$?" >> estado.txt
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer) s3dump $(ls s3dump | wc -l)" >> estado.txt
