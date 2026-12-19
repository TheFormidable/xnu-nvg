#!/bin/bash
cd ~/xnu-nvg-work/cuda; export NVG_NVML=nvidia NVG_CONTROL_DUMP=1 NVG_OPTIONAL_TRACE=1
perl -e 'alarm shift; exec @ARGV' 120 build/nvml_dylib_gpu > k1-results/ox37/nvml.txt 2>&1; echo "rc=$?"
