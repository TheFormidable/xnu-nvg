#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tree_lib.sh BUILD TREE: the lib/ of the CUDA toolkit tree TREE: links to the libraries in BUILD under every name a build or
# a program asks for them. libcudart.dylib and libcudart.12.dylib are NVIDIA's names on macOS; libcudart.so.12 is Linux's, that
# programs written there open; libcudart_static.dylib is for what asks for the static library (CMake does unless it is told
# otherwise), which here is the same one: NVIDIA's code runs in the driver's runtime either way.
# BUILD/nvg-cuda-libs has a line for each library: its name and NVIDIA's major version, "cudart 12".
set -euo pipefail
O=$(cd "$1" && pwd -P); L=$2/lib; mkdir -p "$L"; ln -sfn lib "$2/lib64"
find "$L" -maxdepth 1 -type l -exec rm -f {} +
while read -r n m; do
  [ -r "$O/lib$n.dylib" ] || continue
  ln -s "$O/lib$n.dylib" "$L/lib$n.dylib"
  for b in "$n.$m.dylib" "$n.so" "$n.so.$m"; do ln -s "lib$n.dylib" "$L/lib$b"; done
  case $n in
  cuda|nvidia-*|nvcuvid|OpenCL) ;;   # the driver's own: NVIDIA has no static ones
  *) ln -s "lib$n.dylib" "$L/lib${n}_static.dylib" ;;
  esac
  [ "$n" != cufft ] || ln -s libcufft.dylib "$L/libcufft_static_nocallback.dylib"
done < "$O/nvg-cuda-libs"
