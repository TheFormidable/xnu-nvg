#!/bin/bash
# research/webgl/msl/run.sh BUNDLE [TAG [cold]] : the render pipelines Brave saw refused in K1 0646 (r0: BGRA8 + D32S8 x4,
# r1: BGRA8 + D16 x1, r2: BGRA8 + D16 x1, another fragment), from their MSL, on NVGMetal.bundle by path, each again
# with no depth and 1 sample; NVGMetal's refusal dumps in runs/TAG/dump. Builds nvgmetal_msl first. GPU window only.
# Third argument "cold": the driver's shader disk cache off (__GL_SHADER_DISK_CACHE=0), every donor compiled cold, as in a sandboxed browser.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd); M=$X/research/webgl/msl
B=${1:?NVGMetal.bundle}; T=${2:-msl}; COLD=; [ "${3:-}" = cold ] && COLD=1; D=$M/runs/$T; mkdir -p "$D/dump" "$X/build"
clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit "$X/metal/frontal/tools/nvgmetal_msl.m" -o "$X/build/nvgmetal_msl" || exit 2
one() { local v=$1 f=$1; case $1 in *+*) v=${1%+*}; f=${1#*+};; esac
  echo "== $*"; env NVG_S3_DUMP_REFUSED="$D/dump" ${COLD:+__GL_SHADER_DISK_CACHE=0} "$X/build/nvgmetal_msl" "$B" "$M/$v.vert.metal" "$M/$f.frag.metal" 80 "$2" "$3" "$4" 2>&1 | grep -E "^(pipeline|NVGMETAL_MSL|NVG_S3_COLD)" | cut -c1-900; }
one r0 260 260 4; one r0 0 0 1; one r0 0 0 4; one r0 252 0 1
one r1 250 0 1; one r1 0 0 1; one r1 252 0 1
one r2 250 0 1; one r2 0 0 1
# bisection: each stage of a refused pipeline with a trivial one of the same interface (VERT+FRAG)
one r2+tf2 0 0 1; one tv2+r2 0 0 1; one tv2+tf2 0 0 1
one r1+tf1 0 0 1; one tv1+r1 0 0 1; one tv1+tf1 0 0 1
one tv3+tf3 0 0 1; one tv4+tf4 0 0 1; one tv5+tf5 0 0 1
ls "$D/dump" | head -40
