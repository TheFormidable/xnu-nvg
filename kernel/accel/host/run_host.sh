#!/bin/sh
# NVGAccelerator phase A0: build the core for the host and run its test under ASan and UBSan.
# usage: kernel/accel/host/run_host.sh [out-dir]
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-${TMPDIR:-/tmp}/nvga-host}; mkdir -p "$O"
CC=${CC:-cc}
FLAGS="-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion -Werror -g -O1"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" "$A/src/nvga_core.c" "$A/host/test_nvga_core.c" -o "$O/test_nvga_core"
"$O/test_nvga_core"
