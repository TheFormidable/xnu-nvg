#!/bin/bash
# ox28.sh LVL [VERBOSE]: NVIDIA's NVML from a native program with NVML's own debug log
cd ~/xnu-nvg-work/cuda; R=k1-results/ox28
export NVG_NVML=nvidia NVG_OPTIONAL_TRACE=1 __NVML_DBG_FILE=$PWD/$R/nvml-dbg-$1.log __NVML_DBG_LVL=$1 __NVML_DBG_APPEND=0
[ -n "$2" ] && export __RM_ENABLE_VERBOSE_OUTPUT=1
perl -e 'alarm shift; exec @ARGV' 120 build/nvml_dylib_gpu > $R/nvml-$1.txt 2>&1; echo "rc=$?"
