#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 900
# NVENC, NVDEC, Optical Flow and OpenCL (tools/video_api_gpu.sh): they run on CUDA, so with --cuda and the yes of this boot
. "$(dirname "$0")/comun"
cuda_ok
X=$(cd "$(dirname "$0")/../../.." && pwd)
listas() { [ -x "$1/opencl_dylib_gpu" ] && [ -x "$1/video_api_gpu" ]; }
D=${NVG_VIDEO_API_DIR:-}
[ -n "$D" ] || for d in "$X/build" "$HOME"/xnu-nvg-work/*/build; do listas "$d" && { D=$d; break; }; done
if [ -z "$D" ] && [ -f "$X/tools/video_api_gpu.sh" ]; then   # CPU only: built once, with NVIDIA's files of any checkout
  nv=; for d in "$X"/vendor-local/620.85.02 "$HOME"/xnu-nvg-work/*/vendor-local/620.85.02; do [ -d "$d" ] && { nv=$d; break; }; done
  [ -n "$nv" ] && NVG_DRIVER_DIR=$nv bash "$X/tools/video_api_gpu.sh" build > "$1/compilar.txt" 2>&1 && D=$X/build
fi
[ -n "$D" ] && listas "$D" || { echo "sin preparar (tools/video_api_gpu.sh build)"; exit 2; }
for p in opencl_dylib_gpu video_api_gpu; do
  perl -e 'alarm 120; exec @ARGV' "$D/$p" || { echo "FAIL $p"; exit 1; }
done
