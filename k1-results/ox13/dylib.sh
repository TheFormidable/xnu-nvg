#!/bin/bash
# ox13 prueba B: programa nativo que solo enlaza libcuda.dylib, contra el runtime de este checkout
X=~/xnu-nvg-work/cuda
export NVG_CUDA_RUNTIME=$X/build/libnvg_vulkan.dylib
export NVG_OPTIONAL_TRACE=1
export NVG_CUDA_PERF_BOOST=1   # como la tanda (opción cudaboost de s148/k1-cuinit.sh)
cd $X
echo "commit $(git rev-parse HEAD)"; echo "NVG_CUDA_RUNTIME=$NVG_CUDA_RUNTIME"
perl -e 'alarm shift; exec @ARGV' 120 $X/build/cuda_dylib_gpu 3
echo "rc=$?"
