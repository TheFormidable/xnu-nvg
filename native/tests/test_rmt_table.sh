#!/bin/bash
# Host test (Linux and macOS): RMT v1 allowlist, NVG Binding ABI v2 and NGI v1 headers. No GPU, no kernel.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${TMPDIR:-/tmp}/nvg_test_rmt_table.$$"
trap 'rm -f "$out"' EXIT
cc=(${CC:-cc})
[[ $(uname -s) == Darwin ]] && cc=(xcrun clang)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic rmt_table.c tests/test_rmt_table.c -o "$out"
"$out"
# every escape nvrm_backend.c sends goes through the adapter's allowlist check: none may be refused, others are
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -I../include rmt_table.c tests/test_rmt_backend_escapes.c \
  $([[ $(uname -s) == Darwin ]] && echo "-framework IOKit -framework CoreFoundation") -o "$out"
"$out"
# xnvg-v1 event count: an event the kernel hands to a sleeping wait is reported by the next sample (K1 boot 12)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic -pthread -I../include rmt_table.c rmt_xnvg.c \
  tests/test_rmt_xnvg_count.c $([[ $(uname -s) == Darwin ]] && echo "-framework IOKit -framework CoreFoundation") -o "$out"
"$out"

# vfd's grown tables, filled to their caps
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O2 tests/test_table.c -o "${TMPDIR:-/tmp}/test_table"
"${TMPDIR:-/tmp}/test_table"
