#!/bin/sh
# Host tests of gl/gld (Linux or macOS, no GPU, no SDK): generator checks, then the generated thunks against a fake Mesa.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${TMPDIR:-/tmp}/nvg-gld-test.$$
trap 'rm -rf "$out"' EXIT
python3 -I "$here/test_gen.py"
python3 -I "$here/../gen_dispatch.py" --headers "$here/fixture" --out "$out" --include '"gliDispatch.h"' > /dev/null
cc=${CC:-cc}
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I"$here/fixture" -I"$out" \
    -o "$out/t" "$here/test_dispatch.c"
"$out/t"
