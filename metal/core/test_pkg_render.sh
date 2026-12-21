#!/bin/sh
# Host tests of the render package (nvg_render): a triangle, depth, blending, stencil, MSAA resolve, instancing,
# indexed strips, memoryBarrier segments, fences and counter samples inside the pass, parallel sub-encoders, texture sampling and the refusals, on Mesa lavapipe with ASan/UBSan and the
# Khronos validation layer with synchronization validation (when installed). Run by test_core.sh and the CI.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-render-test.$$
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_render skipped: no Vulkan loader"; exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_render.c" "$here/nvg_render.c" "$here/nvg_render_fmt.c" \
    "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_sync.c" -lvulkan -lm
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_render FAIL"; exit 1; }
    # the one deliberate hazard: t_texture samples a texture that is the pass's own attachment (both in GENERAL, as Metal lets an
    # app do, K1 24H241 18:03); synchronization validation reports its store as a write after the sampled read
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -v "04611" | grep -v "SYNC-HAZARD-WRITE-AFTER-READ.*vkCmdEndRendering(): pColorAttachments.*prior_usage: SYNC_FRAGMENT_SHADER_SHADER_SAMPLED_READ" | grep -q .; then
        cat "$out.log"; echo "test_render FAIL: validation errors"; exit 1
    fi
    grep "test_render" "$out.log"; echo "test_render: validation and synchronization validation clean"
    # again with the mesh stage in the graphics layout (Metal 3 mesh pipelines)
    NVG_MESH=1 LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_render (NVG_MESH=1) FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -v "04611" | grep -v "SYNC-HAZARD-WRITE-AFTER-READ.*vkCmdEndRendering(): pColorAttachments.*prior_usage: SYNC_FRAGMENT_SHADER_SHADER_SAMPLED_READ" | grep -q .; then
        cat "$out.log"; echo "test_render (NVG_MESH=1) FAIL: validation errors"; exit 1
    fi
    grep "test_render: mesh\|checks," "$out.log" | sed "s/^/NVG_MESH=1 /"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
