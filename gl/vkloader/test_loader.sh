#!/bin/sh
# (no -pedantic: Vulkan proc addresses are function pointers carried as void *, as dlsym does)
# Host test of the NVGGL Vulkan entry (Linux or macOS, no GPU, no Vulkan headers needed).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${TMPDIR:-/tmp}/nvg-gl-loader-test.$$
cc=${CC:-cc}
trap 'rm -rf "$out".*' EXIT
for san in address,undefined thread; do
    $cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=$san -fno-sanitize-recover=all -fno-omit-frame-pointer \
        -o "$out.t" "$here/test_loader.c" "$here/nvg_gl_loader.c" -lpthread
    "$out.t"
done
# the NGI provider only has to compile here: it runs on the Mac, inside the dylib
$cc -std=c11 -Wall -Wextra -Werror -fsyntax-only "$here/nvg_gl_loader_ngi.c"
echo "nvg_gl_loader_ngi syntax PASS"
