#!/bin/bash
W=~/xnu-nvg-work/wt-mfxmask; E=$W/k1-results/mfx-h3-20261222; mkdir -p $E; M=$W/build/mfxh3
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M H3 mfx (sin mascara)" > ~/xnu-nvg-work/.gpu-lock/owner
G="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; C="$G/pipelines"; K="$G/s3keys.bin"
A="$C.apartada-mfxh3"; KA="$K.apartada-mfxh3"; [ -e "$C" ] && mv "$C" "$A"; [ -e "$K" ] && mv "$K" "$KA"
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start-nomask.txt
/usr/bin/log show --start "$(date -v-30M '+%Y-%m-%d %H:%M:%S')" --end "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid-antes-nomask.txt
cd $M; env NVGMETAL_MFX_PROBE=1 perl -e 'alarm shift; exec @ARGV' 300 ./nvgmetal_mfx $M/nvgmetal/NVGMetal.bundle > $E/mfx-nomask.log 2>&1; echo "mfx-nomask rc=$?" >> $E/rc.txt
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start-nomask.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
[ -e "$C" ] && mv "$C" "$C.prueba-mfxh3"; [ -e "$K" ] && mv "$K" "$K.prueba-mfxh3"
[ -e "$A" ] && mv "$A" "$C"; [ -e "$KA" ] && mv "$KA" "$K"
/usr/bin/log show --start "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid-nomask.txt
echo done
