#!/bin/bash
# ronda 44: object_core (const, table0, table) en wt-pb41sto con cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda53; L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 60; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "hilo Quitar rechazos: ronda53 object_core rawpush" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T')
cd $HOME/xnu-nvg-work/wt-pb41sto
perl -e 'alarm 900; exec @ARGV' ./research/nvvm_graphics/pb/task/core/object-core-run.sh ronda53 > $W/run.out 2>&1; echo "run rc=$?" >> $W/estado.txt
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
