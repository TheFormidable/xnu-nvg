#!/bin/sh
# Texture buffers (MTLTextureTypeTextureBuffer, NVG_TEXEL_BUFFER=1): host test on a CPU Vulkan implementation
# (lavapipe through the Khronos loader), with ASan/UBSan and, when installed, the validation layer with
# synchronization validation: any "Validation Error" or "SYNC-HAZARD" fails the run. Without a Vulkan loader the test
# says so and passes. Run by test_core.sh; runs alone too.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-texel-test.$$
cc=${CC:-cc}
if ! [ -r /usr/include/vulkan/vulkan_core.h ] || ! { [ -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] || [ -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    echo "test_texel skipped: no Vulkan loader"; exit 0
fi
src="$here/test_texel.c $here/nvg_texture.c $here/nvg_texture_blit.c $here/nvg_texture_fmt.c $here/nvg_sampler.c $here/nvg_heap.c
     $here/nvg_rules.c $here/nvg_sparse.c $here/nvg_device.c $here/nvg_queue.c $here/nvg_exec.c"
# also against package "argumentos" (set 2 heap indices) when its nvg_args.c is in the tree
[ -e "$here/nvg_args.c" ] && src="$src $here/nvg_args.c -DTEST_WITH_ARGS"
# shellcheck disable=SC2086
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -I"$root/include" -o "$out" $src -lvulkan
trap 'rm -f "$out" "$out.log"' EXIT
export LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0
if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
        "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "test_texel FAIL"; exit 1; }
    # VUID-VkWriteDescriptorSet-dstSet-04611 is ignored: the validation layer (1.3.275 up to 1.4.321 at least) looks up
    # pMutableDescriptorTypeLists by binding NUMBER (DescriptorSetLayoutDef::IsTypeMutable(type, dstBinding)) where the
    # spec indexes them like pBindings; binding 480 (NVG_BIND_STORAGE_FIRST) lies past the 289 lists -> "no Mutable Type
    # list". Later layers map the number to its index first (GetIndexFromBinding). Our lists are right.
    if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then
        cat "$out.log"; echo "test_texel FAIL: validation errors"; exit 1
    fi
    grep "test_texel" "$out.log"
    echo "test_texel: validation and synchronization validation clean"
else
    "$out"
fi
