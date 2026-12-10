#!/bin/sh
# NVGSel core host tests under ASan and UBSan. usage: kernel/audio/host/run_host.sh [out-dir]
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-${TMPDIR:-/tmp}/nvgsel-host}; mkdir -p "$O"
CC=${CC:-cc}
$CC -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -g -O1 -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I "$A/include" "$A/src/nvgsel_core.c" "$A/host/test_nvgsel.c" -o "$O/test_nvgsel"
"$O/test_nvgsel"
