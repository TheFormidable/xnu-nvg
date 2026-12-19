#!/bin/bash
# ox37-ngx.sh TAG [nvidia]: MetalFX probe on the installed NVGMetal.bundle with the freshly built runtime (not installed)
cd ~/xnu-nvg-work/cuda; R=k1-results/ox37
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib
[ "$2" = nvidia ] && export NVG_NVML=nvidia
perl -e 'alarm shift; exec @ARGV' 60 $R/bin/mfxrun /Library/GPUBundles/NVGMetal.bundle > $R/ngx-$1.txt 2>&1; echo "rc=$?"
