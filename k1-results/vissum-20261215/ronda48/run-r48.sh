#!/bin/bash
# ronda 48: object_core + oráculos mesh/widened-mesh en wt-pb41sto, un solo cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda48; L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 60; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "hilo Quitar rechazos: ronda48 object_core + oráculos mesh" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T')
cd $HOME/xnu-nvg-work/wt-pb41sto; P=./research/nvvm_graphics/pb
perl -e 'alarm 900; exec @ARGV' $P/task/core/object-core-run.sh ronda48-oc > $W/oc.out 2>&1; echo "oc rc=$?" >> $W/estado.txt
perl -e 'alarm 300; exec @ARGV' $P/pb-oracle-run.sh ronda48-mesh 90 --mesh > $W/mesh.out 2>&1; echo "mesh rc=$?" >> $W/estado.txt
perl -e 'alarm 300; exec @ARGV' $P/pb-oracle-run.sh ronda48-wmesh 90 --widened-mesh > $W/wmesh.out 2>&1; echo "wmesh rc=$?" >> $W/estado.txt
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
