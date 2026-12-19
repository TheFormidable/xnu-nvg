#!/bin/bash
cd ~/xnu-nvg-work/cuda; R=k1-results/ox38; export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib
perl -e 'alarm shift; exec @ARGV' 60 $R/bin/mfxrun /Library/GPUBundles/NVGMetal.bundle > $R/ngx.txt 2>&1; echo "rc=$?"
