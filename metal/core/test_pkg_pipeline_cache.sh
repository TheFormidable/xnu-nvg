#!/bin/sh
# Package 7 "caché de pipelines" (metal/shader/nvg_shader_cache.c and its use in nvg_shader.c): host test with ASan and
# UBSan, then TSan (the cache is shared by threads that make pipelines). No GPU and no NVIDIA library: air2nvvm and
# NVIDIA's compiler are test doubles that count calls (test_shader_cache.c says what that does and does not prove).
# Run by test_core.sh and the CI.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-pcache-test.$$
cc=${CC:-cc}
trap 'rm -f "$out"' EXIT
if ! [ -r /usr/include/vulkan/vulkan_core.h ]; then
    echo "test_pkg_pipeline_cache skipped: no Vulkan headers"
    exit 0
fi
P=$root/research/nvvm_graphics/pb/payload/mesh
for san in address thread; do
    $cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -pthread -fsanitize=$san,undefined -fno-sanitize-recover=all \
        -fno-omit-frame-pointer -D_GNU_SOURCE -I"$root/native/inproc" -I"$here" -I"$root/research/nvvm_graphics/air2nvvm" \
        -I"$root/metal/shader" -o "$out" "$root/metal/shader/test_shader_cache.c" "$root/metal/shader/nvg_shader_cache.c" \
        "$root/metal/shader/nvg_shader_recipes.c" \
        "$root/metal/shader/nvg_shader.c" "$here/nvg_glvc_state.c" "$here/nvg_rules.c" "$here/nvg_sparse.c"
    "$out" "$P/mt.glvc" "$P/fp.glvc" || { echo "test_shader_cache ($san) FAIL"; exit 1; }
done
