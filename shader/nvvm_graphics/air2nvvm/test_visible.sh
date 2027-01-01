#!/bin/sh
# A visible function's pointer passed to another function (src/tables.cpp): the call becomes a switch over the linked
# functions (two of the signature, so that it stays a switch). CPU only.
# test_visible.sh AIR2NVVM [LLVM_DIS]
set -eu
bin=$1; dis=${2:-llvm-dis}; d=$(dirname "$0")/fixtures/visible; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
"$bin" "$d/passed.ll" --entry k --local-size 8,1,1 -o "$o/p.bc" --reflect "$o/p.json"
"$dis" "$o/p.bc" -o "$o/p.ll"
grep -q 'icmp eq i32 %visible.id[.i]*, 1' "$o/p.ll"; grep -q 'icmp eq i32 %visible.id[.i]*, 2' "$o/p.ll"   # the switch, lowered
grep -q '^visible.twice' "$o/p.ll"; grep -q '^visible.less' "$o/p.ll"
! grep -q 'visible_function_table\|call float %' "$o/p.ll"
echo "test_visible: PASS"
