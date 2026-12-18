#!/bin/sh
# air2nvvm on the heap path takes the texture type from the intrinsic's name; ops whose own name holds underscores
# (sample_compare, gather_compare) gave "comparedepth_2d" and the pipeline was refused (No Man's Sky PCF shadows,
# 18-dic). fixtures/metal-src/heap_compare.ll is an own reproducer. Cloud only; no NVIDIA library.
# usage: check_heap_compare.sh <air2nvvm command>
set -eu
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$A" "$R/air2nvvm/fixtures/metal-src/heap_compare.ll" --entry argumentOracle -o "$t/hc.ll" --local-size 64,1,1 --tex-heap
grep -q 'call' "$t/hc.ll" || { echo "FAIL: no output"; exit 1; }
echo "PASS heap_compare"
