#!/bin/sh
# Builds nvgvideo_gpu (macOS x86_64 or Linux) into OUT_DIR. Run it on the K1 with the clips of gpu/corpus:
#   OUT_DIR/nvgvideo_gpu gpu/corpus/*.264 gpu/corpus/*.265
# usage: build_gpu.sh OUT_DIR [VULKAN_INCLUDE]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
v=$(cd "$here/.." && pwd)
root=$(cd "$v/../.." && pwd)
out=${1:?out dir}
vk=${2:-${NVG_VULKAN_INCLUDE:-$root/vendor-local/Vulkan-Headers/include}}
[ -r "$vk/vulkan/vulkan_core.h" ] || { echo "no Vulkan headers at $vk"; exit 1; }
mkdir -p "$out"
arch=; [ "$(uname)" = Darwin ] && arch="-arch x86_64"
cc $arch -std=gnu11 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -I"$v" -I"$vk" -o "$out/nvgvideo_gpu" \
    "$here/nvgvideo_gpu.c" "$v/nvg_video.c" "$v/nvg_vdec.c" "$v/nvg_vdec_session.c" "$v/nvg_vdec_pic.c" "$v/nvg_vdec_frame.c" "$v/nvg_vdec_read.c" "$v/nvg_vdec_probe.c" "$v/nvg_venc.c" "$v/nvg_venc_params.c" "$v/nvg_venc_frame.c" "$v/nvg_nal.c" "$v/nvg_h264.c" "$v/nvg_hevc.c" "$v/nvg_dpb.c" \
    "$v/nvg_av1.c" "$v/nvg_vp9.c" "$v/nvg_fdpb.c" -lpthread -lm
echo "BUILD PASS $out/nvgvideo_gpu"
