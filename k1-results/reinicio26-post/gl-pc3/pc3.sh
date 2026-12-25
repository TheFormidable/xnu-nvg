#!/bin/bash
X=~/xnu-nvg-work/wt-diario; S=$(dirname "$0"); R=$X/k1-results/reinicio26-post/gl-pc3; L=~/xnu-nvg-work/.gpu-lock
mkdir -p $R; pgrep -fil "No Man|NMS.exe|steamapps|minecraft" >/dev/null && { echo "JUEGO ABIERTO"; exit 3; }
mkdir "$L" 2>/dev/null || { echo "cerrojo ocupado: $(cat $L/owner)"; exit 3; }
echo "Claude reinicio26 gl-pc3 $(date +%T)" > $L/owner; trap 'rm -rf "$L"' EXIT
xid(){ /usr/bin/log show --start "$1" --style compact --predicate 'process == "kernel" AND (eventMessage CONTAINS "NVRM: Xid" OR eventMessage CONTAINS "hash_mismatch")' 2>/dev/null | grep -cE 'Xid|hash_mismatch'; }
gllog(){ /usr/bin/log show --start "$1" --info --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' 2>/dev/null | grep -v 'log run'; }
for modo in normal capa; do
  E=; [ $modo = capa ] && E="NVGGL_LAYER=1"
  T=$(date "+%Y-%m-%d %H:%M:%S"); echo "== $modo $T"
  env $E bash $X/tools/tanda/60-gl.sh $R/tanda60-$modo > $R/tanda60-$modo.txt 2>&1
  grep CHECK $R/tanda60-$modo.txt | cut -c1-200
  clang -O1 -w -framework OpenGL $X/tools/tanda/gl_bench.c -o $S/gl_bench 2>/dev/null
  for i in 1 2 3; do env $E perl -e 'alarm 90; exec @ARGV' $S/gl_bench 300 > $R/gl_bench-$modo-$i.txt 2>&1; done
  grep -h 'frames=\|PASS\|FAIL\|version=' $R/gl_bench-$modo-*.txt | sort | uniq -c | cut -c1-200
  perl -e 'alarm 60; exec @ARGV' $S/run1.sh $R/glwin-$modo $E
  grep GLWIN $R/glwin-$modo.txt | cut -c1-200; tail -1 $R/glwin-$modo.txt
  [ -f $R/glwin-$modo.png ] && $S/pix $R/glwin-$modo.png | tee $R/glwin-$modo-pix.txt
  gllog "$T" > $R/nvggl-$modo.log; echo "NVGGL capa: $(grep -c 'presenting through a CALayer' $R/nvggl-$modo.log) on, $(grep -c 'layer present off' $R/nvggl-$modo.log) off; FAIL $(grep -c FAIL $R/nvggl-$modo.log); blit: $(grep -oE "Apple's blit [0-9.]+ ms" $R/nvggl-$modo.log | tail -2 | tr '\n' ' ')"
  grep -E 'CALayer|layer present off' $R/nvggl-$modo.log | head -3 | cut -c1-200
  echo "Xid/hash: $(xid "$T")  WindowServer $(pgrep -x WindowServer)"
done
