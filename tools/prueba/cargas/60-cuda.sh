#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 300
# only with dura.sh --cuda, the CUDA libraries built (xnvg cuda) and the OK for the loaded NVGRM
. "$(dirname "$0")/comun"
[ "${NVG_DURA_CUDA:-0}" = 1 ] || { echo "sin --cuda"; exit 2; }
u=$(kextstat -l 2>/dev/null | sed -n "s/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p" | head -1)
[ -n "$u" ] && [ "$u" = "$(cat /Users/Shared/xnu-nvg/cuda-gpu-ok 2>/dev/null)" ] || { echo "falta el OK en /Users/Shared/xnu-nvg/cuda-gpu-ok (UUID del NVGRM cargado)"; exit 2; }
for d in "$(dirname "$0")/../../../build" "$HOME/xnu-nvg-motores/xnu-nvg/build"; do
  [ -x "$d/cuda_dylib_gpu" ] || continue
  "$d/cuda_dylib_gpu" 8 || exit 1; [ ! -x "$d/cuda_dylib_scrub" ] || exec "$d/cuda_dylib_scrub"; exit 0
done
echo "CUDA sin preparar (xnvg cuda)"; exit 2
