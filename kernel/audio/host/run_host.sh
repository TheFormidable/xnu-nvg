#!/bin/sh
# NVGAudio core host tests under ASan and UBSan. usage: kernel/audio/host/run_host.sh [out-dir]
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
O=${1:-${TMPDIR:-/tmp}/nvgau-host}; mkdir -p "$O"
CC=${CC:-cc}
$CC -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -g -O1 -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I "$A/include" "$A/src/nvgau_core.c" "$A/host/test_nvgau.c" -o "$O/test_nvgau"
"$O/test_nvgau"
