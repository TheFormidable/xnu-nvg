#!/bin/sh
# Two ways of writing an address that NVIDIA's compiler (r620) cannot take, in fixtures/metal-src/address_forms.ll; found
# with the kernels llama.cpp ships for Metal. constantTable, localArray: a variable index written from a struct its pointer
# does not point to, only begins with, makes the compiler fault; it has to be written from the type of the pointer.
# twoIndices: an address in two steps with a variable index in each makes it never end; it has to be one. This looks at
# what air2nvvm writes: cloud only, no NVIDIA library.
# usage: check_address_forms.sh <air2nvvm command>
set -eu
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
bad=0
si() { grep -Eq "getelementptr [a-z ]*$2" "$t/$1.ll" || { bad=$((bad+1)); echo "FAIL $1: $3"; }; }
no() { ! grep -E "getelementptr [a-z ]*$2" "$t/$1.ll" || { bad=$((bad+1)); echo "FAIL $1: $3"; }; }
for k in constantTable localArray twoIndices; do
    "$A" "$R/air2nvvm/fixtures/metal-src/address_forms.ll" --entry $k -o "$t/$k.ll"
done
for k in constantTable:%table localArray:%a; do
    n=${k%%:*}; p=${k#*:}
    no "$n" "%matrix, ptr ${p}[^,]*, .*%" "a variable index written from the struct the array begins with"
    si "$n" "\[1 x %matrix\], ptr ${p}[^,]*, .*%" "the variable index is not written from the type of the array"
done
no twoIndices "[^,]*, ptr addrspace\(1\) %p[^,]*, .*%" "an address in two steps, each with a variable index"
si twoIndices "i8, ptr addrspace\(1\) %[^,]*, i64 %" "the address is not in one step"
[ $bad = 0 ] && echo "ADDRESS_FORMS PASS" || { echo "ADDRESS_FORMS FAIL $bad"; exit 1; }
