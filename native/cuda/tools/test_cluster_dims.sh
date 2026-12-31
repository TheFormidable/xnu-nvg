#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# What the tree's CUDA compiler does with a kernel declared with __cluster_dims__. With the real clang, after
# tools/xnvg-cuda setup; no GPU needed. clang leaves that attribute out of the device code, so:
#   - such a kernel must not compile in silence (the stop is in nvg-compat/nvg_cuda_clang_fix.h);
#   - a program that gives the shape of the cluster when launching, and says so, compiles and links.
# The day a clang writes .reqnctapercluster this test fails on purpose: the stop then has to leave that clang alone.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$H/../../../tools/xnvg-cuda; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; sed 's/^/     ! /' "$T/err" | cut -c1-300 | head -12; fi; }
cc() { "$X" c++ -arch=sm_90 "$@" > "$T/out" 2> "$T/err"; rc=$?; }   # clusters are sm_90's and later
printf '%s\n' '#include <cuda_runtime.h>' '__global__ void __cluster_dims__(2, 1, 1) kc(float *p) { p[blockIdx.x] = 1.0f; }' > "$T/k.cu"
cat > "$T/launch.cu" <<'CU'
#include <cuda_runtime.h>
#include <cstdio>
__global__ void kc(float *p) { p[blockIdx.x] = 1.0f; }   // no __cluster_dims__: the shape goes with the launch
int main() {
  float *d = nullptr;
  if (cudaMalloc(&d, 8 * sizeof(float)) != cudaSuccess) return 1;
  cudaLaunchAttribute at[1];
  at[0].id = cudaLaunchAttributeClusterDimension;
  at[0].val.clusterDim.x = 2; at[0].val.clusterDim.y = 1; at[0].val.clusterDim.z = 1;
  cudaLaunchConfig_t cfg = {};
  cfg.gridDim = dim3(8); cfg.blockDim = dim3(32); cfg.attrs = at; cfg.numAttrs = 1;
  cudaError_t e = cudaLaunchKernelEx(&cfg, kc, d);
  std::printf("%s\n", cudaGetErrorString(e));
  return e != cudaSuccess;
}
CU
cc -x cuda -c "$T/k.cu" -o "$T/k.o"
t "a kernel declared with __cluster_dims__ does not compile, and the message says how to give the shape at launch" eval '[ "$rc" != 0 ] && grep -q "cudaLaunchAttributeClusterDimension" "$T/err" && grep -q "NVG_CUDA_CLUSTER_DIMS_AT_LAUNCH" "$T/err"'
cc -x cuda -DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH -c "$T/k.cu" -o "$T/k.o"
t "with -DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH it compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.o" ]'
t "this clang still leaves the cluster out of the PTX (if it no longer does, nvg_cuda_clang_fix.h stops it for nothing)" eval '! strings -a "$T/k.o" | grep -q reqnctapercluster'
cc -x cuda -c "$T/launch.cu" -o "$T/launch.o"
t "the shape given when launching (cudaLaunchKernelEx) compiles" eval '[ "$rc" = 0 ]'
cc "$T/launch.o" -o "$T/launch" -lcudart
t "and links" eval '[ "$rc" = 0 ] && [ -x "$T/launch" ]'
[ $fails = 0 ] && { echo "CLUSTER_DIMS PASS $n checks"; exit 0; }
echo "CLUSTER_DIMS FAIL $fails of $n"; exit 1
