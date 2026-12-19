#!/bin/bash
# NVG_FATBIN_PTX_FILTER for ox25: a PTX image with an .entry matching NVG_PTX_MATCH (default: mmvq kernels) is saved
# once as NVG_PTX_SAVE (default orig.ptx) and, when NVG_MMVQ_PTX names a file, replaced by it; other images pass untouched.
f=$1; P=$HOME/xnu-nvg-work/ox25-ptx; M=${NVG_PTX_MATCH:-_ZL13mul_mat_vec_q}; S=${NVG_PTX_SAVE:-orig.ptx}
if grep -q "\.entry $M" "$f"; then
  [ -f $P/$S ] || cp "$f" $P/$S
  echo "$(date +%T) $M PTX $(wc -c < "$f") bytes -> ${NVG_MMVQ_PTX:-original}" >> $P/filter.log
  if [ -n "$NVG_MMVQ_PTX" ]; then cat "$NVG_MMVQ_PTX"; exit 0; fi
fi
cat "$f"
