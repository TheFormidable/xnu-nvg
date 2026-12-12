#!/bin/bash
S=/private/tmp/claude-501/s/479479470580/scratchpad; cd ~/metaltest-src
L=$(./build/MetalTest --libs build --no-driver-hash --list-tests 2>/dev/null | awk '$1=="tests"{print $2}' | grep -vi metalfx | paste -sd, -)
for v in nofrag nofrag-fix; do
  B=$HOME/xnu-nvg/build/nvgmetal-$v/install/NVGMetal.bundle
  DYLD_INSERT_LIBRARIES=$S/h/libins.dylib NVG_MT_BUNDLE=$B ./build/MetalTest --libs build --no-driver-hash --tests-only --only "$L" --output $S/nf/mt-$v.json > $S/nf/mt-$v.log 2>&1; echo "$v tests rc=$?"
  grep -oE '\b(PASS|FAIL|ERROR|SKIP)\b' $S/nf/mt-$v.log | sort | uniq -c | tr '\n' ' '; echo; tail -3 $S/nf/mt-$v.log | cut -c1-200
  DYLD_INSERT_LIBRARIES=$S/h/libins.dylib NVG_MT_BUNDLE=$B ./build/MetalTest --libs build --no-driver-hash --scene-only --preset light --seconds 20 --warmup-seconds 2 --output $S/nf/scene-$v.json > $S/nf/scene-$v.log 2>&1; echo "$v scene rc=$?"; grep -iE 'fps' $S/nf/scene-$v.log | tail -4 | cut -c1-200
done
log show --last 10m --style compact 2>/dev/null | grep -c 'NVRM: Xid'
