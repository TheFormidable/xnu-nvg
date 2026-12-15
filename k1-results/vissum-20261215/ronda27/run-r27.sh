#!/bin/bash
# ronda 27: nvgmetal_render (build/r26, bundle de build/r26) con NVG_MESH=1 y volcado S3, cache NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda27; O=$X/build/r26
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $R; mkdir -p $AP s3dump cache-generada
restaurar() {
  [ -d $CA/pipelines ] && mv $CA/pipelines cache-generada/pipelines
  [ -f $CA/s3keys.bin ] && mv $CA/s3keys.bin cache-generada/
  [ -d $AP/pipelines ] && mv $AP/pipelines $CA/ && echo "restaurado pipelines" >> estado.txt
  [ -f $AP/s3keys.bin ] && mv $AP/s3keys.bin $CA/ && echo "restaurado s3keys.bin" >> estado.txt
}
trap restaurar EXIT
echo "inicio $(date '+%F %T') ws $(pgrep -x WindowServer)" > estado.txt
mv $CA/pipelines $AP/ && echo "apartado pipelines" >> estado.txt
mv $CA/s3keys.bin $AP/ && echo "apartado s3keys.bin" >> estado.txt
export NVG_MESH=1 NVG_S3_DUMP_ALL=$R/s3dump
perl -e 'alarm 90; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err
echo "render rc=$?" >> estado.txt
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer) s3dump $(ls s3dump | wc -l)" >> estado.txt
