#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# What the tree's CUDA compiler does with floating point, next to what NVIDIA's own compiler does (compared with
# NVRTC 12.9, which is that compiler, kernel by kernel). With the real clang, after tools/xnvg-cuda setup; no GPU needed.
#   - nvcc's -use_fast_math is denormals flushed to zero, the approximate division and square root, and the fast
#     version of eleven single precision functions (sin, cos, sincos, tan, tanh, exp, exp10, log, log2, log10, pow).
#     It never reorders sums: a compensated (Kahan) sum still compensates. clang's own -ffast-math does reorder
#     them, so it is not what -use_fast_math may become.
#   - without it, division and square root are the correctly rounded ones. The square root, from clang 21 on: an
#     older clang cannot tell NVIDIA's libdevice, which then takes the approximate one.
#   - a multiply and an add become one operation (FMA) where NVIDIA's compiler makes them one: a product that is only
#     added, at most four times. The rest it leaves as a multiply and an add or a subtract with no rounding named,
#     for NVIDIA's assembler to join or not, and so does this compiler. With --fmad=false nothing is joined.
# With "gpu" (test_fast_math.sh gpu) the card is asked too: fast_math_probe.cu, built each of those three ways, does
# the same arithmetic on the card and on the CPU and counts the results that are not the same bits (which says, for a
# multiply and an add, whether the card did them as one fused operation), and for the six functions the tree makes
# fast, the results that are not the function. Each run takes the card's turn
# (tools/xnvg-cuda gpu). Without "gpu" the probe is only built.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$H/../../../tools/xnvg-cuda; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0; n=0; gpu=0; [ "${1:-}" != gpu ] || gpu=1
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; { cat "$T/err"; if [ -n "${P:-}" ]; then cat "$T/$P.out"; else echo "ops: $(ops "${K:-.}")"; fi; } 2> /dev/null | grep -v '^NVG_' | sed 's/^/     ! /' | cut -c1-300 | head -14; fi; }
ptx() { "$X" c++ -x cuda -O3 --cuda-device-only -S "$@" "$T/k.cu" -o "$T/k.ptx" > "$T/out" 2> "$T/err"; rc=$?; }
ops() { awk -v k="$1" '/\.entry/ { on = ($0 ~ ("entry " k "\\(")) } on && /^[ \t]+[a-z0-9]+(\.[a-z0-9]+)*\.f(32|64)[ \t]/ && $1 !~ /^(ld|st|mov|cvt)\./ { printf "%s ", $1 }' "$T/k.ptx" 2>/dev/null; }
op() { K=$1; ops "$1" | tr ' ' '\n' | grep -Fxq -- "$2"; }      # op KERNEL INSTRUCTION: the kernel has it
count() { K=$1; ops "$1" | tr ' ' '\n' | grep -c -- "$2"; }     # count KERNEL REGEX
lines() { awk -v k="$1" '/\.entry/ { on = ($0 ~ ("entry " k "\\(")) } on' "$T/k.ptx" 2>/dev/null; }   # lines KERNEL: its text
same() { K=$1; [ "$(ops "$1" | tr ' ' '\n' | grep . | sort | tr '\n' ' ')" = "$(printf '%s\n' "${@:2}" | sort | tr '\n' ' ')" ]; }   # same KERNEL INSTRUCTION...: its floating point operations are exactly these
obj() { "$X" c++ -x cuda -O3 -c "$@" "$T/k.cu" -o "$T/k.o" > "$T/out" 2> "$T/err"; }   # the whole way to an object: NVIDIA's PTX compiler has taken the device code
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
#define ABC float a = x[0], b = x[1], c = x[2], d = x[3], e = x[4], f = x[5]
extern "C" __global__ void aparte(const float *x, float *out) { ABC; float p = a * b; out[0] = p + c; }
extern "C" __global__ void resta(const float *x, float *out) { ABC; out[0] = a * b - c; }
extern "C" __global__ void restado(const float *x, float *out) { ABC; out[0] = c - a * b; }
extern "C" __global__ void resta_doble(const double *x, double *out) { out[0] = x[0] * x[1] - x[2]; }
extern "C" __global__ void guardado(const float *x, float *out) { ABC; float p = a * b; out[0] = p + c; out[1] = p; }
extern "C" __global__ void cuatro(const float *x, float *out) { ABC; float p = a * b; out[0] = p + c; out[1] = p + d; out[2] = p + e; out[3] = p + f; }
extern "C" __global__ void cinco(const float *x, float *out) { ABC; float p = a * b; out[0] = p + c; out[1] = p + d; out[2] = p + e; out[3] = p + f; out[4] = p + a; }
extern "C" __global__ void dos(const float *x, float *out) { ABC; float p = a * 3.0f, q = c * 5.0f; out[0] = p + q; out[1] = p + e; }
extern "C" __global__ void exponencial(const float *x, float *out) { out[0] = expf(x[0]); }
extern "C" __global__ void diez(const float *x, float *out) { out[0] = exp10f(x[0]); }
extern "C" __global__ void decimal(const float *x, float *out) { out[0] = log10f(x[0]); }
extern "C" __global__ void potencia(const float *x, float *out) { out[0] = powf(x[0], x[1]); }
extern "C" __global__ void tangente(const float *x, float *out) { out[0] = tanf(x[0]); }
extern "C" __global__ void hiperbolica(const float *x, float *out) { out[0] = tanhf(x[0]); }
extern "C" __global__ void sobrecarga(const float *x, float *out) { out[0] = tanh(x[0]) + exp(x[1]); }
extern "C" __global__ void doble(const double *x, double *out) { out[0] = tanh(x[0]) + exp(x[1]) + pow(x[2], x[3]); }
CU
v=$("$X" c++ -dumpversion 2>/dev/null); v=${v%%.*}; case $v in ''|*[!0-9]*) echo "FAST_MATH FAIL: no clang in the tree (tools/xnvg-cuda setup)"; exit 1 ;; esac

