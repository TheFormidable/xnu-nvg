#!/bin/bash
# research/webgl/msl/run.sh BUNDLE [TAG] : the render pipelines Brave saw refused in K1 0646 (r0: BGRA8 + D32S8 x4,
# r1: BGRA8 + D16 x1, r2: BGRA8 + D16 x1, another fragment), from their MSL, on NVGMetal.bundle by path, each again
# with no depth and 1 sample; NVGMetal's refusal dumps in runs/TAG/dump. Builds nvgmetal_msl first. GPU window only.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd); M=$X/research/webgl/msl
B=${1:?NVGMetal.bundle}; T=${2:-msl}; D=$M/runs/$T; mkdir -p "$D/dump" "$X/build"
clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit "$X/metal/frontal/tools/nvgmetal_msl.m" -o "$X/build/nvgmetal_msl" || exit 2
one() { echo "== $*"; env NVG_S3_DUMP_REFUSED="$D/dump" "$X/build/nvgmetal_msl" "$B" "$M/$1.vert.metal" "$M/$1.frag.metal" 80 "$2" "$3" "$4" 2>&1 | tail -3; }
one r0 260 260 4; one r0 0 0 1; one r0 0 0 4; one r0 252 0 1
one r1 250 0 1; one r1 0 0 1; one r1 252 0 1
one r2 250 0 1; one r2 0 0 1
ls "$D/dump" | head -40
