#!/bin/sh
# Host test of nvg_render's framebuffer fetch ([[color(n)]]) by copies: test_fetch.c on Mesa lavapipe with ASan/UBSan and the
# Khronos validation layer with synchronization validation (when installed). Run by test_core.sh and the CI.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-render-test.$$
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_fetch skipped: no Vulkan loader"; exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_fetch.c" "$here/nvg_render.c" "$here/nvg_render_fmt.c" "$here/nvg_texture.c" "$here/nvg_texture_blit.c" "$here/nvg_texture_fmt.c" "$here/nvg_sampler.c" "$here/nvg_heap.c" "$here/nvg_args.c" \
    "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_sync.c" -lvulkan -lm
# both ways: by copies (default) and without copies (NVG_FETCH_LOCAL=1: feedback loop + dynamic_rendering_local_read, when the
# device has them; the barrier inside the pass needs validation layers that know local_read, 1.3.280 or later)
layer=/usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json
[ -n "${VK_LAYER_PATH:-}" ] && [ -r "$VK_LAYER_PATH/VkLayer_khronos_validation.json" ] && layer=$VK_LAYER_PATH/VkLayer_khronos_validation.json
layer_patch=$(sed -n 's/.*"api_version": *"1\.[34]\.\([0-9]*\)".*/\1/p' "$layer" 2>/dev/null | head -1)
layer_minor=$(sed -n 's/.*"api_version": *"1\.\([34]\)\..*/\1/p' "$layer" 2>/dev/null | head -1)
for local in 0 1; do
validate=1
[ -r "$layer" ] || validate=0
if [ "$local" = 1 ] && [ "${layer_minor:-3}" = 3 ] && [ "${layer_patch:-0}" -lt 290 ]; then
    validate=0; echo "test_fetch: the validation layer ($layer, 1.$layer_minor.$layer_patch) predates local_read: without copies checked by pixels only"
fi
if [ "$validate" = 1 ]; then
    NVG_FETCH_LOCAL=$local LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_fetch FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -v "04611" | grep -q .; then
        cat "$out.log"; echo "test_fetch FAIL: validation errors"; exit 1
    fi
    grep "test_fetch" "$out.log"; echo "test_fetch: validation and synchronization validation clean"
else
    NVG_FETCH_LOCAL=$local LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
done
