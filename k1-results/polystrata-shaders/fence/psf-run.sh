#!/bin/bash
# core library: every kernel function's pipeline in one process (--from N); watchdog: no new line for 120 s -> sample the
# child (and new MTLCompilerService) at 60 s, kill at 120 s, record TIMEOUT for that function and resume from the next
cd ~/xnu-nvg-work/cuda; R=$PWD/k1-results/polystrata-shaders; F=$R/fence; B=$PWD/build/ps-fence/NVGMetal.bundle; X=/private/tmp/claude-501/s/710648400325/scratchpad/compile_each; m=/private/tmp/claude-501/s/710648400325/scratchpad/ps-msl/msl/core.msl
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*' | head -1; }
X0=$(xid); from=1032; n=0; T=$F/tabla-fence.txt; : > $T
while :; do
  n=$((n+1)); out=$F/core.from$from.txt
  NVG_SHADER_DUMP=/private/tmp/claude-501/s/710648400325/scratchpad/psf-dump $X $B $m --from $from < /dev/null > $out 2>&1 & p=$!
  last=$(date +%s); lines=0; sampled=0; killed=0
  while kill -0 $p 2>/dev/null; do
    sleep 1; c=$(grep -c '^START\|^PIPE\|^FAIL\|^LIB' $out)
    [ $c != $lines ] && { lines=$c; last=$(date +%s); sampled=0; }
    idle=$(( $(date +%s) - last )); [ $lines = 0 ] && idle=$(( idle / 5 ))   # the library itself gets 300 s before sample, 600 s before kill
    if [ $idle -ge 60 ] && [ $sampled = 0 ]; then sampled=1; cur=$(grep '^START' $out | tail -1 | cut -d' ' -f3)
      sample $p 10 -file $F/core.$cur.sample.txt >/dev/null 2>&1
      for s in $(pgrep -f MTLCompilerService); do sample $s 5 -file $F/core.$cur.MTLCompilerService-$s.sample.txt >/dev/null 2>&1; done; fi
    if [ $idle -ge 120 ]; then kill -9 $p 2>/dev/null; killed=1; break; fi
  done
  wait $p 2>/dev/null
  grep '^PIPE\|^FAIL' $out >> $T
  st=$(grep '^START' $out | tail -1)
  if [ $killed = 1 ] && [ -z "$st" ]; then echo "TIMEOUT library" | tee -a $T; break; fi
  if [ $killed = 1 ]; then echo "TIMEOUT $st" | tee -a $T; from=$(( ${st#START } )); from=${from%% *}; from=$((from+1))
  else grep '^DONE' $out; break; fi
  pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; [ "$(xid)" = "$X0" ] || { echo "XID NUEVO"; exit 4; }
  [ $n -ge 40 ] && { echo "demasiados TIMEOUT, paro"; break; }
done
echo "xid $(xid) pipes $(grep -c ^PIPE $T) fails $(grep -c ^FAIL $T) timeouts $(grep -c ^TIMEOUT $T)"
