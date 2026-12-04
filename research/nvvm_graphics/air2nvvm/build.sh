#!/bin/sh
# Build air2nvvm against LLVM 18 (any LLVM >= 18 that writes bitcode gpucomp accepts).
#   build.sh [out]          the command
#   build.sh --lib [dir]    libair2nvvm.a (air2nvvm_api.h, no main) in dir (default .); link it with
#                           $(llvm-config --ldflags) -lLLVM-<major> and the C++ runtime
set -eu
cd "$(dirname "$0")"
LC=${LLVM_CONFIG:-llvm-config-18}
if [ "${1:-}" = --lib ]; then
  d=${2:-.}; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
  c++ -std=c++17 -O1 -g -fPIC $($LC --cxxflags) -fexceptions -DAIR2NVVM_NO_MAIN -c air2nvvm.cpp -o "$o/air2nvvm.o"
  rm -f "$d/libair2nvvm.a"; ar rcs "$d/libair2nvvm.a" "$o/air2nvvm.o"
  exit 0
fi
c++ -std=c++17 -O1 -g $($LC --cxxflags) -fexceptions air2nvvm.cpp -o "${1:-air2nvvm}" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
