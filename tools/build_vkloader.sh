#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/build_vkloader.sh: build the official Khronos Vulkan loader (GPL-3.0-only, unmodified) for G5b into
# build/vkloader/libvulkan.1.dylib. CPU only. Needs cmake and network to github.com (clones Vulkan-Loader; the headers come
# from vendor-local/Vulkan-Headers if present, else are cloned too). Same version as our headers.
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS only" >&2; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd)
TAG=v1.4.370
W=$X/build/vkloader-src; OUT=$X/build/vkloader
command -v cmake >/dev/null || { echo "VKLOADER_BUILD NO_CMAKE (MacPorts: port install cmake)" >&2; exit 2; }
mkdir -p "$W" "$OUT"
H=$X/vendor-local/Vulkan-Headers
if [ ! -f "$H/CMakeLists.txt" ]; then
    H=$W/Vulkan-Headers
    [ -d "$H" ] || git clone -q --depth 1 -b "$TAG" https://github.com/KhronosGroup/Vulkan-Headers "$H"
fi
cmake -S "$H" -B "$W/headers-build" -DCMAKE_INSTALL_PREFIX="$W/headers" >/dev/null
cmake --install "$W/headers-build" >/dev/null
[ -d "$W/Vulkan-Loader" ] || git clone -q --depth 1 -b "$TAG" https://github.com/KhronosGroup/Vulkan-Loader "$W/Vulkan-Loader"
cmake -S "$W/Vulkan-Loader" -B "$W/loader-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_PREFIX_PATH="$W/headers" -DBUILD_TESTS=OFF -DUPDATE_DEPS=OFF >/dev/null
cmake --build "$W/loader-build" --config Release -j "$(sysctl -n hw.ncpu)" >/dev/null
L=$(find "$W/loader-build" -name 'libvulkan.1.*.dylib' -type f | head -1)
[ -n "$L" ] || { echo "VKLOADER_BUILD FAIL: no libvulkan.1.*.dylib" >&2; exit 1; }
cp -f "$L" "$OUT/libvulkan.1.dylib"
nm -gU "$OUT/libvulkan.1.dylib" | grep '_vkGetInstanceProcAddr$' >/dev/null || { echo "VKLOADER_BUILD FAIL: no vkGetInstanceProcAddr" >&2; exit 1; }
echo "VKLOADER_BUILD PASS $OUT/libvulkan.1.dylib ($TAG, $(basename "$L"))"
