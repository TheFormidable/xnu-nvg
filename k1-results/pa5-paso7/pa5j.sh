#!/bin/bash
# PA5 paso 7-8: tanda Metal probes on build/pa5j, then bench_pipelines alternating rt-pa5h (paso 6 runtime) and build/ (paso 7-8), bench_eventos
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-paso7; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa5j/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa5j
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
ws() { pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) xid $(xid)"; ws; }
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
echo "xid antes $(xid)"
t 50 tools/tanda/50-mtl-sondas.sh $R/50
t 46 tools/tanda/46-mtl-rechazos.sh $R/46
unset NVGMETAL_BUNDLE NVG_TANDA_PROBES
for r in pa5j-1 pa5h-1 pa5j-2 pa5h-2; do
  case $r in pa5h*) export NVG_RUNTIME_LIB=$PWD/rt-pa5h/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  t bench_pipelines-$r to 300 build/pa5j-med/bench_pipelines 32 16
done
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib
t bench_eventos to 300 build/pa5j-med/bench_eventos 2000
