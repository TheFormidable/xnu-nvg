#!/bin/bash
W=~/xnu-nvg-work/wt-tilemsaa; E=$W/k1-results/m14-tilemsaa-20261222; mkdir -p $E; M=$W/build/tilemsaa; P=$M/nvgmetal-build; B=$M/nvgmetal/NVGMetal.bundle
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "hilo Metal, nvgmetal_tile msaa" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"; TAG=m14-$(date +%H%M%S)
A="$G/apartada-$TAG"; mkdir -p "$A"; [ -e "$C" ] && mv "$C" "$A/pipelines"; [ -e "$K" ] && mv "$K" "$A/s3keys.bin"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
cd $P
perl -e 'alarm shift; exec @ARGV' 300 ./nvgmetal_tile $B $( [ -f nvgmetal_tile.metallib ] && echo nvgmetal_tile.metallib ) > $E/tile.log 2>&1; echo "tile rc=$?" >> $E/rc.txt
NVG_MESH=1 perl -e 'alarm shift; exec @ARGV' 300 ./nvgmetal_render $B nvgmetal_render.metallib > $E/render.log 2>&1; echo "render rc=$?" >> $E/rc.txt
perl -e 'alarm shift; exec @ARGV' 300 ./nvgmetal_compute $B nvgmetal_compute.metallib > $E/compute.log 2>&1; echo "compute rc=$?" >> $E/rc.txt
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
PR="$G/prueba-$TAG"; mkdir -p "$PR"; [ -e "$C" ] && mv "$C" "$PR/pipelines"; [ -e "$K" ] && mv "$K" "$PR/s3keys.bin"
[ -e "$A/pipelines" ] && mv "$A/pipelines" "$C"; [ -e "$A/s3keys.bin" ] && mv "$A/s3keys.bin" "$K"; rmdir "$A"
/usr/bin/log show --start "$T0" 2>/dev/null | grep -E "NVRM|rmt refused" > $E/kernel.txt
echo done
