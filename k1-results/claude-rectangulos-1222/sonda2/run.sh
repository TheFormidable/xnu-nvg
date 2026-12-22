#!/bin/bash
W=~/xnu-nvg-work/wt-metal13; E=$W/k1-results/claude-rectangulos-1222/sonda2; mkdir -p $E; M=$W/build/rect2; P=$M/nvgmetal-build; B=$M/nvgmetal/NVGMetal.bundle
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "rectangulos sonda2" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"; TAG=rect2-$(date +%H%M%S)
A="$G/apartada-$TAG"; mkdir -p "$A"; [ -e "$C" ] && mv "$C" "$A/pipelines"; [ -e "$K" ] && mv "$K" "$A/s3keys.bin"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
for s in "1920 1080" "1280 720" "2560 1440" "512 512" "3840 2160"; do t=iosurf-${s/ /x}; perl -e 'alarm shift; exec @ARGV' 180 $M/nvgmetal_iosurf2m $B $s > $E/$t.log 2>&1; echo "$t rc=$?" >> $E/rc.txt; done
perl -e 'alarm shift; exec @ARGV' 300 $P/nvgmetal_compute $B $P/nvgmetal_compute.metallib > $E/compute.log 2>&1; echo "compute rc=$?" >> $E/rc.txt
NVG_MESH=1 perl -e 'alarm shift; exec @ARGV' 300 $P/nvgmetal_render $B $P/nvgmetal_render.metallib > $E/render.log 2>&1; echo "render rc=$?" >> $E/rc.txt
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
PR="$G/prueba-$TAG"; mkdir -p "$PR"; [ -e "$C" ] && mv "$C" "$PR/pipelines"; [ -e "$K" ] && mv "$K" "$PR/s3keys.bin"
[ -e "$A/pipelines" ] && mv "$A/pipelines" "$C"; [ -e "$A/s3keys.bin" ] && mv "$A/s3keys.bin" "$K"; rmdir "$A"
/usr/bin/log show --start "$T0" 2>/dev/null | grep -E "NVRM|rmt refused" > $E/kernel.txt
echo done
