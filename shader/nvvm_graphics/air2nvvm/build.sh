#!/bin/sh
# Build air2nvvm (src/*.cpp) against LLVM 18 (any LLVM >= 18 that writes bitcode gpucomp accepts).
#   build.sh [out]          the command
#   build.sh --lib [dir]    libair2nvvm.a (air2nvvm_api.h, no main) in dir (default .); link it with
#                           $(llvm-config --ldflags) -lLLVM-<major> and the C++ runtime
set -eu
out=$(pwd); cd "$(dirname "$0")"
LC=${LLVM_CONFIG:-llvm-config-18}
o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
def=; [ "${1:-}" = --lib ] && def=-DAIR2NVVM_NO_MAIN
CXXFLAGS="$($LC --cxxflags) -fexceptions -std=c++17 -O1 -g -fPIC $def"
export CXXFLAGS o
ls src/*.cpp | xargs -P "$(getconf _NPROCESSORS_ONLN)" -I{} sh -c 'c++ $CXXFLAGS -c "$1" -o "$o/$(basename "$1" .cpp).o"' _ {}
if [ -n "$def" ]; then
  d=${2:-.}; case $d in /*) ;; *) d=$out/$d;; esac
  rm -f "$d/libair2nvvm.a"; ar rcs "$d/libair2nvvm.a" "$o"/*.o
  exit 0
fi
b=${1:-air2nvvm}; case $b in /*) ;; *) b=$out/$b;; esac
c++ "$o"/*.o -o "$b" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
