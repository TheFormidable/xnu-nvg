#!/bin/bash
# PA5 paso 11: tanda Metal probes on build/pa5m, then bench_pipelines alternating rt-pa5l (paso 10 runtime) and build/ (paso 11), bench_eventos
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-paso11; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa5m/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa5m
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
ws() { pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) xid $(xid)"; ws; }
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
echo "xid antes $(xid)"
t 50 tools/tanda/50-mtl-sondas.sh $R/50
t 46 tools/tanda/46-mtl-rechazos.sh $R/46
unset NVGMETAL_BUNDLE NVG_TANDA_PROBES
for r in pa5m-1 pa5l-1 pa5m-2 pa5l-2; do
  case $r in pa5l*) export NVG_RUNTIME_LIB=$PWD/rt-pa5l/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  t bench_pipelines-$r to 300 build/pa5m-med/bench_pipelines 32 16
done
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib
t bench_eventos to 300 build/pa5m-med/bench_eventos 2000
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib NVGMETAL_VIDEO=0 NVGVIDEO_PLUGIN=$PWD/build/pa5m/NVGMetal.bundle/Contents/MacOS/NVGVideoDecoder
t bgra-iuno-90 to 120 $R/50/bin/bgra /Users/ike/xnu-nvg-work/vt-census/qt/iuno.mp4 90
