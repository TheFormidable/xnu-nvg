#!/bin/bash
C=/private/tmp/claude-501/s/156397552268/scratchpad/coste; W=~/xnu-nvg-work/wt-metal13; E=$W/k1-results/m36-coste-20261222/selectores; mkdir -p $E
until mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null; do sleep 30; done
echo "M36 footprint (selectores)" > ~/xnu-nvg-work/.gpu-lock/owner
T0=$(date "+%Y-%m-%d %H:%M:%S"); date -u "+inicio %Y-%m-%dT%H:%M:%SZ" > $E/start.txt
perl -e 'alarm shift; exec @ARGV' 120 $C/rthook $W/build/m36def/nvgmetal/NVGMetal.bundle > $E/rthook.log 2>&1; echo "rc=$?" > $E/rc.txt
date -u "+fin %Y-%m-%dT%H:%M:%SZ" >> $E/start.txt
rm -rf ~/xnu-nvg-work/.gpu-lock
/usr/bin/log show --start "$T0" 2>/dev/null | grep NVRM | grep -i xid > $E/xid.txt
echo done
