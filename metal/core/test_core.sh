#!/bin/sh
# Host tests of nvg-core (Linux or macOS, no GPU). Run from anywhere.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-core-test.$$
cc=${CC:-cc}
trap 'rm -f "$out"' EXIT
if [ -r /usr/include/vulkan/vulkan_core.h ]; then
    python3 -I "$here/gen_formats.py" --check
else
    echo "gen_formats.py --check skipped: no vulkan_core.h"
fi
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer \
    -o "$out" "$here/test_core.c" "$here/nvg_rules.c" "$here/nvg_sparse.c" "$here/nvg_glvc_state.c"
"$out" "$root/metal/caps/sparse-formats-620.70.06.txt" "$root/metal/caps/glvc-state-pb32.txt" "$root/research/nvvm_graphics/interpose/dp-templates"
