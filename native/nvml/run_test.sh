#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# native/nvml/run_test.sh OUT CC [FLAGS...]: builds the NVML module's own test (test_nvml.c: no GPU, no driver) as
# OUT/test_nvml and runs it; with NVG_BUILD_ONLY=1 it is only built. native/build_inproc.sh calls it (bash 3.2).
#
# It is built with ASan and UBSan, or with UBSan alone where a program built with ASan does not even start. On macOS
# 26.7.5 that is Xcode 26.2 (clang 17) and LLVM 19.1.7: their ASan asks dyld for the shared cache from inside libSystem's
# initializer, dyld runs that initializer again and it dies there (SIGILL in __pthread_init), an empty main included.
# Clang 21, in the Command Line Tools 26.6, does not.
set -euo pipefail
O=$(cd "$1" && pwd); shift
cd "$(dirname "$0")"
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
echo 'int main(void) { return 0; }' > "$D/empty.c"
starts() { ( perl -e 'alarm 20; exec @ARGV' "$1"; exit $? ) > /dev/null 2>&1; }   # in a subshell, for bash not to print the signal
san=address,undefined
if ! "$@" -fsanitize=address "$D/empty.c" -o "$D/empty" 2> /dev/null || ! starts "$D/empty"; then
  san=undefined
  echo "NVML_TEST: built without ASan, whose programs do not start here ($("$@" --version 2> /dev/null | head -1))"
fi
"$@" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -fsanitize=$san \
  nvg_nvml.c nvml_rm_backend.c test_nvml.c -o "$O/test_nvml"
if [ "${NVG_BUILD_ONLY:-0}" = 1 ]; then echo "NVML_TEST SKIPPED: NVG_BUILD_ONLY=1 (compile-only phase)"; exit 0; fi
rc=0; "$O/test_nvml" > "$D/out" 2> "$D/err" || rc=$?
[ $rc = 0 ] || { tail -5 "$D/err"; echo "NVML_TEST FAIL rc=$rc: $O/test_nvml"; exit 1; } >&2
tail -1 "$D/out"
