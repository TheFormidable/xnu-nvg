#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# test_air28.sh AIR2NVVM [LLVM_DIS]: macOS 26's AIR (2.8) changed the texture atomics (an offset after the coordinate)
# and the simdgroup_matrix loads and stores (extent, strides, origin). CPU only, any host.
set -eu
T=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); DIS=${2:-llvm-dis}
cd "$(dirname "$0")/fixtures/macos26"
o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
for f in audit.ll:a_simdmat audit.ll:a_texatomic probe.ll:p_simd probe.ll:p_tex; do
  "$T" "${f%:*}" --entry "${f#*:}" -o "$o/${f#*:}.bc" > "$o/log" 2>&1 || { cat "$o/log"; echo "AIR28 FAIL ${f#*:}"; exit 1; }
done
"$DIS" "$o/p_simd.bc" -o "$o/s.ll"; "$DIS" "$o/p_tex.bc" -o "$o/t.ll"
# simdgroup_load(a, A, 16, ulong2(2, 3)): element (r, c) is A[(3 + r) * 16 + 2 + c]
for i in 50 51 66; do
  grep -qE "getelementptr (inbounds )?float, ptr addrspace\(1\) %[0-9]+, i64 $i\$" "$o/s.ll" || { echo "AIR28 FAIL p_simd: no element $i"; exit 1; }
done
# the offset is not taken for the value: exchange still writes 5, compare-and-swap 11
grep -qE 'surface\.atomic\.rmw\.i32\(.*i32 5\)' "$o/t.ll" && grep -qE 'surface\.atomic\.cas\.i32\(.*i32 11\)' "$o/t.ll" \
  || { echo "AIR28 FAIL p_tex: values"; exit 1; }
echo "AIR28 PASS"
