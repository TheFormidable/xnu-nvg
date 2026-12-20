#!/bin/bash
# M27 pretrans x3 per runtime, alternating rt-pa5f (paso 4) and build/ (paso 6), same bundle build/pa5h
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-m27
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*' | head -1; }
for i in 1 2 3; do for r in pa5f pa5h; do
  case $r in pa5f) export NVG_RUNTIME_LIB=$PWD/rt-pa5f/libnvg_vulkan.dylib;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib;; esac
  perl -e 'alarm 90; exec @ARGV' $R/bin/pretrans $PWD/build/pa5h/NVGMetal.bundle < /dev/null > $R/$r-$i.txt 2>&1; rc=$?
  echo "$r-$i rc=$rc load=$(sysctl -n vm.loadavg | awk '{print $2}') xid $(xid) $(grep -a 'pipelines de 16' $R/$r-$i.txt | cut -c1-90) $(grep -ao 'PRETRANS [A-Z]*' $R/$r-$i.txt)"
  pgrep -x WindowServer >/dev/null || { echo WS DOWN; exit 3; }
done; done
