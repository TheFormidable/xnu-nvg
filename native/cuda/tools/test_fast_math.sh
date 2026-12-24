#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# What the tree's CUDA compiler does with floating point, next to what NVIDIA's own compiler does (compared with
# NVRTC 12.9, which is that compiler, kernel by kernel). With the real clang, after tools/xnvg-cuda setup; no GPU needed.
#   - nvcc's -use_fast_math is denormals flushed to zero and the approximate division, square root and (the ones clang
#     has) transcendentals. It never reorders sums: a compensated (Kahan) sum still compensates. clang's own
#     -ffast-math does reorder them, so it is not what -use_fast_math may become.
#   - without it, division and square root are the correctly rounded ones. The square root, from clang 21 on: an
#     older clang cannot tell NVIDIA's libdevice, which then takes the approximate one.
#   - a * b + c is one operation (FMA) unless --fmad=false, which gives the operations NVIDIA's compiler gives.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$H/../../../tools/xnvg-cuda; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; { cat "$T/err"; echo "ops: $(ops "${K:-.}")"; } | sed 's/^/     ! /' | cut -c1-300 | head -12; fi; }
ptx() { "$X" c++ -x cuda -O3 --cuda-device-only -S "$@" "$T/k.cu" -o "$T/k.ptx" > "$T/out" 2> "$T/err"; rc=$?; }
ops() { awk -v k="$1" '/\.entry/ { on = ($0 ~ ("entry " k "\\(")) } on && /^[ \t]+[a-z0-9]+(\.[a-z0-9]+)*\.f(32|64)[ \t]/ && $1 !~ /^(ld|st|mov|cvt)\./ { printf "%s ", $1 }' "$T/k.ptx" 2>/dev/null; }
op() { K=$1; ops "$1" | tr ' ' '\n' | grep -Fxq -- "$2"; }      # op KERNEL INSTRUCTION: the kernel has it
count() { K=$1; ops "$1" | tr ' ' '\n' | grep -c -- "$2"; }     # count KERNEL REGEX
cat > "$T/k.cu" <<'CU'
#include <math.h>
extern "C" __global__ void kahan(const float *x, float *out, int n) {
  float s = 0.f, c = 0.f;
  for (int i = 0; i < n; ++i) { float y = x[i] - c; float t = s + y; c = (t - s) - y; s = t; }
  out[0] = s;
}
extern "C" __global__ void orden(const float *x, float *out) { out[0] = (x[0] + x[1]) - x[1]; }
extern "C" __global__ void cociente(const float *x, float *out) { out[0] = x[0] / x[1]; }
extern "C" __global__ void raiz(const float *x, float *out) { out[0] = sqrtf(x[0]); }
extern "C" __global__ void seno(const float *x, float *out) { out[0] = sinf(x[0]); }
extern "C" __global__ void fusion(const float *x, float *out) { out[0] = x[0] * x[1] + x[2]; }
CU
v=$("$X" c++ -dumpversion 2>/dev/null); v=${v%%.*}; case $v in ''|*[!0-9]*) echo "FAST_MATH FAIL: no clang in the tree (tools/xnvg-cuda setup)"; exit 1 ;; esac

ptx -use_fast_math
t "-use_fast_math compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "-use_fast_math keeps a compensated sum: its subtractions are still there" eval 'K=kahan; [ "$(count kahan "^sub\.")" -ge 3 ]'
t "-use_fast_math does not cancel (a + b) - b" eval 'op orden add.ftz.f32 && op orden sub.ftz.f32'
t "-use_fast_math flushes denormals and takes the approximate division" op cociente div.approx.ftz.f32
t "-use_fast_math takes the approximate square root" op raiz sqrt.approx.ftz.f32
t "-use_fast_math takes the approximate sine" op seno sin.approx.ftz.f32

ptx
t "without it, it compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "without it, the compensated sum is as written" eval 'K=kahan; [ "$(count kahan "^sub\.")" -ge 3 ] && [ "$(count kahan "ftz")" = 0 ]'
t "without it, the division is the correctly rounded one" op cociente div.rn.f32
t "without it, the sine is not the approximate one" eval 'K=seno; [ "$(count seno "^sin\.approx")" = 0 ]'
if [ "$v" -ge 21 ]; then
  t "without it, the square root is the correctly rounded one (clang $v)" op raiz sqrt.rn.f32
else
  t "clang $v cannot be told and its square root stays approximate (if it no longer does, the guide's note is out of date)" op raiz sqrt.approx.f32
fi
t "without it, a * b + c is one operation, as with nvcc" op fusion fma.rn.f32

ptx --fmad=false
t "--fmad=false compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "--fmad=false keeps the multiply and the add apart" eval 'op fusion mul.rn.f32 && op fusion add.rn.f32 && [ "$(count fusion "^fma")" = 0 ]'
[ $fails = 0 ] && { echo "FAST_MATH PASS $n checks (clang $v)"; exit 0; }
echo "FAST_MATH FAIL $fails of $n (clang $v)"; exit 1
