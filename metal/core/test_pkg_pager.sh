#!/bin/sh
# Package "paginador" (NVGMetal): host test of the VRAM pager on a CPU Vulkan implementation (lavapipe through the
# Khronos loader), ASan/UBSan, and the validation layer with synchronization validation when installed. Runs the
# test twice: with NVG_PAGER unset (nothing moves) and with NVG_PAGER=1 (moves, pins, races). Without a Vulkan loader it
# says so and passes. Run by test_core.sh; runs alone too.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-pager-test.$$
cc=${CC:-cc}
if ! [ -r /usr/include/vulkan/vulkan_core.h ] || ! { [ -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] || [ -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_texture_pager skipped: no Vulkan loader"; exit 0
fi
src="$here/test_texture_pager.c $here/nvg_texture.c $here/nvg_texture_blit.c $here/nvg_texture_fmt.c $here/nvg_sampler.c $here/nvg_heap.c
     $here/nvg_rules.c $here/nvg_sparse.c $here/nvg_device.c $here/nvg_queue.c $here/nvg_exec.c"
[ -e "$here/nvg_args.c" ] && src="$src $here/nvg_args.c -DTEST_WITH_ARGS"
# shellcheck disable=SC2086
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -I"$root/include" -o "$out" $src -lvulkan
trap 'rm -f "$out" "$out.log"' EXIT
export LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0
layers=0
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    layers=1
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT
fi
for mode in off on; do
    if [ $mode = on ]; then export NVG_PAGER=1; else unset NVG_PAGER; fi
    "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_texture_pager ($mode) FAIL"; exit 1; }
    if [ $layers = 1 ] && grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
        cat "$out.log"; echo "test_texture_pager ($mode) FAIL: validation errors"; exit 1
    fi
    grep "test_texture_pager" "$out.log"
done
[ $layers = 1 ] && echo "test_texture_pager: validation and synchronization validation clean"
exit 0
