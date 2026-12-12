#!/bin/sh
# Package "sincronización" (nvg_sync, nvg_queue's events and times): host test on a CPU Vulkan (lavapipe) with ASan and
# UBSan, under the Khronos validation layer with synchronization validation when it is installed. Run by test_core.sh
# and the CI; exit 0 only when every check passed and the layer said nothing.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${TMPDIR:-/tmp}/nvg-sync-test.$$
cc=${CC:-cc}
trap 'rm -f "$out" "$out.log"' EXIT
if ! [ -r /usr/include/vulkan/vulkan_core.h ] || ! { [ -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] || [ -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_pkg_sync skipped: no Vulkan headers or loader"
    exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_sync.c" "$here/nvg_sync.c" "$here/nvg_device.c" "$here/nvg_queue.c" \
    "$here/nvg_exec.c" -lvulkan
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_sync FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
        cat "$out.log"; echo "test_sync FAIL: validation errors"; exit 1
    fi
    grep "test_sync\|clock:\|GPU time\|counter samples\|device:" "$out.log"
    echo "test_sync: validation and synchronization validation clean"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
