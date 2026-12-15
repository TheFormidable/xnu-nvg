#!/bin/bash
# ronda 41: inject bancos (b0, b3, dyn) con inj-ours, en wt-pb41sto, con cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda43; L=$HOME/xnu-nvg-work/.gpu-lock; I=$HOME/xnu-nvg-work/r43/ours-task.blob
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "Quitar rechazos – ronda43 swap" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T')
cd $HOME/xnu-nvg-work/wt-pb41sto
for m in c:const u:ubodyn; do t=${m%%:*}; m=${m#*:}
  perl -e 'alarm 120; exec @ARGV' bash research/nvvm_graphics/pb/task/task-run.sh r43$t swap-$m $I > $W/$m.out 2>&1; echo "$m rc=$?" >> $W/estado.txt
done
/usr/bin/log show --start "$T0" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
