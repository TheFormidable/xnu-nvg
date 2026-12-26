#!/bin/sh
# Host tests of the presentation package (NVGMetal package 4): nvg_present on lavapipe with ASan/UBSan and, when
# installed, the validation layer with synchronization validation. Run by test_core.sh and the CI. Exit 0 only when
# every check passed.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-present-test.$$
cc=${CC:-cc}
trap 'rm -f "$out" "$out.log" "$out.x" "$out.x.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_pkg_present skipped: no Vulkan headers or loader"; exit 0
fi
# the textures package's sources once it is merged; until then the test's own two texture functions
tex="$here/test_present_texture.c"
[ -e "$here/nvg_texture.c" ] && tex="$here/nvg_texture.c $here/nvg_texture_blit.c $here/nvg_texture_fmt.c $here/nvg_sampler.c $here/nvg_heap.c"
[ -e "$here/nvg_args.c" ] && tex="$tex $here/nvg_args.c"   # samplers and heaps register in the argument heap
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out" "$here/test_present.c" "$here/nvg_present.c" "$here/nvg_present_p3.c" "$here/nvg_present_fmt.c" $tex \
    "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_present FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then cat "$out.log"; echo "test_present FAIL: validation errors"; exit 1; fi
    grep "^test_present" "$out.log"; echo "test_present: validation and synchronization validation clean"
    # P3 with the CPU copies (NVG_P3_DIRECT=0): the route the driver falls back to when it cannot import the pages
    NVG_P3_DIRECT=0 LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_present (NVG_P3_DIRECT=0) FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then cat "$out.log"; echo "test_present (NVG_P3_DIRECT=0) FAIL: validation errors"; exit 1; fi
    grep "^test_present.*checks" "$out.log" | sed 's/^/NVG_P3_DIRECT=0 /'
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
    NVG_P3_DIRECT=0 LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
# B5 on a driver that gives the handle values of freed memory out again (as NVIDIA's does): without the validation
# layer, whose handles are its own counters and never come twice
LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out" reuse > "$out.log" 2>&1 || { cat "$out.log"; echo "test_present reuse FAIL"; exit 1; }
grep "^test_present reuse\|^nvg: rebuild: .* textures on imports\|^nvg: .* new memories had" "$out.log"

# two processes on one plane: an app's GPU write and WindowServer's read (D1)
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out.x" "$here/test_present_xproc.c" "$here/nvg_present.c" "$here/nvg_present_p3.c" "$here/nvg_present_fmt.c" $tex \
    "$here/nvg_sync.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out.x" > "$out.x.log" 2>&1 || { cat "$out.x.log"; echo "test_present_xproc FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.x.log" | grep -qv "04611"; then cat "$out.x.log"; echo "test_present_xproc FAIL: validation errors"; exit 1; fi
    grep "^test_present_xproc" "$out.x.log" | grep -v "log:"; echo "test_present_xproc: validation and synchronization validation clean"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out.x"
fi
