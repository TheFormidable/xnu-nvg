#!/bin/bash
# ronda 56 (con cerrojo GPU: memoria threadgroup del object en ISBE + funciones enlazadas en mesh 6fb025de; luego oráculo otasksh2/3): air2nvvm + bundle + sondas en build/r56; nvgmetal_render con NVG_MESH=1 y volcado S3, cache NVGMetal apartada
X=$HOME/xnu-nvg-work/wt-vissum; R=$X/k1-results/vissum-20261215/ronda56; O=$X/build/r56
CA=$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal; AP=$R/cache-apartada
cd $X; mkdir -p $AP $R/s3dump $R/cache-generada
( cd $HOME/xnu-nvg-work/wt-pb41sto && git fetch -q origin claude/nvga-24H241 && git checkout -q FETCH_HEAD -- research/nvvm_graphics/pb metal/core native/inproc research/nvvm_graphics/interpose ) || echo "pb41sto sin actualizar" >> $R/estado.txt
echo "inicio $(date '+%F %T') commit $(git rev-parse HEAD) ws $(pgrep -x WindowServer)" > $R/estado.txt
perl -e 'alarm 1500; exec @ARGV' research/nvvm_graphics/air2nvvm/build_macos.sh > $R/a2n-build.log 2>&1; echo "a2n rc=$?" >> $R/estado.txt
perl -e 'alarm 900; exec @ARGV' metal/frontal/build_macos.sh $O > $R/bundle-build.log 2>&1; echo "bundle rc=$?" >> $R/estado.txt
[ -x $O/nvgmetal_object ] && [ -f $O/nvgmetal_object.metallib ] && [ -f $O/NVGMetal.bundle/Contents/Resources/graphics-layout-tess/object.txt ] && echo "object.txt presente" >> $R/estado.txt || { echo "FALTA nvgmetal_object o object.txt" >> $R/estado.txt; exit 3; }
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $R/estado.txt; sleep 30; done
echo "Quitar rechazos – ronda56 render + oráculo otasksh" > $L/owner; echo "cerrojo tomado $(date '+%T')" >> $R/estado.txt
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
T0=$(date '+%F %T')
perl -e 'alarm 300; exec @ARGV' sh $X/metal/frontal/tools/run_object_variants.sh $O $O/NVGMetal.bundle $R/variantes > variantes.txt 2>&1; echo "variantes rc=$?" >> estado.txt
sleep 3
NVG_S3_DUMP_ALL=$R/s3dump perl -e 'alarm 120; exec @ARGV' $O/nvgmetal_render $O/NVGMetal.bundle $O/nvgmetal_render.metallib > render.out 2> render.err; echo "render rc=$?" >> estado.txt
/usr/bin/log show --start "$T0" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > xid.txt 2>&1
echo "fin $(date '+%F %T') ws $(pgrep -x WindowServer) s3dump $(ls s3dump | wc -l)" >> estado.txt
unset NVG_MESH
( cd $HOME/xnu-nvg-work/wt-pb41sto && perl -e 'alarm 300; exec @ARGV' ./research/nvvm_graphics/pb/pb-oracle-run.sh ronda56-wmesh 90 --widened-mesh > $R/wmesh.out 2>&1; echo "wmesh rc=$?" >> $R/estado.txt
  mkdir -p $R/widened-mesh/hook-o1 $R/widened-mesh/o1; cp ./research/nvvm_graphics/pb/runs/ronda56-wmesh/hook-o1/*5267* $R/widened-mesh/hook-o1/ ; cp ./research/nvvm_graphics/pb/runs/ronda56-wmesh/o1/otask* $R/widened-mesh/o1/ )
/usr/bin/log show --start "$T0" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > xid.txt 2>&1
echo "fin oráculo $(date '+%F %T')" >> estado.txt
