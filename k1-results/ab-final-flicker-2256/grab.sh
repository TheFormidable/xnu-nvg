#!/bin/bash
D=$HOME/xnu-nvg-work/ab-chess/ab-flicker-2256/term; T=$HOME/xnu-nvg-work/wt-diario/tools/tanda_final.sh; cd $D
for m in off a b ab; do mkdir -p $m; rm -f $m/*.jpg; $T parpadeo $m > $m/modo.txt; sleep 2; date +%T > $m/t0; open -a /Applications/AngryBirdsReloaded.app
 s=$(perl -MTime::HiRes=time -e 'print time'); i=0; while perl -MTime::HiRes=time -e "exit(time-$s<12?0:1)"; do screencapture -x -t jpg $m/f$(printf %03d $i).jpg; i=$((i+1)); done; echo "cuadros=$i" >> $m/t0
 osascript -e 'quit app "AngryBirdsReloaded"'; sleep 4; pgrep -x AngryBirdsReloaded >/dev/null && pkill -x AngryBirdsReloaded; sleep 2; done
$T parpadeo off; echo FIN > $D/FIN
