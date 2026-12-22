#!/bin/bash
C=/private/tmp/claude-501/s/156397552268/scratchpad/coste; W=~/xnu-nvg-work/wt-metal13; E=$W/k1-results/m36-coste-20261222/footprint; mkdir -p $E
B=$W/build/m36def/nvgmetal/NVGMetal.bundle
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M36 footprint" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; CC="$G/pipelines"; K="$G/s3keys.bin"
A="$CC.apartada-m36fp"; KA="$K.apartada-m36fp"; [ -e "$CC" ] && mv "$CC" "$A"; [ -e "$K" ] && mv "$K" "$KA"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
used() { vm_stat | awk '/page size/{ps=$8} /Pages active/{a=$3} /Pages inactive/{i=$3} /Pages wired/{w=$4} /occupied by compressor/{c=$5} END{printf "%d", (a+i+w+c)*ps/1048576}'; }
waitready() { for t in $(seq 1 60); do grep -q RTCOST $1 && return; sleep 0.25; done; }
meas() { # pid tag
  footprint $1 > $E/$2.footprint.txt 2>&1; vmmap -wide $1 > $E/$2.vmmap.txt 2>&1
  fp=$(grep -m1 "phys_footprint:" $E/$2.footprint.txt | awk '{v=$2; u=$3; if(u=="KB")v/=1024; if(u=="GB")v*=1024; printf "%.0f", v}')
  awk '/^==== Writable|^==== Non-writable/{on=1} on && / SM=/{ split($0,a,"SM="); m=substr(a[2],1,3); n=split($0,f,/[ \]\[]+/); for(j=1;j<=n;j++) if(f[j] ~ /^[0-9.]+[KMG]$/){c++; if(c==3){v=f[j]; u=substr(v,length(v)); x=v+0; if(u=="K")x/=1024; if(u=="G")x*=1024; d[m]+=x}} c=0 } END{prv=d["PRV"]+d["COW"]; sh=0; for(k in d) if(k!="PRV" && k!="COW") sh+=d[k]; printf "%.0f %.0f", prv, sh}' $E/$2.vmmap.txt > /tmp/.d$$; read pd sd < /tmp/.d$$; rm -f /tmp/.d$$
  echo "$fp $pd $sd"
}
echo "modo run fp1_mib privdirty1_mib shareddirty1_mib fp2_mib usado_base usado_1 usado_2 delta1 delta2" > $E/tabla.txt
for i in 1 2 3; do for m in 0 1; do
  sleep 3; u0=$(used)
  NVGMETAL_RAYTRACING=$m RTCOST_SLEEP=40 $C/rtcost $B $C/k.metallib > $E/p1-$m-$i.log 2>&1 & p1=$!; waitready $E/p1-$m-$i.log; sleep 2
  u1=$(used); read f1 pd1 sd1 < <(meas $p1 p1-$m-$i)
  NVGMETAL_RAYTRACING=$m RTCOST_SLEEP=20 $C/rtcost $B $C/k.metallib > $E/p2-$m-$i.log 2>&1 & p2=$!; waitready $E/p2-$m-$i.log; sleep 2
  u2=$(used); footprint $p2 > $E/p2-$m-$i.footprint.txt 2>&1
  f2=$(grep -m1 "phys_footprint:" $E/p2-$m-$i.footprint.txt | awk '{v=$2; u=$3; if(u=="KB")v/=1024; if(u=="GB")v*=1024; printf "%.0f", v}')
  echo "rt=$m $i $f1 $pd1 $sd1 $f2 $u0 $u1 $u2 $((u1-u0)) $((u2-u1))" >> $E/tabla.txt
  kill $p1 $p2 2>/dev/null; wait $p1 $p2 2>/dev/null
done; done
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
[ -e "$CC" ] && mv "$CC" "$CC.prueba-m36fp"; [ -e "$K" ] && mv "$K" "$K.prueba-m36fp"
[ -e "$A" ] && mv "$A" "$CC"; [ -e "$KA" ] && mv "$KA" "$K"
/usr/bin/log show --start "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid.txt
echo done
