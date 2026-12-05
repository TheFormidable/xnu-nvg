#!/bin/sh
# NVGAccelerator host tests: the A0 core, and the A4 selector counter of the kext, under ASan and UBSan (and TSan).
# usage: kernel/accel/host/run_host.sh [out-dir]
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-${TMPDIR:-/tmp}/nvga-host}; mkdir -p "$O"
CC=${CC:-cc}
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -Werror -g -O1"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" "$A/src/nvga_core.c" "$A/host/test_nvga_core.c" -o "$O/test_nvga_core"
"$O/test_nvga_core"
# A4: the user client selector counter of the kext (kext/nvga_selstat.h), with threads
$CC $FLAGS $SAN -pthread -I "$A/kext" "$A/host/test_nvga_selstat.c" -o "$O/test_nvga_selstat"
"$O/test_nvga_selstat"
$CC $FLAGS -fsanitize=thread -pthread -I "$A/kext" "$A/host/test_nvga_selstat.c" -o "$O/test_nvga_selstat_tsan"
"$O/test_nvga_selstat_tsan"
