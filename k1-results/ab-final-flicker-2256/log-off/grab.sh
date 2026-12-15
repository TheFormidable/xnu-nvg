#!/bin/bash
D=$HOME/xnu-nvg-work/ab-chess/ab-flicker-2256/log-off; cd $D; rm -f f*.jpg ts.txt FIN
date +%T.%N | cut -c1-12 > t0; open -a /Applications/AngryBirdsReloaded.app
s=$(perl -MTime::HiRes=time -e 'print time'); i=0; while perl -MTime::HiRes=time -e "exit(time-$s<12?0:1)"; do n=$(printf %03d $i); screencapture -x -t jpg f$n.jpg; echo "$n $(perl -MPOSIX -MTime::HiRes=time -e '$t=time; print strftime("%H:%M:%S",localtime $t).sprintf(".%03d",($t-int $t)*1000)')" >> ts.txt; i=$((i+1)); done
osascript -e 'quit app "AngryBirdsReloaded"'; sleep 4; pgrep -x AngryBirdsReloaded >/dev/null && pkill -x AngryBirdsReloaded; echo FIN > FIN
