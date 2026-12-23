#!/bin/sh
# Builds NVGVideoDecoder.bundle (macOS, x86_64) into OUT_DIR. Installs nothing: copying it to /Library/Video/Plug-Ins is
# Isaac's step, and VideoToolbox offers it only when the IORegistry has NVGVideoDecode (Info.plist.template).
# usage: build_vtplugin.sh OUT_DIR [VULKAN_INCLUDE]
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
out=${1:?out dir}
vk=${2:-${NVG_VULKAN_INCLUDE:-$root/vendor-local/Vulkan-Headers/include}}
[ -r "$vk/vulkan/vulkan_core.h" ] || { echo "no Vulkan headers at $vk"; exit 1; }
b=$out/NVGVideoDecoder.bundle
rm -rf "$b"; mkdir -p "$b/Contents/MacOS"
cp "$here/Info.plist.template" "$b/Contents/Info.plist"
v=$here/..
clang -arch x86_64 -bundle -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -fvisibility=hidden \
    -I"$v" -I"$vk" -o "$b/Contents/MacOS/NVGVideoDecoder" \
    "$here/NVGVideoDecoder.c" "$here/NVGVideoEncoder.c" "$v/nvg_vtenc.c" "$v/nvg_vt.c" "$v/nvg_video.c" "$v/nvg_vdec.c" "$v/nvg_vdec_session.c" "$v/nvg_vdec_pic.c" "$v/nvg_vdec_frame.c" "$v/nvg_vdec_read.c" "$v/nvg_vdec_probe.c" "$v/nvg_nal.c" "$v/nvg_h264.c" "$v/nvg_hevc.c" "$v/nvg_dpb.c" "$v/nvg_venc.c" "$v/nvg_venc_params.c" "$v/nvg_venc_frame.c" "$v/nvg_av1.c" "$v/nvg_vp9.c" "$v/nvg_fdpb.c" \
    -Wl,-no_fixup_chains -framework CoreFoundation -framework CoreMedia -framework CoreVideo -framework VideoToolbox
codesign -f -s - "$b"
nm -gU "$b/Contents/MacOS/NVGVideoDecoder" | grep -q _NVGVideoEncoder_Register && echo "BUILD PASS $b"
