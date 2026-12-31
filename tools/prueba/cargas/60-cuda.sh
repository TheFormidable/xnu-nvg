#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 300
# only with dura.sh --cuda, the CUDA libraries built (xnvg cuda) and the OK for the loaded NVGRM
. "$(dirname "$0")/comun"
cuda_ok
for d in "$(dirname "$0")/../../../build" "$HOME/xnu-nvg-motores/xnu-nvg/build"; do
  [ -x "$d/cuda_dylib_gpu" ] || continue
  exec "$d/cuda_dylib_gpu" 8   # cuda_dylib_scrub is not a load: it needs half the card to itself
done
echo "CUDA sin preparar (xnvg cuda)"; exit 2
