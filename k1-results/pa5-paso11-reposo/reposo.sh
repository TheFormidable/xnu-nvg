#!/bin/bash
# PA5 paso 11 en reposo: bgra-iuno x2 y bench_eventos, primero pa5m (build/) y luego pa5l (rt-pa5l), plugin del bundle de cada uno
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-paso11-reposo
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) load $(sysctl -n vm.loadavg | cut -d' ' -f2) xid $(xid)"; pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
echo "xid antes $(xid)"
for v in pa5m pa5l; do
  case $v in pa5m) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; pa5l) export NVG_RUNTIME_LIB=$PWD/rt-pa5l/libnvg_vulkan.dylib;; esac
  export NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PWD/build/$v/NVGMetal.bundle/Contents/MacOS/NVGVideoDecoder
  t $v-bgra-iuno-a to 120 $R/bin/bgra /Users/ike/xnu-nvg-work/vt-census/qt/iuno.mp4 90
  t $v-bgra-iuno-b to 120 $R/bin/bgra /Users/ike/xnu-nvg-work/vt-census/qt/iuno.mp4 90
  unset NVGMETAL_VIDEO NVGVIDEO_PLUGIN
  t $v-bench_eventos to 300 build/pa5m-med/bench_eventos 2000
done
