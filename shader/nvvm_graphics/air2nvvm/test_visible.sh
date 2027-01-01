#!/bin/sh
# A visible function's pointer passed to another function (src/tables.cpp): the call becomes a switch. CPU only.
# test_visible.sh AIR2NVVM [LLVM_DIS]
set -eu
bin=$1; dis=${2:-llvm-dis}; d=$(dirname "$0")/fixtures/visible; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
"$bin" "$d/passed.ll" --local-size 8,1,1 -o "$o/p.bc" --reflect "$o/p.json"
"$dis" "$o/p.bc" -o "$o/p.ll"
grep -q 'switch i32 %visible.id' "$o/p.ll"
! grep -q 'visible_function_table\|call float %' "$o/p.ll"
echo "test_visible: PASS"
