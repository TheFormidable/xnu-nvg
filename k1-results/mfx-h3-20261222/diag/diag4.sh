#!/bin/bash
W=~/xnu-nvg-work/wt-mfxmask; E=$W/k1-results/mfx-h3-20261222/diag; mkdir -p $E; M=$W/build/mfxh3; B=$M/nvgmetal/NVGMetal.bundle
RP=~/xnu-nvg-work/wt-metal13/build/m36rt/test_rt_probe; CUB=~/xnu-nvg-work/wt-metal13/s148/cubin/k_sm120.cubin
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M H3 mfx H3 jitter" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"; TAG=mfxdiag-$(date +%H%M%S)
A="$G/apartada-$TAG"; mkdir "$A"; [ -e "$C" ] && mv "$C" "$A/pipelines"; [ -e "$K" ] && mv "$K" "$A/s3keys.bin"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
ps -Ao pid,etime,command | grep -E "nvgmetal|nvg|winograd|cuda|Metal|metal" | grep -v grep | cut -c1-200 > $E/gpu-otros-antes.txt; ~/xnu-nvg-work/medicion/bin/nvg-gpu 2>/dev/null > $E/nvg-gpu-antes.txt
one() { local tag=$1; shift; date -u "+$tag %H:%M:%SZ" >> $E/start.txt; (cd $M; env "$@" perl -e 'alarm shift; exec @ARGV' 300 "${CMD[@]}") > $E/$tag.log 2>&1; echo "$tag rc=$?" >> $E/rc.txt; }
CMD=(./nvgmetal_mfx $B noreact); one 9-noreact-a NVGMETAL_MFX_PROBE=1
CMD=(./nvgmetal_mfx $B noreact); one 10-noreact-b NVGMETAL_MFX_PROBE=1
CMD=(./nvgmetal_mfx $B); one 11-mask-a NVGMETAL_MFX_PROBE=1 NVGMETAL_MFX_PROBE_MASK=1
CMD=(./nvgmetal_mfx $B); one 12-mask-b NVGMETAL_MFX_PROBE=1 NVGMETAL_MFX_PROBE_MASK=1
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
P="$G/prueba-$TAG"; mkdir "$P"; [ -e "$C" ] && mv "$C" "$P/pipelines"; [ -e "$K" ] && mv "$K" "$P/s3keys.bin"
[ -e "$A/pipelines" ] && mv "$A/pipelines" "$C"; [ -e "$A/s3keys.bin" ] && mv "$A/s3keys.bin" "$K"; rmdir "$A"
/usr/bin/log show --start "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid-4.txt
echo done
