#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Builds the Blood port and checks it against the original C. Needs Linux x86-64, clang, python3.
# Usage: experimental/blood/run.sh   (BLOOD=/path/to/blood to use another compiler)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
core=$here/../../metal/core
B=${BLOOD:-blood}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
(cd "$here/mtl" && "$B" build . --release --emit staticlib -o "$tmp/libnvg_blood.a")
heads="nvg_heap_math.h nvg_fps_limit.h nvg_frame_stats.h nvg_game_priority.h nvg_memmgr.h nvg_vramgate.h"
python3 -I "$here/shim/gen.py" "$core" "$tmp" $heads
# the repo's own C tests, linked against Blood instead of the inline C
for t in heap_math fps_limit frame_stats game_priority memmgr vramgate; do
    cp "$core/test_$t.c" "$tmp/"
    clang -O2 -o "$tmp/$t" "$tmp/test_$t.c" "$tmp/libnvg_blood.a" -lpthread -lm
    "$tmp/$t"
done
clang -O2 -I "$core" -o "$tmp/diff" "$here/difftest.c" "$tmp/libnvg_blood.a" -lpthread -lm
"$tmp/diff"
# speed: the C at the driver's -O2 against the Blood release build
clang -O2 -I "$core" -o "$tmp/bench" "$here/bench.c" "$tmp/libnvg_blood.a" -lpthread -lm
"$tmp/bench"
