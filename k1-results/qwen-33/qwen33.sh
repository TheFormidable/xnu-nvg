#!/bin/bash
# Qwen with all layers on the GPU: NGL=33, 99, 99 + unified memory; build/ of cuda85 (620.85.02). Caller holds the GPU lock.
cd ~/xnu-nvg-work/cuda; R=$PWD/k1-results/qwen-33; mkdir -p $R
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
X0=$(xid); echo "xid antes $X0"
for c in ngl33 ngl99 ngl99-um; do
  unset GGML_CUDA_ENABLE_UNIFIED_MEMORY
  case $c in ngl33) export NVG_LLAMA_NGL=33;; ngl99) export NVG_LLAMA_NGL=99;; ngl99-um) export NVG_LLAMA_NGL=99 GGML_CUDA_ENABLE_UNIFIED_MEMORY=1;; esac
  export NVG_LLAMA_OUT=$R/$c; a=$(date +%s)
  tools/cuda-llama.sh run ~/Downloads/Qwen3.5-9B-Q4_K_M.gguf < /dev/null > $R/$c.txt 2>&1; echo "$c rc=$? secs=$(( $(date +%s)-a )) $(tail -1 $R/$c.txt | cut -c1-120) xid $(xid)"
  pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; [ "$(xid)" = "$X0" ] || { echo "XID NUEVO, paro"; exit 4; }
done
