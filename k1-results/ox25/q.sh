#!/bin/bash
# one quantize.cu try: q.sh TAG [PTX]
export NVG_PTX_MATCH=_ZL13quantize_q8_1 NVG_PTX_SAVE=quant-orig.ptx NVG_CU=quantize
exec $HOME/xnu-nvg-work/cuda/k1-results/ox25/try.sh "$@"
