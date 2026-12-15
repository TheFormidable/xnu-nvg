#!/bin/bash
# ronda 38: binarios task (export/import) en wt-pb41sto, con cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda38; L=$HOME/xnu-nvg-work/.gpu-lock; E=$HOME/xnu-nvg-work/r38bin/exp
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 30; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "Quitar rechazos – ronda38 binarios task" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T')
cd $HOME/xnu-nvg-work/wt-pb41sto
perl -e 'alarm 120; exec @ARGV' bash research/nvvm_graphics/pb/task/task-run.sh r38exp export $E > $W/export.out 2>&1; echo "export rc=$?" >> $W/estado.txt
perl -e 'alarm 120; exec @ARGV' bash research/nvvm_graphics/pb/task/task-run.sh r38imp import $E > $W/import.out 2>&1; echo "import rc=$?" >> $W/estado.txt
/usr/bin/log show --start "$T0" --style compact --predicate 'eventMessage CONTAINS[c] "Xid" AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
