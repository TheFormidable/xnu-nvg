#!/bin/bash
# bgra-iuno (VideoToolbox BGRA, hw vs sw) with the paso 6 runtime (rt-pa5h) and the paso 7-8 one (build/), plugin of build/pa5h (paso 6)
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-paso7
export NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PWD/build/pa5h/NVGMetal.bundle/Contents/MacOS/NVGVideoDecoder
for r in hP1 hP2; do
  case $r in h*) export NVG_RUNTIME_LIB=$PWD/rt-pa5h/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  perl -e 'alarm 120; exec @ARGV' $R/50/bin/bgra /Users/ike/xnu-nvg-work/vt-census/qt/iuno.mp4 90 < /dev/null > $R/bgra-plugin-pa5h-$r.txt 2>&1; echo "$r rc=$? $(grep -a 'BGRA hw vs sw' $R/bgra-plugin-pa5h-$r.txt | cut -c1-100) | $(grep -a 'surface_refresh' $R/bgra-plugin-pa5h-$r.txt | cut -c40-140)"
done
