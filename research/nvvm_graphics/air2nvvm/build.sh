#!/bin/sh
# Build air2nvvm against LLVM 18 (any LLVM >= 18 that writes bitcode gpucomp accepts).
set -eu
cd "$(dirname "$0")"
LC=${LLVM_CONFIG:-llvm-config-18}
c++ -std=c++17 -O1 -g $($LC --cxxflags) -fexceptions air2nvvm.cpp -o "${1:-air2nvvm}" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
