#!/bin/sh
# CPU cost per command buffer on WindowServer's path (bench_frame.c), on Mesa lavapipe. -O2, no sanitizers: what it
# measures is nvg-core's cost. Not a test (no pass/fail): compare its numbers before and after a change on one machine.
#   sh bench_frame.sh [frames]       (default 2000)
#   sh bench_frame.sh --check        50 frames under ASan/UBSan and the validation layer (when installed), then the last
#                                    frame's pixels and the Vulkan calls per frame (test_pkg_frame.sh)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-bench-frame.$$
trap 'rm -f "$out" "$out.log"' EXIT
if [ ! -r /usr/include/vulkan/vulkan_core.h ]; then echo "bench_frame skipped: no Vulkan headers"; exit 0; fi
src="$here/bench_frame.c $here/nvg_render.c $here/nvg_render_fmt.c $here/nvg_texture.c $here/nvg_texture_blit.c
     $here/nvg_texture_fmt.c $here/nvg_sampler.c $here/nvg_heap.c $here/nvg_args.c $here/nvg_device.c $here/nvg_queue.c
     $here/nvg_exec.c $here/nvg_rules.c $here/nvg_sparse.c $here/nvg_sync.c"
wrap="-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=pthread_mutex_lock,--wrap=pthread_create"
if [ "${1:-}" = "--check" ]; then
    # shellcheck disable=SC2086
    $cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
        -fno-omit-frame-pointer $wrap -o "$out" $src -lvulkan -lm
    if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
        LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
        VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
            "$out" --check > "$out.log" 2>&1 || { cat "$out.log"; echo "bench_frame --check FAIL"; exit 1; }
        if grep "Validation Error\|SYNC-HAZARD" "$out.log" | grep -qv "04611"; then cat "$out.log"; echo "bench_frame --check FAIL: validation"; exit 1; fi
        grep "bench_frame --check" "$out.log"; echo "bench_frame --check: validation and synchronization validation clean"
    else
        LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out" --check
    fi
    exit 0
fi
# shellcheck disable=SC2086
$cc -std=c11 -O2 -g -DNDEBUG -Wall -Wextra -Werror -pedantic -pthread $wrap -o "$out" $src -lvulkan -lm
"$out" "${1:-2000}"
