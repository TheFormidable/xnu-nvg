#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Runs on the Mac: links the Blood objects and checks them against the C original. CPU only, installs nothing.
set -eu
cd "$(dirname "$0")"
lock=$HOME/xnu-nvg-work/.gpu-lock
# wait for other measurements on this Mac
i=0
while ! mkdir "$lock" 2>/dev/null; do
    i=$((i + 1)); [ $i -le 180 ] || { echo "cerrojo ocupado: $(cat "$lock/owner" 2>/dev/null)"; exit 2; }
    sleep 10
done
trap 'rm -rf "$lock"' EXIT
echo "hilo Blood: comparaciones C/Blood (CPU)" > "$lock/owner"
mkdir -p bin
clang -O2 -c difftest.c -Icore -o bin/difftest.o
for t in heap_math fps_limit frame_stats game_priority memmgr vramgate; do
    clang -O2 -o bin/$t shim/test_$t.c obj/*.o -lm
    bin/$t
done
clang -o bin/difftest bin/difftest.o obj/*.o -lm
bin/difftest
# speed: the C at the driver's flags against Blood
clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -g -Icore -c bench.c -o bin/bench.o
clang -o bin/bench bin/bench.o obj/*.o -lm
bin/bench
