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
# the extension filter (nvggl_ext.h) on the real 24H241 table and NVIDIA's real 4.1 core list
python3 -I -c 'import json,sys;m=json.load(open(sys.argv[1]))["map"];print("enum { NVGGL_MEMBERS_24H241 = %d };" % len(m));print("static const char *const members_24h241[] = {" + ", ".join("\"%s\"" % " ".join(x["gl_names"]) for x in m) + "};")' \
    "$here/../../macos-24H241/dispatch-map.json" > "$out/members_24h241.inc"
$cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -I"$here/../nvggl" -I"$out" \
    -o "$out/te" "$here/test_ext.c"
"$out/te" "$here/nvidia-620.70.06-gl41core-extensions.txt" "$here/../../macos-24H241/OpenGL.exports.txt"
