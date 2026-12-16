#!/bin/bash
# ronda 55: oráculo --widened-mesh con otasksh (memoria threadgroup en el object, mesh-object-tg en negro en la ronda 54),
# en wt-pb41sto actualizado a claude/nvga-24H241, con cerrojo GPU
W=$HOME/xnu-nvg-work/wt-vissum/k1-results/vissum-20261215/ronda55; L=$HOME/xnu-nvg-work/.gpu-lock
mkdir -p $W
cd $HOME/xnu-nvg-work/wt-pb41sto && git fetch -q origin claude/nvga-24H241 && git checkout -q FETCH_HEAD -- research/nvvm_graphics/pb metal/core native/inproc research/nvvm_graphics/interpose
echo "pb41sto $(git rev-parse --short FETCH_HEAD)" >> $W/estado.txt
until mkdir $L 2>/dev/null; do echo "cerrojo ocupado: $(cat $L/owner 2>/dev/null)" >> $W/estado.txt; sleep 60; done
trap 'rm -rf $L; echo "cerrojo soltado $(date +%T)" >> $W/estado.txt' EXIT
echo "hilo Quitar rechazos: ronda55 oráculo otasksh" > $L/owner; echo "cerrojo tomado $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
T0=$(date '+%F %T'); P=./research/nvvm_graphics/pb
perl -e 'alarm 300; exec @ARGV' $P/pb-oracle-run.sh ronda55-wmesh 90 --widened-mesh > $W/wmesh.out 2>&1; echo "wmesh rc=$?" >> $W/estado.txt
cp -R $P/runs/ronda55-wmesh $W/widened-mesh 2>/dev/null
/usr/bin/log show --start "$T0" --style compact --predicate '(eventMessage CONTAINS[c] "Xid" OR eventMessage CONTAINS "NVRM") AND NOT eventMessage CONTAINS "apfs"' > $W/xid.txt 2>&1
echo "fin $(date +%T) ws $(pgrep -x WindowServer)" >> $W/estado.txt
