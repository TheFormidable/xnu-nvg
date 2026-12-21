#!/bin/sh
# C-024: corrupt AIR through libair2nvvm (air2nvvm_api.h) comes back refused with a message, in one process that goes
# on translating (air2nvvm/test_corrupt.c). Cloud only; no NVIDIA library.
# usage: check_corrupt_air.sh [llvm-config]
set -eu
LC=${1:-${LLVM_CONFIG:-llvm-config-18}}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
LLVM_CONFIG=$LC sh "$R/air2nvvm/build.sh" --lib "$t" 2>/dev/null
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$R/air2nvvm" -c "$R/air2nvvm/test_corrupt.c" -o "$t/tc.o"
c++ "$t/tc.o" "$t/libair2nvvm.a" -o "$t/tc" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1)
"$t/tc" "$R/air2nvvm/fixtures/metaltest/core.air" integerOracle "$R/air2nvvm/fixtures/metal-src/corrupt_attr.air"