ptx -use_fast_math
t "-use_fast_math compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "-use_fast_math keeps a compensated sum: its subtractions are still there" eval 'K=kahan; [ "$(count kahan "^sub\.")" -ge 3 ]'
t "-use_fast_math does not cancel (a + b) - b" eval 'op orden add.ftz.f32 && op orden sub.ftz.f32'
t "-use_fast_math flushes denormals and takes the approximate division" op cociente div.approx.ftz.f32
t "-use_fast_math takes the approximate square root" op raiz sqrt.approx.ftz.f32
t "-use_fast_math takes the approximate sine" op seno sin.approx.ftz.f32
# clang's headers take the fast version of five of the eleven (the sine above is one). The other six are the tree's
# doing. What each must come to is what NVRTC 12.9 writes for the same kernel with --use_fast_math
t "-use_fast_math takes the fast exp: a multiply and the approximate power of two" same exponencial mul.ftz.f32 ex2.approx.ftz.f32
t "-use_fast_math takes the fast exp10" same diez mul.ftz.f32 ex2.approx.ftz.f32
t "-use_fast_math takes the fast log10: the approximate logarithm and a multiply" same decimal lg2.approx.ftz.f32 mul.ftz.f32
t "-use_fast_math takes the fast pow: logarithm, multiply, power of two" same potencia lg2.approx.ftz.f32 mul.ftz.f32 ex2.approx.ftz.f32
t "-use_fast_math takes the fast tan: the approximate sine over the approximate cosine" same tangente sin.approx.ftz.f32 cos.approx.ftz.f32 div.approx.ftz.f32
t "-use_fast_math takes the fast tanh: the card's own instruction" same hiperbolica tanh.approx.f32
t "-use_fast_math takes them under their C++ names too" same sobrecarga tanh.approx.f32 mul.ftz.f32 ex2.approx.ftz.f32 add.ftz.f32
t "-use_fast_math joins a multiply and an add where nvcc does: a product that is only added" eval 'same fusion fma.rn.ftz.f32 && same aparte fma.rn.ftz.f32'
t "-use_fast_math leaves the rest to the assembler, as nvcc does: a subtraction, a product that is also kept" eval 'same resta mul.ftz.f32 sub.ftz.f32 && same guardado mul.ftz.f32 add.ftz.f32'
dbl=$(ops doble | sed 's/\.ftz//g')   # compared below with what it is without fast math, flush to zero aside
ptx -use_fast_math --cuda-gpu-arch=sm_75
t "the instruction is there for sm_75, the oldest card that has it" same hiperbolica tanh.approx.f32
t "and NVIDIA's PTX compiler takes it: that same file compiles to an object" obj -use_fast_math --cuda-gpu-arch=sm_75
[ "$v" -lt 20 ] || t "for sm_120 too" obj -use_fast_math --cuda-gpu-arch=sm_120
ptx -use_fast_math --cuda-gpu-arch=sm_70
t "an older card has no such instruction: there the fast tanh is libdevice's exact one, and the rest are still the fast ones" eval '[ "$rc" = 0 ] && K=hiperbolica && [ "$(count hiperbolica "^tanh")" = 0 ] && [ "$(count hiperbolica .)" -gt 5 ] && same exponencial mul.ftz.f32 ex2.approx.ftz.f32'

