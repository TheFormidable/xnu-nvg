#!/bin/bash
# PA8 dyn fill+clamp: tanda Metal probes on build/pa8 (bundle), bench_pipelines alternating rt-pa5m and build/ (runtime only: the bench loads the installed NVGMetal), bench_eventos, fillclamp on bundles pa8, pa8 NVG_DYN_FILL_CLAMP=0 and pa5m
cd ~/xnu-nvg-work/cuda; R=k1-results/pa8-dyn; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa8/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa8
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
ws() { pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) xid $(xid)"; ws; }
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
echo "xid antes $(xid)"
t 50 tools/tanda/50-mtl-sondas.sh $R/50
t 46 tools/tanda/46-mtl-rechazos.sh $R/46
unset NVGMETAL_BUNDLE NVG_TANDA_PROBES
for r in pa8-1 pa5m-1 pa8-2 pa5m-2; do
  case $r in pa5m*) export NVG_RUNTIME_LIB=$PWD/rt-pa5m/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  t bench_pipelines-$r to 300 build/pa8-med/bench_pipelines 32 16
done
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib
t bench_eventos to 300 build/pa8-med/bench_eventos 2000
unset NVG_RUNTIME_LIB NVGMETAL_VIDEO NVGVIDEO_PLUGIN
# fillclamp loads the bundle by path: pa8 (PA8 frontend), pa8 with NVG_DYN_FILL_CLAMP=0 (pipeline variants), pa5m (paso 11 frontend)
for r in pa8 pa8-off pa5m pa8-b; do
  case $r in pa8-off) export NVG_DYN_FILL_CLAMP=0; b=pa8;; pa5m) unset NVG_DYN_FILL_CLAMP; b=pa5m;; *) unset NVG_DYN_FILL_CLAMP; b=pa8;; esac
  t fillclamp-$r to 60 $R/bin/fillclamp $PWD/build/$b/NVGMetal.bundle $R/bin/fillclamp.metallib
done
unset NVG_DYN_FILL_CLAMP
