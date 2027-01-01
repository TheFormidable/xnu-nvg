#!/bin/sh
# Host tests of nvg-core (Linux or macOS, no GPU). Run from anywhere.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-core-test.$$
cc=${CC:-cc}
trap 'rm -f "$out"' EXIT
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.heap" "$here/test_heap_math.c"
"$out.heap"
rm -f "$out.heap"
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$here" -o "$out.independent" "$here/test_independent_helpers.c"
"$out.independent"
rm -f "$out.independent"
if [ -r /usr/include/vulkan/vulkan_core.h ]; then
    python3 -I "$here/gen_formats.py" --check
else
    echo "gen_formats.py --check skipped: no vulkan_core.h"
fi
# the bundle's measured layouts are consistent with their rules (fingerprints), the fixed ones and the tessellation ones (pb50/pb51)
python3 -I "$root/shader/nvvm_graphics/tools/check_layout_data.py" "$root/metal/frontal"
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out" "$here/test_core.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_glvc_state.c"
"$out" "$root/metal/caps/sparse-formats-620.70.06.txt" "$root/metal/caps/glvc-state-pb32.txt" "$root/shader/nvvm_graphics/interpose/dp-templates"
# glvc_state_tool (the cloud's command for nvg_glvc_with_state): builds, and an object stage's keys leave pb37's task GLVC as it is
$cc -std=c11 -O1 -Wall -Wextra -Werror -pedantic -o "$out.tool" "$here/glvc_state_tool.c" "$here/nvg_glvc_state.c" "$here/nvg_rules.c" "$here/nvg_sparse.c"
g=$root/shader/nvvm_graphics/pb/payload/blobs/tk-0.glvc
"$out.tool" "$g" "$out.glvc" object > /dev/null && cmp -s "$g" "$out.glvc" && echo "glvc_state_tool PASS" || { echo "glvc_state_tool FAIL"; rm -f "$out.tool" "$out.glvc"; exit 1; }
rm -f "$out.tool" "$out.glvc"
# the soft VRAM gate policy
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.vg" "$here/test_vramgate.c" && "$out.vg" || { rm -f "$out.vg"; exit 1; }
rm -f "$out.vg"
# the placement chain of images and buffers (nvg_place.h)
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.pl" "$here/test_place.c" && "$out.pl" > /dev/null && echo "test_place PASS" || { echo "test_place FAIL"; rm -f "$out.pl"; exit 1; }
out=$(mktemp); $cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -o "$out" "$here/test_trust.c" && "$out" > /dev/null && echo "test_trust PASS" || { echo "test_trust FAIL"; rm -f "$out"; exit 1; }
rm -f "$out"
rm -f "$out.pl"
# M32: the frame-rate limiter (setting and pacing)
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.fl" "$here/test_fps_limit.c" && "$out.fl" || { rm -f "$out.fl"; exit 1; }
rm -f "$out.fl"
# frame times for the on-screen panel
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.fs" "$here/test_frame_stats.c" && "$out.fs" || { rm -f "$out.fs"; exit 1; }
rm -f "$out.fs"
# M33: Game Mode queue priority (which processes ask the driver for a high-priority queue)
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.gp" "$here/test_game_priority.c" && "$out.gp" || { rm -f "$out.gp"; exit 1; }
rm -f "$out.gp"
# the unified memory manager policy (working set from the driver's budget, the allocator's pool of empty blocks)
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.mm" "$here/test_memmgr.c" && "$out.mm" || { rm -f "$out.mm"; exit 1; }
rm -f "$out.mm"
# the texture recycle cache
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.rc" "$here/test_texrc.c" && "$out.rc" > /dev/null && echo "test_texrc PASS" || { echo "test_texrc FAIL"; rm -f "$out.rc"; exit 1; }
rm -f "$out.rc"
# execution model (NVGMetal M3): resource ids, hazards, allocator
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.exec" "$here/test_exec.c" "$here/nvg_exec.c"
"$out.exec"; rm -f "$out.exec"
# the copy-once rule for no-copy ranges (nvg_sealed.h): synthetic regions, and this process's own mappings on a Mac
$cc -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out.seal" "$here/test_sealed.c" && "$out.seal" || { rm -f "$out.seal"; exit 1; }
rm -f "$out.seal"
# Metal library containers (NVGMetal M3): synthetic fixture; pass real .metallib paths to test_metallib by hand
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-sanitize-recover=all \
    -fno-omit-frame-pointer -o "$out.mtlb" "$here/test_metallib.c" "$here/nvg_metallib.c"
"$out.mtlb"; rm -f "$out.mtlb"
# NGX for MetalFX (nvg_ngx.c): loading and conventions against a double of the guest module
if [ -r /usr/include/vulkan/vulkan_core.h ]; then
    $cc -std=c11 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
        -o "$out.ngx" "$here/test_ngx.c" "$here/nvg_ngx.c" "$here/test_ngx_stubs.c" && "$out.ngx" || { rm -f "$out.ngx"; exit 1; }
    rm -f "$out.ngx"