ptx
t "without it, it compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "without it, the compensated sum is as written" eval 'K=kahan; [ "$(count kahan "^sub\.")" -ge 3 ] && [ "$(count kahan "ftz")" = 0 ]'
t "without it, the division is the correctly rounded one" op cociente div.rn.f32
t "without it, the sine is not the approximate one" eval 'K=seno; [ "$(count seno "^sin\.approx")" = 0 ]'
t "double precision is the same with and without it: the fast functions are single precision" eval 'K=doble; [ "$(count doble f64)" -gt 20 ] && [ "$(ops doble | sed "s/\.ftz//g")" = "$dbl" ]'
t "without it, exp, exp10, log10, pow, tan and tanh are libdevice's exact ones" eval 'K=hiperbolica; [ "$(count hiperbolica "^tanh")" = 0 ] && [ "$(count tangente "^sin\.approx")" = 0 ] && [ "$(count exponencial .)" -gt 2 ] && [ "$(count diez .)" -gt 2 ] && [ "$(count decimal .)" -gt 2 ] && [ "$(count potencia .)" -gt 3 ]'
if [ "$v" -ge 21 ]; then
  t "without it, the square root is the correctly rounded one (clang $v)" op raiz sqrt.rn.f32
else
  t "clang $v cannot be told and its square root stays approximate (if it no longer does, the guide's note is out of date)" op raiz sqrt.approx.f32
fi
# A multiply and an add as one operation (FMA). NVIDIA's compiler writes the fused operation for a product that is
# only added, at most four times. Anything else it writes as a multiply and an add or a subtract with no rounding
# named, which is what lets NVIDIA's assembler join them afterwards as it sees fit: for nvcc, and for this compiler
# when it writes the same. clang's own way (-ffp-contract=fast) writes a fused operation wherever it can, and that
# leaves the assembler nothing to decide. What each kernel must come to is what nvcc 12.9 writes for it
t "without it, a * b + c is one operation, as with nvcc" same fusion fma.rn.f32
t "also when the product was a statement of its own" same aparte fma.rn.f32
t "a * b - c is left to the assembler: a multiply and a subtract, no rounding named" same resta mul.f32 sub.f32
t "c - a * b too" same restado mul.f32 sub.f32
t "double precision follows the same rule" same resta_doble mul.f64 sub.f64
t "a product that is also kept is left to the assembler" same guardado mul.f32 add.f32
t "a product added four times is fused each time" same cuatro fma.rn.f32 fma.rn.f32 fma.rn.f32 fma.rn.f32
t "added five times it is left to the assembler" same cinco mul.f32 add.f32 add.f32 add.f32 add.f32 add.f32
t "of two products added, the first is the fused one" eval 'same dos mul.f32 fma.rn.f32 fma.rn.f32 && lines dos | grep -q "mul\.f32.*0f40A00000" && [ "$(lines dos | grep -c "fma\.rn\.f32.*0f40400000")" = 2 ]'

ptx --fmad=false
t "--fmad=false compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "--fmad=false keeps the multiply and the add apart" eval 'op fusion mul.rn.f32 && op fusion add.rn.f32 && [ "$(count fusion "^fma")" = 0 ]'
t "and names the rounding of each, so that the assembler joins nothing either" eval 'same cuatro mul.rn.f32 add.rn.f32 add.rn.f32 add.rn.f32 add.rn.f32 && same resta mul.rn.f32 sub.rn.f32'

