#!/bin/bash
# Build libvulkan.1.dylib (NVGGL's Vulkan entry for Zink) on the Mac. CPU only: nothing is loaded or run on the GPU.
#   gl/vkloader/build_macos.sh OUT_DIR
# Needs build/libnvg_ngi.dylib (bash native/build_ngi.sh --build-only). The result opens the NGI runtime of the process
# (it is the same runtime NVGMetal opens), so it only works where NGI works: a K1 boot.
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS only" >&2; exit 2; }
[ $# -eq 1 ] || { echo "usage: $0 OUT_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd)
OUT=$1; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
[ -f "$X/build/libnvg_ngi.dylib" ] || { echo "NVGGL_BUILD NO_NGI: run native/build_ngi.sh --build-only first" >&2; exit 2; }
arch=$(uname -m)
xcrun --sdk macosx clang -arch "$arch" -mmacosx-version-min=15.0 -std=c11 -O2 -g -Wall -Wextra -Werror -fvisibility=hidden \
    -I"$X/include" -dynamiclib -install_name @rpath/libvulkan.1.dylib -current_version 1.0.0 -compatibility_version 1.0.0 \
    "$here/nvg_gl_loader.c" "$here/nvg_gl_loader_ngi.c" -L"$X/build" -lnvg_ngi -Wl,-rpath,@loader_path -o "$OUT/libvulkan.1.dylib"
# only the six loader entry points may be exported
bad=$(nm -gU "$OUT/libvulkan.1.dylib" | awk '{print $3}' | grep -vE '^_(vkGetInstanceProcAddr|vkGetDeviceProcAddr|vkEnumerateInstanceVersion|vkEnumerateInstanceExtensionProperties|vkEnumerateInstanceLayerProperties|vkCreateInstance|nvg_gl_loader_[a-z_]+)$' || true)
[ -z "$bad" ] || { echo "NVGGL_BUILD UNEXPECTED_EXPORTS: $bad" >&2; exit 1; }
echo "NVGGL_BUILD PASS $OUT/libvulkan.1.dylib"
