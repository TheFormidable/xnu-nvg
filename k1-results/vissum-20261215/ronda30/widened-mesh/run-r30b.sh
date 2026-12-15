#!/bin/bash
# ronda 30 B: oráculo --widened-mesh en wt-pb41sto
cd $HOME/xnu-nvg-work/wt-pb41sto && perl -e 'alarm 300; exec @ARGV' research/nvvm_graphics/pb/pb-oracle-run.sh r30wm 90 --widened-mesh