fi
# queues and command buffers (NVGMetal M3), against a double of the Vulkan entry points; ASan, then TSan
if [ -r /usr/include/vulkan/vulkan_core.h ]; then
    for san in address thread; do
        $cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=$san,undefined -fno-sanitize-recover=all \
            -fno-omit-frame-pointer -o "$out.queue" "$here/test_queue.c" "$here/nvg_queue.c" "$here/nvg_exec.c"
        "$out.queue"; rm -f "$out.queue"
    done
else
    echo "test_queue skipped: no vulkan_core.h"
fi
# device layer (NVGMetal M3) on a CPU Vulkan implementation through the Khronos loader (the test's choice; NVGMetal
# uses the driver's own vkGetInstanceProcAddr). With the validation layer installed, any validation or
# synchronization error fails the run. Without a Vulkan 1.3 device the test says so and passes.
if [ -r /usr/include/vulkan/vulkan_core.h ] && { [ -e /usr/lib/x86_64-linux-gnu/libvulkan.so ] || [ -e /usr/lib/aarch64-linux-gnu/libvulkan.so ]; }; then
    $cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
        -fno-omit-frame-pointer -o "$out.device" "$here/test_device.c" "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" -lvulkan
    if [ -r /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
        LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 \
        VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
            "$out.device" > "$out.device.log" 2>&1 || { cat "$out.device.log"; rm -f "$out.device" "$out.device.log"; exit 1; }
        if grep "Validation Error\|SYNC-HAZARD" "$out.device.log" | grep -qv "04611"; then
            cat "$out.device.log"; echo "test_device FAIL: validation errors"; rm -f "$out.device" "$out.device.log"; exit 1
        fi
        grep "test_device" "$out.device.log"; echo "test_device: validation and synchronization validation clean"
        rm -f "$out.device.log"
    else
        LSAN_OPTIONS=suppressions=$here/lsan_vulkan.supp:print_suppressions=0 "$out.device"
    fi
    rm -f "$out.device"
else
    echo "test_device skipped: no Vulkan loader"
fi
# NVGMetal frontal, C side: compiles (it runs only on the Mac, with the runtime)
fi_="-I$root/include -I$here -I$root/metal/shader -I$root/native/inproc -I$root/shader/nvvm_graphics/air2nvvm -I$root/metal/frontal"
if [ -r /usr/include/vulkan/vulkan_core.h ]; then
    for f in "$root/metal/frontal/nvg_frontal.c" "$root/metal/frontal/nvg_frontal_rt.c"; do
        $cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-missing-field-initializers -fsyntax-only $fi_ "$f"
    done
    echo "nvg_frontal: compiles"
fi

# MetalFX -> NGX translation (2508c38b:docs/historico/diseno/13-puente-metalfx-ngx.md): host only, nothing here is validated on the card.
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out" "$here/test_mfx.c" "$here/nvg_mfx.c" "$here/nvg_rules.c" -lm
"$out"

# the packages of the parallel build: each adds metal/core/test_pkg_<package>.sh (same rules as test_device: lavapipe,
# ASan/UBSan, the validation layer with synchronization validation when installed; exit 0 only when every check passed)
for t in "$here"/test_pkg_*.sh; do
    [ -e "$t" ] || continue
    sh "$t" || { echo "$(basename "$t") FAIL"; exit 1; }
done

# MTLFunction vertexAttributes / stageInputAttributes (SEL-001): air2nvvm_vertex_attributes on the translator's fixtures
# (libair2nvvm needs LLVM 20 or later; skipped without it)
lc=${LLVM_CONFIG:-$(command -v llvm-config-20 || true)}
if [ -n "$lc" ] && [ "$($lc --version | cut -d. -f1)" -ge 20 ] 2>/dev/null; then
    sh "$root/shader/nvvm_graphics/tools/check_vertex_attributes.sh" "$lc" 2>/dev/null | grep "test_vertex_attrs" \
        | tee "$out.va" && grep -q " 0 failures" "$out.va" || { rm -f "$out.va"; echo "test_vertex_attrs FAIL"; exit 1; }
    rm -f "$out.va"
else
    echo "test_vertex_attrs skipped: no LLVM 20"
fi
# threadgroup records: offsets and the element stride of 8/16-bit arrays (nvg_shared_place.h)
$cc -std=c11 -O1 -Wall -Wextra -Werror -o "$out.sp" "$root/metal/shader/test_shared_place.c"
"$out.sp"
rm -f "$out.sp"
# a shader compile that never returns ends in an error, and the next one still runs (nvg_s3_compile.c, fake compiler)
$cc -std=c11 -O1 -Wall -Wextra -Werror -o "$out.watch" "$root/native/inproc/test_s3_watch.c" \
    "$root/native/inproc/nvg_s3_compile.c" "$root/native/inproc/nvg_s3_blob.c" -lpthread
"$out.watch"
rm -f "$out.watch"
