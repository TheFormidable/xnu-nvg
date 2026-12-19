#!/bin/bash
# try.sh TAG [PTXFILE]: rebuild mmvq with PTXFILE (or the original), run the smallest failing MUL_MAT case, log Xid.
# Expects the GPU lock and cuda-gpu-ok to be held by the caller.
TAG=$1; X=$HOME/xnu-nvg-work/cuda; D=$X/k1-results/ox25; B=$HOME/xnu-nvg/vendor-local/cuda-build
export NVG_FATBIN_PTX_FILTER=$D/mmvq-filter.sh
if [ -n "$2" ]; then export NVG_MMVQ_PTX=$2; else unset NVG_MMVQ_PTX; fi
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*' | head -1 | cut -d= -f2; }
pgrep -x WindowServer >/dev/null || { echo "WS-DOWN"; exit 3; }
touch $B/llama.cpp/ggml/src/ggml-cuda/${NVG_CU:-mmvq}.cu; t0=$(date +%s)
$B/cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake --build $B/llama-build --target test-backend-ops -j 8 > $HOME/xnu-nvg-work/ox25-ptx/build-$TAG.txt 2>&1 || { echo "TRY $TAG BUILD-FAIL"; grep -m3 "error" $HOME/xnu-nvg-work/ox25-ptx/build-$TAG.txt; exit 2; }
t1=$(date +%s); a=$(xid)
unset NVG_FATBIN_PTX_FILTER NVG_MMVQ_PTX
perl -e 'alarm shift; exec @ARGV' 300 $B/llama-build/bin/test-backend-ops test -b CUDA0 -o MUL_MAT -p "${NVG_CASE:-type_a=q4_0,type_b=f32,m=16,n=1,k=256,}" > $HOME/xnu-nvg-work/ox25-ptx/run-$TAG.txt 2>&1; rc=$?
b=$(xid); ok=$(grep -c "OK" $HOME/xnu-nvg-work/ox25-ptx/run-$TAG.txt); fl=$(grep -c "FAIL" $HOME/xnu-nvg-work/ox25-ptx/run-$TAG.txt)
le=$(grep -m1 -o "CUDA error: [a-z ]*" $HOME/xnu-nvg-work/ox25-ptx/run-$TAG.txt)
echo "TRY $TAG rc=$rc build=$((t1-t0))s run=$(( $(date +%s)-t1 ))s xid $a->$b ok=$ok fail=$fl ${le}" | tee -a $D/tries.txt
