#!/bin/sh
# air2nvvm's threadgroup atomics (CoreImage fpr_slm_calc / slm_calc, measured 10-dic on 24H241): fixtures/metal-src/tg_atomics.ll
# is a kernel over a threadgroup array of atomic_uint with relaxed atomic stores and loads and fetch_add / fetch_sub. They
# must come out as NVIDIA's own threadgroup forms, never as a native atomicrmw / atomic load on addrspace(3): the word
# store and load (nv.glv.store_p3_i_i, nv.glv.load_i_p3_i) and nv.glv.atomic_p3_i(ptr, v, 65537, undef) (add is op 1; sub is
# an add of the negation). A threadgroup atomic without a measured form (float, 64-bit) is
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
# every op pb49 measured (12-dic K1): xchg 0, and 3, or 5, xor 6, smax 7, smin 8, umax 9, umin 10, cas 14 (op word = op << 16 | 1)
"$AS" "$R/air2nvvm/fixtures/metal-src/tg_atomics_ops.ll" -o "$t/o.air"
"$A" "$t/o.air" --entry tgops --local-size 64,1,1 -o "$t/o.ll"
wantop() { if grep -Eq "call i32 @nv\\.glv\\.atomic_p3_i\\(ptr addrspace\\(3\\) %[^,]+, i32 $1, i32 $2, i32 $3\\)" "$t/o.ll"; then echo "ok: $4"; else bad=$((bad+1)); echo "FAIL: $4"; fi; }
wantop 7 1 undef "xchg -> op 0"
wantop 15 196609 undef "and -> op 3"
wantop 16 327681 undef "or -> op 5"
wantop 5 393217 undef "xor -> op 6"
wantop -3 458753 undef "signed max -> op 7"
wantop -4 524289 undef "signed min -> op 8"
wantop 9 589825 undef "unsigned max -> op 9"
wantop 11 655361 undef "unsigned min -> op 10"
wantop 42 917505 '%[0-9]+' "cmpxchg -> op 14, compare as the fourth argument"
if grep -Eq 'atomicrmw|cmpxchg|load atomic|store atomic' "$t/o.ll"; then bad=$((bad+1)); echo "FAIL: a native atomic is left (ops)"; else echo "ok: no native atomic left (ops)"; fi
# a form that was not measured for shared memory (a float add) is refused, not guessed
cat > "$t/f.ll" <<'EOT'
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-n8:16:32"
target triple = "air64-apple-macosx15.8.0"
define void @tgf(ptr addrspace(1) %0, ptr addrspace(3) %1, i32 %2) {
  %4 = tail call float @air.atomic.local.add.f.f32(ptr addrspace(3) %1, float 1.0, i32 0, i32 1, i1 true)
  store float %4, ptr addrspace(1) %0, align 4
  ret void
}
declare float @air.atomic.local.add.f.f32(ptr addrspace(3), float, i32, i32, i1)
!air.kernel = !{!1}
!1 = !{ptr @tgf, !2, !3}
!2 = !{}
!3 = !{!4, !5, !6}
!4 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"out"}
!5 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"h"}
!6 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
EOT
"$AS" "$t/f.ll" -o "$t/f.air"
if "$A" "$t/f.air" --entry tgf --local-size 64,1,1 -o "$t/f.out" 2> "$t/f.err"; then bad=$((bad+1)); echo "FAIL: a threadgroup float add was accepted"
elif grep -q "without a measured threadgroup form\|not an aligned 32-bit integer" "$t/f.err"; then echo "ok: threadgroup float add refused with the reason"
else bad=$((bad+1)); echo "FAIL: float add refused for another reason: $(head -c 200 "$t/f.err")"; fi
[ $bad = 0 ] && echo "TG_ATOMICS PASS" || { echo "TG_ATOMICS FAIL $bad"; exit 1; }
