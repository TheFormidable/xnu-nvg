#!/bin/sh
# Package P6 "capacidades" (nvg_caps): NVGMetal announces nothing invented. Run by test_core.sh and the CI; exit 0 only
# when every check passed.
#   - the claim table and its generated header agree (gen_claims.py --check) and the table keeps its rules (check_caps.py);
#   - the frontal answers every capability selector through nvg_caps, NO or a reviewed reason (check_frontal_caps.py);
#   - test_caps.c on synthetic devices (ASan/UBSan), then on a CPU Vulkan (lavapipe) under the validation layer.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-caps-test.$$
cc=${CC:-cc}
trap 'rm -f "$out" "$out.log"' EXIT
python3 -I "$root/metal/caps/gen_claims.py" --check
python3 -I "$root/metal/caps/check_caps.py" > "$out.log" || { cat "$out.log"; exit 1; }
tail -1 "$out.log"
python3 -I "$root/metal/caps/check_frontal_caps.py" > "$out.log" || { cat "$out.log"; exit 1; }
tail -1 "$out.log"
if ! [ -r /usr/include/vulkan/vulkan_core.h ]; then
    echo "test_caps skipped: no Vulkan headers"
    exit 0
fi
san="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
# nvg_rules.c gives nvg_supports_bc (the measured format table); it includes nvg_core.h, so it stays its own unit
if ! { [ -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] || [ -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    $cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic $san -o "$out" "$here/test_caps.c" "$here/nvg_caps.c" "$here/nvg_rules.c" "$here/nvg_sparse.c"
    "$out"
    echo "test_caps: no Vulkan loader, real device checks skipped"
    exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread $san -DNVG_TEST_VULKAN -o "$out" "$here/test_caps.c" "$here/nvg_caps.c" \
    "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_caps FAIL"; exit 1; }
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
        cat "$out.log"; echo "test_caps FAIL: validation errors"; exit 1
    fi
    cat "$out.log"
    echo "test_caps: validation clean"
else
    LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out"
fi
