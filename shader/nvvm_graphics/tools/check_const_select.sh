#!/bin/sh
# air2nvvm's private copies of constant (addrspace 2) tables follow every pointer derived from them: a select of two
# tables' GEPs, a GEP of that select, a phi of a GEP of a GEP, and a select of a table and a constant buffer (which goes
# generic by an addrspacecast). fixtures/metal-src/const_select.ll is an own reproducer of No Man's Sky's BC1 kernel
# refusal (17-dic, "Select values must have same type as select instruction"). Cloud only; no NVIDIA library.
# usage: check_const_select.sh <air2nvvm command>
set -eu
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$A" "$R/air2nvvm/fixtures/metal-src/const_select.ll" --entry constSelect -o "$t/cs.ll" --local-size 64,1,1
grep -q 'select i1 %c[.a-z0-9]*, ptr %a' "$t/cs.ll" || { echo "FAIL: the select of two tables is not on private pointers"; exit 1; }
grep -q 'phi ptr \[' "$t/cs.ll" || { echo "FAIL: the phi is not on private pointers"; exit 1; }
grep -q 'addrspacecast ptr addrspace(1) %bp' "$t/cs.ll" || { echo "FAIL: the buffer joined with a table is not cast to generic"; exit 1; }
echo "PASS const_select"
