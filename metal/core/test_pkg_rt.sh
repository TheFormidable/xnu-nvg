#!/bin/sh
# Host test of the ray tracing package (nvg_rt): acceleration structure builds, instances, compaction, refit, copy and the
# refusals, with ray queries on Mesa lavapipe (25+, which has VK_KHR_acceleration_structure and VK_KHR_ray_query), ASan/UBSan
# and the Khronos validation layer with synchronization validation (when installed). A device without those extensions
# says so and passes. Run by test_core.sh and the CI.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-rt-test.$$
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_rt skipped: no Vulkan loader"; exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_rt.c" "$here/nvg_rt.c" "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan -lm
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_rt FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
        cat "$out.log"; echo "test_rt FAIL: validation errors"; exit 1
    fi
    cat "$out.log"; echo "test_rt: validation and synchronization validation clean"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
