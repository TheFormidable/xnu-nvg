#!/bin/bash
# ronda 38: binarios task (export/import) en wt-pb41sto, con cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda39; L=$HOME/xnu-nvg-work/.gpu-lock; E=$HOME/xnu-nvg-work/r38bin/exp
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "Quitar rechazos – ronda39 binarios sin cola" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T')
cd $HOME/xnu-nvg-work/wt-pb41sto
perl -e 'alarm 240; exec @ARGV' bash research/nvvm_graphics/pb/task/task-run.sh r39imp import $HOME/xnu-nvg-work/r39bin/notail-task $HOME/xnu-nvg-work/r39bin/notail-task-z $HOME/xnu-nvg-work/r39bin/notail-mesh $HOME/xnu-nvg-work/r39bin/notail-frag $HOME/xnu-nvg-work/r39bin/notail-all > $W/import.out 2>&1; echo "import rc=$?" >> $W/estado.txt
/usr/bin/log show --start "$T0" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
