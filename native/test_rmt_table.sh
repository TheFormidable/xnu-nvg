#!/bin/bash
# Host test (Linux and macOS): RMT v1 allowlist, NVG Binding ABI v2 and NGI v1 headers. No GPU, no kernel.
set -euo pipefail
cd "$(dirname "$0")"
out="${TMPDIR:-/tmp}/nvg_test_rmt_table.$$"
trap 'rm -f "$out"' EXIT
cc=(${CC:-cc})
[[ $(uname -s) == Darwin ]] && cc=(xcrun clang)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic rmt_table.c test_rmt_table.c -o "$out"
"$out"
# legacy-v0 adapter: the escape check every RM call goes through (the IOKit half builds and runs on macOS only)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -I../include rmt_table.c rmt_legacy.c test_rmt_legacy.c \
  $([[ $(uname -s) == Darwin ]] && echo "-framework IOKit -framework CoreFoundation") -o "$out"
"$out"
# every escape nvrm_backend.c sends now goes through legacy-v0's allowlist check: none may be refused
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -I../include rmt_table.c rmt_legacy.c test_rmt_backend_escapes.c \
  $([[ $(uname -s) == Darwin ]] && echo "-framework IOKit -framework CoreFoundation") -o "$out"
"$out"
# xnvg-v1 event count: an event the kernel hands to a sleeping wait is reported by the next sample (K1 boot 12)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -pthread -I../include rmt_table.c rmt_legacy.c rmt_xnvg.c \
  test_rmt_xnvg_count.c $([[ $(uname -s) == Darwin ]] && echo "-framework IOKit -framework CoreFoundation") -o "$out"
"$out"
