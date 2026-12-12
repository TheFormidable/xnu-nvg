#!/bin/sh
# Host test of the NVGGL EGL host (no GPU, no driver): ASan/UBSan, then the probe's syntax against NGI's header.
set -eu
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd); T=${TMPDIR:-/tmp}/nvggl-egl.$$
mkdir -p "$T"; trap 'rm -rf "$T"' EXIT
cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
   "$here/nvg_egl.c" "$here/test_egl.c" -o "$T/test_egl"
"$T/test_egl"
cc -std=c11 -Wall -Wextra -Werror -I"$X/include" -fsyntax-only "$here/egl_probe.c"
echo "egl_probe syntax PASS"