ptx -G
t "nvcc's -G compiles" eval '[ "$rc" = 0 ] && [ -s "$T/k.ptx" ]'
t "-G joins nothing, and the assembler will not either: device code for the debugger is as written" eval 'same fusion mul.rn.f32 add.rn.f32 && same cuatro mul.rn.f32 add.rn.f32 add.rn.f32 add.rn.f32 add.rn.f32'

# the probe: a whole program built each way and, with "gpu", what the card then does with it
build() { K=; "$X" c++ -x cuda -O2 "${@:2}" "$H/fast_math_probe.cu" -o "$T/$1" -lcudart > "$T/err" 2>&1; }
card() {   # card NAME: that build on the card, in the card's turn; what it counted stays in $T/NAME.out
  P=$1; "$X" gpu -t 300 "$T/$1" > "$T/$1.out" 2> "$T/err"; local rc=$?
  [ $rc != 99 ] || { grep -v '^NVG_' "$T/err" | tail -4; echo "FAST_MATH FAIL: the card reported an error (Xid) with the $1 probe: nothing else is sent to it"; exit 99; }
  [ $rc = 0 ] && grep -q '^FP_PROBE measured' "$T/$1.out"
}
val() { awk -v k="$2" '$1 == k { print $2 }' "$T/$1.out" 2> /dev/null; }   # val NAME KEY: a count of that run
all() { [ "$(val "$1" "$2")" -eq "$(val "$1" "$3")" ] 2> /dev/null; }       # all NAME KEY TOTAL: the count is the total
t "the probe builds" build plain
t "the probe builds with -use_fast_math" build fast -use_fast_math
t "the probe builds with --fmad=false" build nofmad --fmad=false
if [ $gpu = 1 ]; then
  t "on the card: the probe measures" card plain
  t "on the card: the division is the CPU's, bit for bit" eval '[ "$(val plain div_differ)" = 0 ]'
  [ "$v" -lt 21 ] || t "on the card: so is the square root (clang $v)" eval '[ "$(val plain sqrt_differ)" = 0 ]'
  t "on the card: a * b + c is the one fused operation" all plain fma_fused n
  # the next two are what the machine code of nvcc 12.9 does with the same kernels (read with NVIDIA's nvdisasm)
  t "on the card: a * b - c is one fused operation too: NVIDIA's assembler joins it, as it does for nvcc" all plain sub_fused n
  t "on the card: a product that is also kept is not joined, as with nvcc" eval 'all plain kept_apart n && ! all plain kept_fused n && all plain kept_product n'
  t "on the card: a product too small for a normal number stays a denormal" eval 'all plain tiny_same n && [ "$(val plain tiny_zero)" = 0 ]'
  t "on the card: the compensated sum is the CPU's compensated sum" all plain kahan_compensated rows
  t "on the card: exp, exp10, log10, pow, tan and tanh are those functions" eval '[ "$(val plain fn_far)" = 0 ]'
  t "on the card, -use_fast_math: the probe measures" card fast
  t "on the card, -use_fast_math: the compensated sum is still the CPU's compensated sum" all fast kahan_compensated rows
  t "on the card, -use_fast_math: that small product is flushed to zero" all fast tiny_zero n
  t "on the card, -use_fast_math: a multiply and an add are joined in the same places" eval 'all fast fma_fused n && all fast sub_fused n && all fast kept_apart n && ! all fast kept_fused n'
  t "on the card, -use_fast_math: the fast exp, exp10, log10, pow, tan and tanh are those functions too, to one part in a thousand" eval '[ "$(val fast fn_far)" = 0 ]'
  t "on the card, --fmad=false: the probe measures" card nofmad
  t "on the card, --fmad=false: a * b + c is the multiply and then the add" eval 'all nofmad fma_apart n && ! all nofmad fma_fused n'
  t "on the card, --fmad=false: nor is a * b - c joined, nor the product that is kept" eval 'all nofmad sub_apart n && ! all nofmad sub_fused n && all nofmad kept_apart n && ! all nofmad kept_fused n'
  for p in plain fast nofmad; do echo "FAST_MATH GPU $p: $(grep -v '^FP_PROBE' "$T/$p.out" 2> /dev/null | tr '\n' ' ')"; done
fi
[ $fails = 0 ] && { echo "FAST_MATH PASS $n checks (clang $v$([ $gpu = 0 ] || echo ", on the card too"))"; exit 0; }
echo "FAST_MATH FAIL $fails of $n (clang $v)"; exit 1
