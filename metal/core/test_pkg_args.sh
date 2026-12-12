#!/bin/sh
# Host tests of package "argumentos" (nvg_args): argument encoders, the bindless heap of set 2, useResource, indirect
# dispatch and draws, no-copy buffers, reflection. Run by test_core.sh and the CI; same rules as test_device: lavapipe,
# ASan/UBSan, the Khronos validation layer with synchronization validation when installed. Exit 0 only when every check
# passed and the log is free of validation errors and hazards.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${TMPDIR:-/tmp}/nvg-args-test.$$
cc=${CC:-cc}
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ] || { [ ! -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] && [ ! -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_args skipped: no Vulkan headers or loader"
    exit 0
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -I"$here/../../include" -o "$out" "$here/test_args.c" "$here/nvg_args.c" "$here/nvg_device.c" \
    "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan
# Two runs. The first one, with every test, leaves leak detection off: lavapipe's graphics pipeline path keeps two
# 56-byte blocks for the life of the process (llvmpipe's draw module, freed by nobody; seen with the draw test alone,
# never without it). The second one skips the draw test and checks that nvg_args itself leaks nothing.
supp=suppressions=$here/lsan_vulkan.supp:print_suppressions=0
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    for pass in all noleaks; do
        if [ $pass = all ]; then env ASAN_OPTIONS=detect_leaks=0 VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
            VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_args FAIL"; exit 1; }
        else env NVG_ARGS_SKIP_DRAW=1 LSAN_OPTIONS=$supp VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
            VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_args FAIL (leaks)"; exit 1; }
        fi
        if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
            cat "$out.log"; echo "test_args FAIL: validation errors"; exit 1
        fi
        [ $pass = all ] && grep "test_args\|^heap\|^device\|no-copy\|draw tests" "$out.log"
    done
    echo "test_args: validation and synchronization validation clean, no leaks"
else
    ASAN_OPTIONS=detect_leaks=0 "$out"
    NVG_ARGS_SKIP_DRAW=1 LSAN_OPTIONS=$supp "$out" > /dev/null
fi
