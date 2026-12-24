#!/bin/bash
W=~/xnu-nvg-work/wt-polyrepros; R=$W/k1-results/polystrata-repros; E=$R/gpu-20261222d; mkdir -p $E/refused; M=$W/build/poly2; P=$M/nvgmetal-build; B=$M/nvgmetal/NVGMetal.bundle
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
xid() { /usr/bin/log show --start "$T0" 2>/dev/null | grep -ciE "NVRM: Xid"; }
step() { name=$1; lim=$2; shift 2
  until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done; echo "hilo Metal, polystrata $name" > ~/xnu-nvg-work/.gpu-lock/owner
  TAG=poly2-$(date +%H%M%S); A="$G/apartada-$TAG"; mkdir -p "$A"; [ -e "$C" ] && mv "$C" "$A/pipelines"; [ -e "$K" ] && mv "$K" "$A/s3keys.bin"
  t=$(date +%s); "$@" > $E/$name.log 2>&1 & pid=$!
  while kill -0 $pid 2>/dev/null && [ $(( $(date +%s) - t )) -lt $lim ]; do sleep 1; done
  if kill -0 $pid 2>/dev/null; then sample $pid 5 -file $E/$name.sample.txt >/dev/null 2>&1; kill -9 $pid; pkill -9 -P $pid; echo "$name TIMEOUT ${lim}s" >> $E/rc.txt; HUNG=1; else wait $pid; echo "$name rc=$? $(( $(date +%s) - t ))s" >> $E/rc.txt; fi
  sleep 1; rm -rf ~/xnu-nvg-work/.gpu-lock
  PR="$G/prueba-$TAG"; mkdir -p "$PR"; [ -e "$C" ] && mv "$C" "$PR/pipelines"; [ -e "$K" ] && mv "$K" "$PR/s3keys.bin"; [ -e "$A/pipelines" ] && mv "$A/pipelines" "$C"; [ -e "$A/s3keys.bin" ] && mv "$A/s3keys.bin" "$K"; rmdir "$A"
  n=$(xid); echo "  tras $name: Xid acumulados $n" >> $E/rc.txt
  if [ "$n" -gt 0 ] && [ "$name" != tile ]; then echo "PARO: Xid" >> $E/rc.txt; return 1; fi
  [ -n "$HUNG" ] && [ "$name" != poly_mm_m3_q4_K_64_64_32_4 ] && { echo "PARO: cuelgue" >> $E/rc.txt; return 1; }
  return 0; }
MD=~/xnu-nvg-work/wt-polyopt/build/optD/nvgmetal/NVGMetal.bundle; HK=/private/tmp/claude-501/s/156397552268/scratchpad/poly/devhook.dylib
cd ~/xnu-nvg-work/polystrata/engine/build-metal
for v in "A NVG_DIAG_OPT=1" "B NVG_DIAG_STRIP=1" "C NVG_DIAG_STRIP=2"; do set -- $v; HUNG=
  step gemv_$1 400 env $2 DYLD_INSERT_LIBRARIES=$HK NVG_BUNDLE=$MD ./gemv_parity || break
  n=$(grep -cE "^parity .*FAIL" $E/gemv_$1.log); echo "  $1 ($2): $n FAIL" >> $E/rc.txt
  [ "$n" -le 12 ] && { echo "PARO: $1 baja a $n" >> $E/rc.txt; break; }
done
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
/usr/bin/log show --start "$T0" 2>/dev/null | grep -E "NVRM|rmt refused" > $E/kernel.txt; echo done
