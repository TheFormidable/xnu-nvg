#!/bin/sh
# test_link.sh [BUILD_DIR]: the icon shaders' shape (fixtures/link) links and translates. Run after build_macos.sh.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
B=${1:-$H/../../../build}
AS=${LLVM_AS:-$H/../../../vendor-local/toolchain/env/bin/llvm-as}
T=$(mktemp -d)
trap 'rm -r "$T"' EXIT
"$AS" "$H/fixtures/link/entry.ll" -o "$T/entry.bc"
"$AS" "$H/fixtures/link/blur5.ll" -o "$T/blur5.bc"
xcrun clang -c -O1 -I"$H" "$H/test_link.c" -o "$T/test_link.o"
xcrun clang++ "$T/test_link.o" "$B/libair2nvvm.a" $(cat "$B/libair2nvvm.link") -o "$T/test_link"
"$T/test_link" "$T/entry.bc" "$T/blur5.bc" entry_fragment custom_fn
"$AS" "$H/fixtures/link/slots_kernel.ll" -o "$T/slots_kernel.bc"
"$AS" "$H/fixtures/link/slots_linked.ll" -o "$T/slots_linked.bc"
"$T/test_link" "$T/slots_kernel.bc" "$T/slots_linked.bc" null_texture_beside first_value
echo "LINK PASS"
