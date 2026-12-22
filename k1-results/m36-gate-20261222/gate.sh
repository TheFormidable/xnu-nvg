#!/bin/bash
W=~/xnu-nvg-work/wt-metal13; E=$W/k1-results/m36-gate-20261222; mkdir -p $E; C2=/private/tmp/claude-501/s/156397552268/scratchpad/coste
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M36 gate" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"
A="$C.apartada-m36gate"; KA="$K.apartada-m36gate"; [ -e "$C" ] && mv "$C" "$A"; [ -e "$K" ] && mv "$K" "$KA"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
/usr/bin/log show --start "$(date -v-30M '+%Y-%m-%d %H:%M:%S')" --end "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid-antes.txt
run() { # tag build probe [env]
  local tag=$1 b=$2 pr=$3; shift 3; local P=$W/build/$b/nvgmetal-build
  rm -rf "$C" "$K"
  env -u NVGMETAL_RAYTRACING "$@" perl -e 'alarm shift; exec @ARGV' 300 $P/nvgmetal_$pr $W/build/$b/nvgmetal/NVGMetal.bundle $P/nvgmetal_$pr.metallib > $E/$tag.log 2>&1; echo "$tag rc=$?" >> $E/rc.txt
}
run gate-rt m36gate rt
run gate-compute m36gate compute
run gate-render m36gate render NVG_MESH=1
for m in sin 0 1; do if [ $m = sin ]; then env -u NVGMETAL_RAYTRACING RTCOST_SLEEP=8 $C2/rtcost $W/build/m36gate/nvgmetal/NVGMetal.bundle $C2/k.metallib > $E/rtcost-$m.log 2>&1 & else NVGMETAL_RAYTRACING=$m RTCOST_SLEEP=8 $C2/rtcost $W/build/m36gate/nvgmetal/NVGMetal.bundle $C2/k.metallib > $E/rtcost-$m.log 2>&1 & fi; p=$!; for t in $(seq 1 60); do grep -q RTCOST $E/rtcost-$m.log && break; sleep 0.25; done; sleep 2; footprint $p > $E/rtcost-$m.footprint.txt 2>&1; wait $p; echo "rtcost-$m rc=$?" >> $E/rc.txt; done
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
[ -e "$C" ] && mv "$C" "$C.prueba-m36gate"; [ -e "$K" ] && mv "$K" "$K.prueba-m36gate"
[ -e "$A" ] && mv "$A" "$C"; [ -e "$KA" ] && mv "$KA" "$K"
/usr/bin/log show --start "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid.txt
echo done
