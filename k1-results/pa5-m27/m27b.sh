#!/bin/bash
# M27 pretrans: whole paso 4 (bundle build/pa5f + rt-pa5f) vs whole paso 6 (bundle build/pa5h + build/), each pair after load < 2
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-m27
load() { sysctl -n vm.loadavg | awk '{print $2}'; }
for i in 1 2 3; do
  for w in $(seq 1 40); do awk -v l=$(load) 'BEGIN{exit !(l<2)}' && break; sleep 20; done
  for r in p4 p6; do
    case $r in p4) export NVG_RUNTIME_LIB=$PWD/rt-pa5f/libnvg_vulkan.dylib B=$PWD/build/pa5f/NVGMetal.bundle;; *) export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib B=$PWD/build/pa5h/NVGMetal.bundle;; esac
    l0=$(load); perl -e 'alarm 90; exec @ARGV' $R/bin/pretrans $B < /dev/null > $R/full-$r-$i.txt 2>&1; rc=$?
    echo "full-$r-$i rc=$rc load_antes=$l0 load_despues=$(load) $(grep -a 'pipelines de 16' $R/full-$r-$i.txt | cut -c1-90) $(grep -ao 'PRETRANS [A-Z]*' $R/full-$r-$i.txt)"
  done
done
