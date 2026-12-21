#!/bin/sh
# WindowServer's frame on the host (bench_frame.c --check): 50 compositor command buffers (20 draws, 10 textures) under
# ASan/UBSan, the Khronos validation layer and synchronization validation, then the last frame's pixels (argument sets
# reused by content bind the right textures) and the Vulkan calls per frame (sets, updates, binds). Run by test_core.sh.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_frame skipped: no Vulkan loader"; exit 0
fi
sh "$here/bench_frame.sh" --check
