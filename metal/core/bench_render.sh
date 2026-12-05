#!/bin/sh
# CPU cost per draw of nvg_render's encoder (D3, WindowServer's composition: hundreds of draws a frame), optimized and
# without sanitizers or validation layers, on Mesa lavapipe: test_render.c built with -DNVG_RENDER_BENCH. Prints the
# "encode cost per draw" line; the tests run too (failures fail the script).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
cc=${CC:-cc}
out=${TMPDIR:-/tmp}/nvg-render-bench.$$
trap 'rm -f "$out"' EXIT
$cc -std=c11 -O2 -DNDEBUG -DNVG_RENDER_BENCH -pthread -o "$out" "$here/test_render.c" "$here/nvg_render.c" "$here/nvg_render_fmt.c" \
    "$here/nvg_device.c" "$here/nvg_queue.c" "$here/nvg_exec.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_sync.c" -lvulkan -lm
"$out" | grep "test_render: \(encode\|[0-9]* checks\)"
