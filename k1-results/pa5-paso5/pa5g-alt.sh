#!/bin/bash
# bench_pipelines alternating the paso 4 runtime (rt-pa5f, a copy of build/ at f9df76af) and the paso 5 one (build/)
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-paso5
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
for r in pa5f-1 pa5g-2 pa5f-2 pa5g-3; do
  case $r in pa5f*) export NVG_RUNTIME_LIB=$PWD/rt-pa5f/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  perl -e 'alarm 300; exec @ARGV' build/pa5g-med/bench_pipelines 32 16 < /dev/null > $R/bench_pipelines-$r.txt 2>&1; echo "$r rc=$? xid $(xid)"
  pgrep -x WindowServer >/dev/null || { echo WS DOWN; exit 3; }
done
