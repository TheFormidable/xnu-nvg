#!/bin/bash
D=/private/tmp/claude-501/s/156397552268/scratchpad/coste; W=~/xnu-nvg-work/wt-metal13; E=$W/k1-results/m36-coste-20261222; mkdir -p $E
B=$W/build/m36ind/nvgmetal/NVGMetal.bundle; NG=~/xnu-nvg-work/medicion/bin/nvg-gpu
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M36 coste" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"
A="$C.apartada-m36coste"; KA="$K.apartada-m36coste"; [ -e "$C" ] && mv "$C" "$A"; [ -e "$K" ] && mv "$K" "$KA"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
echo "modo run pid device_ms pipeline_ms rss_mib vram_proc_mib vram_total_used_mib vram_total_base_mib" > $E/tabla.txt
for i in 1 2 3; do for m in 0 1; do
  base=$($NG -j 2>/dev/null | tail -1 | sed -E 's/.*"vram_used":([0-9]+).*/\1/'); base=$((base/1048576))
  if [ $m = 1 ]; then NVGMETAL_RAYTRACING=1 $D/rtcost $B $D/k.metallib > $E/run-$m-$i.log 2>&1 & else $D/rtcost $B $D/k.metallib > $E/run-$m-$i.log 2>&1 & fi
  pid=$!; for t in $(seq 1 40); do grep -q RTCOST $E/run-$m-$i.log && break; sleep 0.25; done; sleep 1
  rss=$(ps -o rss= -p $pid | tr -d ' '); rss=$(( ${rss:-0} / 1024 ))
  $NG 2>/dev/null > $E/gpu-$m-$i.txt; used=$($NG -j 2>/dev/null | tail -1 | sed -E 's/.*"vram_used":([0-9]+).*/\1/'); used=$((used/1048576))
  vp=$(grep -E "^ *$pid " $E/gpu-$m-$i.txt | grep -oE "VRAM [0-9]+" | awk '{print $2}')
  l=$(grep RTCOST $E/run-$m-$i.log); dm=$(echo "$l" | grep -oE "device_ms=[0-9.]+" | cut -d= -f2); pm=$(echo "$l" | grep -oE "pipeline_ms=[0-9.]+" | cut -d= -f2)
  echo "rt=$m $i $pid $dm $pm $rss ${vp:--} $used $base" >> $E/tabla.txt
  wait $pid; sleep 2
done; done
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
[ -e "$C" ] && mv "$C" "$C.prueba-m36coste"; [ -e "$K" ] && mv "$K" "$K.prueba-m36coste"
[ -e "$A" ] && mv "$A" "$C"; [ -e "$KA" ] && mv "$KA" "$K"
/usr/bin/log show --start "$T0" | grep -i xid | grep -vE "apfs|log run" > $E/xid.txt
echo done
