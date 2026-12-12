#!/bin/bash
S=/private/tmp/claude-501/s/479479470580/scratchpad; cd $S/nf; rm -f os-*.log
for v in nofrag nofrag-fix installed; do
  for i in 1 2; do
    if [ $v = installed ]; then $S/rbx/rbrepro >/dev/null 2>&1 & else DYLD_INSERT_LIBRARIES=$S/h/libins.dylib NVG_MT_BUNDLE=$HOME/xnu-nvg/build/nvgmetal-$v/install/NVGMetal.bundle $S/rbx/rbrepro >/dev/null 2>&1 & fi
    P=$!; wait $P; rc=$?; /bin/sleep 3
    f=os-$v-$i.log
    /usr/bin/log show --last 30s --style compact --predicate "processID == $P" 2>/dev/null | grep -E 'NVGMetal|precondition' | grep -vE 'facade|claim' > $f
    echo "$v-$i rc=$rc nofrag=$(grep -c 'without a fragment function' $f) miss=$(grep -c FailOnBinaryArchiveMiss $f) draws=$(grep -c drawIndexed $f) nopipe=$(grep -c 'draw with no render' $f)"
  done
done
