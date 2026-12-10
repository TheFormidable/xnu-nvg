#!/bin/sh
# air2nvvm's threadgroup atomics (CoreImage fpr_slm_calc / slm_calc, measured 10-dic on 24H241): fixtures/metal-src/tg_atomics.ll
# is a kernel over a threadgroup array of atomic_uint with relaxed atomic stores and loads and fetch_add / fetch_sub. They
# must come out as NVIDIA's own threadgroup forms, never as a native atomicrmw / atomic load on addrspace(3): the word
# store and load (nv.glv.store_p3_i_i, nv.glv.load_i_p3_i) and nv.glv.atomic_p3_i(ptr, v, 65537, undef) (add is op 1; sub is
# an add of the negation). A threadgroup atomic op without a measured form (min, max, and, or, xor, xchg, cmpxchg) is
# refused with the reason. Cloud only; no NVIDIA library.
# usage: check_tg_atomics.sh <air2nvvm command> [llvm-as]
set -eu
A=$1; AS=${2:-llvm-as-20}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$AS" "$R/air2nvvm/fixtures/metal-src/tg_atomics.ll" -o "$t/a.air"
"$A" "$t/a.air" --entry tgatomic --local-size 64,1,1 -o "$t/a.ll"
bad=0
want() { if grep -Eq "$1" "$t/a.ll"; then echo "ok: $2"; else bad=$((bad+1)); echo "FAIL: $2"; fi; }
want 'call i32 @nv\.glv\.atomic_p3_i\(ptr addrspace\(3\) %[^,]+, i32 1, i32 65537, i32 undef\)' "fetch_add 1 -> atomic_p3_i op 1"
want 'call i32 @nv\.glv\.atomic_p3_i\(ptr addrspace\(3\) %[^,]+, i32 -2, i32 65537, i32 undef\)' "fetch_sub 2 -> add of -2"
want 'call void @nv\.glv\.store_p3_i_i' "atomic store -> word store"
want 'call i32 @nv\.glv\.load_i_p3_i' "atomic load -> word load"
if grep -Eq 'atomicrmw|load atomic|store atomic' "$t/a.ll"; then bad=$((bad+1)); echo "FAIL: a native atomic is left"; else echo "ok: no native atomic left"; fi
# an op with no measured form is refused, not guessed
sed 's/air\.atomic\.local\.sub\.u\.i32/air.atomic.local.max.u.i32/g' "$R/air2nvvm/fixtures/metal-src/tg_atomics.ll" > "$t/m.ll"
"$AS" "$t/m.ll" -o "$t/m.air"
if "$A" "$t/m.air" --entry tgatomic --local-size 64,1,1 -o "$t/m.out" 2> "$t/m.err"; then bad=$((bad+1)); echo "FAIL: threadgroup max was accepted"
elif grep -q "without a measured threadgroup form" "$t/m.err"; then echo "ok: threadgroup max refused with the reason"
else bad=$((bad+1)); echo "FAIL: max refused for another reason: $(head -c 200 "$t/m.err")"; fi
[ $bad = 0 ] && echo "TG_ATOMICS PASS" || { echo "TG_ATOMICS FAIL $bad"; exit 1; }
