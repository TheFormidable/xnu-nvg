#!/bin/bash
# PolyStrata shaders one by one on NVGMetal build/pa8: each library listed in its own process, then each kernel function's
# pipeline in its own process (120 s limit); the first one past 60 s gets `sample PID 10`. Shader dump kept only for slow ones.
cd ~/xnu-nvg-work/cuda; R=$PWD/k1-results/polystrata-shaders; B=$PWD/build/pa8/NVGMetal.bundle; X=$R/bin/compile_each
mkdir -p $R/fn $R/dump $R/sample; T=$R/tabla.txt; : > $T
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*' | head -1; }
X0=$(xid); echo "xid antes $X0"; sampled=0
run() {  # run OUT DUMPDIR args...: 120 s limit, sample at 60 s; prints "ms" or TIMEOUT/rc
  local out=$1 dd=$2; shift 2; local a=$(date +%s) p s=0
  NVG_SHADER_DUMP=$dd "$@" < /dev/null > $out 2>&1 & p=$!
  while kill -0 $p 2>/dev/null; do
    s=$(( $(date +%s) - a ))
    if [ $s -ge 60 ] && [ $sampled = 0 ]; then sampled=1; sample $p 10 -file $R/sample/$(basename $out .txt).sample.txt >/dev/null 2>&1; fi
    if [ $s -ge 120 ]; then kill -9 $p 2>/dev/null; wait $p 2>/dev/null; echo TIMEOUT; return; fi
    sleep 1
  done
  wait $p; local rc=$?; echo "rc=$rc s=$(( $(date +%s) - a ))"
}
for m in $R/msl/*.msl; do
  l=$(basename $m .msl); r=$(run $R/fn/$l.list.txt $R/dump/$l-lib $X $B $m)
  echo "LIBRERIA $l $r $(grep -m1 '^LIB\|^FAIL' $R/fn/$l.list.txt)" | tee -a $T
  for f in $(grep '^FN ' $R/fn/$l.list.txt | cut -d' ' -f2); do
    r=$(run $R/fn/$l.$f.txt $R/dump/$l.$f $X $B $m $f)
    line=$(grep -m1 '^PIPE\|^FAIL' $R/fn/$l.$f.txt)
    echo "$l $f $r $line" | tee -a $T
    case "$line" in PIPE*) ms=$(echo $line | awk '{print $5}'); [ "${ms%.*}" -lt 60000 ] && [ "$r" != TIMEOUT ] && rm -rf $R/dump/$l.$f;; esac
    pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; [ "$(xid)" = "$X0" ] || { echo "XID NUEVO, paro"; exit 4; }
  done
done
echo "xid despues $(xid)"
