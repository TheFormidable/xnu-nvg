#!/bin/sh
# Mac, CPU only: Apple's AIR of rt-src/rt_intersect.metal, disassembled. usage: build_rt_corpus.sh OUT [llvm-dis]
set -eu
cd "$(dirname "$0")"
out=${1:?out dir}; dis=${2:-/opt/local/libexec/llvm-20/bin/llvm-dis}
mkdir -p "$out"
xcrun --sdk macosx metal -std=metal3.1 -c rt-src/rt_intersect.metal -o "$out/rt_intersect.air"
"$dis" "$out/rt_intersect.air" -o "$out/rt_intersect.ll"
echo "rt_intersect: $(grep -c 'call .*@air\.\(intersect\|intersection\)' "$out/rt_intersect.ll") calls"
