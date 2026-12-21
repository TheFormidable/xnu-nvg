#!/bin/bash
# CUDA 620.85.02 (reinicio15): 70-cuda api,dylib,vk,optix,managed, then llama.cpp ops and a Qwen run; GPU lock held by the caller
cd ~/xnu-nvg-work/cuda; R=$PWD/k1-results/cuda85; mkdir -p $R
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
chk() { echo "$1 xid $(xid)"; pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; [ "$(xid)" = "$X0" ] || { echo "XID NUEVO, paro"; exit 4; }; }
X0=$(xid); echo "xid antes $X0"
u=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p' | head -1); echo "NVGRM $u"
[ -e /Users/Shared/xnu-nvg/cuda-boot ] && mv /Users/Shared/xnu-nvg/cuda-boot /Users/Shared/xnu-nvg/cuda-boot.old-20261221
echo "$u" > /Users/Shared/xnu-nvg/cuda-gpu-ok
a=$(date +%s); tools/tanda/70-cuda.sh $R/70 api,dylib,vk,optix,managed < /dev/null > $R/70.txt 2>&1; echo "70 rc=$? secs=$(( $(date +%s)-a ))"; chk 70
export NVG_LLAMA_OUT=$R/ops; a=$(date +%s); tools/cuda-llama.sh ops < /dev/null > $R/ops.txt 2>&1; echo "ops rc=$? secs=$(( $(date +%s)-a ))"; tail -1 $R/ops.txt; chk ops
export NVG_LLAMA_OUT=$R/qwen; a=$(date +%s); tools/cuda-llama.sh run ~/Downloads/Qwen3.5-9B-Q4_K_M.gguf < /dev/null > $R/qwen.txt 2>&1; echo "qwen rc=$? secs=$(( $(date +%s)-a ))"; tail -1 $R/qwen.txt; chk qwen
