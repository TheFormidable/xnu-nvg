#!/bin/sh
# Host tests of the indirect command buffers (nvg_icb): render and compute ICBs, inherited state, ranges,
# blit reset/copy/optimize, refusals and CPU writes after encoding, on Mesa lavapipe with ASan/UBSan and the
# Khronos validation layer with synchronization validation (when installed). Run by test_core.sh and the CI.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-icb-test.$$
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_icb skipped: no Vulkan loader"; exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_icb.c" "$here/nvg_icb.c" "$here/nvg_render.c" "$here/nvg_render_fmt.c" "$here/nvg_texture.c" "$here/nvg_texture_blit.c" "$here/nvg_texture_fmt.c" "$here/nvg_sampler.c" "$here/nvg_heap.c" "$here/nvg_args.c" \
    "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_sync.c" -lvulkan -lm
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_icb FAIL"; exit 1; }
    if grep -q "Validation Error\|SYNC-HAZARD" "$out.log"; then
        cat "$out.log"; echo "test_icb FAIL: validation errors"; exit 1
    fi
    grep "test_icb" "$out.log"; echo "test_icb: validation and synchronization validation clean"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
