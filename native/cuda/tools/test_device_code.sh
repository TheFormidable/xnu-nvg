#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# The device code the tree's nvcc writes, where clang by itself would write another than NVIDIA's compiler. With the real
# clang, after tools/xnvg-cuda setup; no GPU needed:
#   - it is optimized whatever the command says about the host's code, unless -G asks to debug it;
#   - by itself (-ptx, -cubin, -fatbin), it goes to the very file the command names, which may be open already;
#   - what a function of the processor says when the card's code is being compiled is no error;
#   - assert works in the card's code, with the macro of Linux and with the Mac's;
#   - sdk_feat_gpu.cu builds for every series of cards;
#   - a constant table of the processor's functions, in sight of other files, is none of the card's code;
#   - __nv_atomic_*, nvcc's own atomic functions, each with every memory order and scope it takes. What is expected is what
#     nvcc 12.9.86 writes. They need a clang whose NVPTX backend writes orders and scopes (23, the one setup brings).
set -u
H=$(cd "$(dirname "$0")" && pwd); V=${NVG_VENDOR_ROOT:-$H/../../../vendor-local}; N=$V/cuda-sdk/bin/nvcc
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; cd "$T"; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; head -12 err 2>/dev/null | cut -c1-300 | sed 's/^/     ! /'; fi; }
ptx() { rm -f out.ptx; "$N" -arch=sm_90 -ptx "$@" -o out.ptx > err 2>&1 || { rm -f out.ptx; return 1; }; }

printf '%s\n' '#include <cuda_runtime.h>' '__global__ void k(float *a, float *b, int n) { for (int i = 0; i < n; i++) a[i] += b[i]; }' > k.cu
for o in "" -O0 -O1 -g; do   # code that is not optimized keeps its variables in memory of its own (__local_depot)
  t "the device code is optimized with ${o:-no -O}" eval 'ptx k.cu $o && ! grep -q __local_depot out.ptx'
done
t "-G leaves it as it is written" eval 'ptx k.cu -G && grep -q __local_depot out.ptx'
for x in ptx:version cubin:ELF fatbin:ELF; do   # Python gives nvcc a file it has open, and reads there what nvcc wrote
  : > dado; exec 3< dado; "$N" -arch=sm_90 -${x%:*} k.cu -o dado > err 2>&1
  t "-${x%:*} writes in the file it is given, when it is there, and not another in its place" eval 'grep -aq "${x#*:}" <&3'; exec 3<&-
done

cat > side.cu <<'CU'
#include <cuda_runtime.h>
#ifdef __CUDA_ARCH__   // how ggml says it, in functions of both sides and of one
#define STOP __trap()
#else
#define STOP __builtin_abort()
#endif
static int f(int x) { if (x) STOP; return x; }
__global__ void k(int *p) { *p = 1; }
int main() {
#ifdef WRONG
  __trap();
#endif
  return f(0);
}
CU
t "a function of the processor is not judged when compiling for the card, as with nvcc" eval '"$N" -arch=sm_90 -c side.cu -o side.o > err 2>&1'
t "and a call to the wrong side is still an error" eval '! "$N" -arch=sm_90 -DWRONG -c side.cu -o side.o > err 2>&1 && grep -q "error: .*__trap" err'

cat > assert.cu <<'CU'
#include <cuda_runtime.h>
#undef NDEBUG
#include <assert.h>
#ifdef MAC   // as Apple's assert.h says it
extern "C" void __assert_rtn(const char *, const char *, int, const char *) __attribute__((noreturn));
#undef assert
#define assert(e) (__builtin_expect(!(e), 0) ? __assert_rtn(__func__, __FILE__, __LINE__, #e) : (void)0)
#endif
__host__ __device__ int both(int v) { assert(v > 5); return v; }
__global__ void k(int *p) { assert(p[0] == 1234); p[1] = both(p[0]); }
int main() { assert(both(6) == 6); return 0; }
CU
for d in "" -DMAC; do
  t "assert stops a kernel, ${d:-as this system writes it}" eval 'ptx assert.cu $d && grep -v "^[.]extern" out.ptx | grep -q "__assertfail" && ! grep -q "__assert_rtn\|__assert_fail" out.ptx'
  t "and the whole program compiles, ${d:-as this system writes it}" eval '"$N" -arch=sm_90 $d -c assert.cu -o assert.o > err 2>&1'
done

cat > table.cu <<'CU'
#include <cuda_runtime.h>
struct ops { bool (*split)(int); int size[9]; };   // an engine's table of what it does with each card, for the rest of its files
extern const ops engine; extern const ops *const engines[1];
__constant__ int sizes[2] = { 3, 5 };
static __global__ void k(int *p) { *p = 1; }
static bool split(int n) { k<<<1, 1>>>(nullptr); return n; }
const ops engine = { split, { 8, 1, 7, 2, 6, 9, 4, 3, 5 } }; const ops *const engines[1] = { &engine };
__global__ void w(int *p) {
#if __clang_major__ >= 23
  *p = engine.size[1];   // known when compiling: nothing is read from the table, with nvcc either; clang 19 and 20 do read it
#endif
#ifdef WRONG
  *p = engine.size[p[1] & 7];
#endif
}
CU
t "a constant table of the processor's functions, for other files to see, stays out of the card's code" eval '"$N" -arch=sm_90 -c table.cu -o table.o > err 2>&1 && strings -a table.o | grep -q "^\.visible \.const" && ! strings -a table.o | grep -q "u64 engine"'
t "unless the card reads it, which is an error" eval '! "$N" -arch=sm_90 -DWRONG -c table.cu -o table.o > err 2>&1 && grep -q "Cannot take address of function" err'

cat > at.cu <<'CU'
#include <cuda_runtime.h>
#define A(o) __NV_ATOMIC_##o
#define S(s) __NV_THREAD_SCOPE_##s
#define K(f, o, s, ...) extern "C" __global__ void f##__##o##__##s(int *p, int v, int *r) { __VA_ARGS__; }
#define LOAD(o, s) K(ld, o, s, *r = __nv_atomic_load_n(p, A(o), S(s)))
#define STORE(o, s) K(st, o, s, __nv_atomic_store_n(p, v, A(o), S(s)))
#define SWAP(o, s) K(exch, o, s, *r = __nv_atomic_exchange_n(p, v, A(o), S(s)))
#define CAS(o, s) K(cas, o, s, int e = 1; *r = __nv_atomic_compare_exchange_n(p, &e, v, false, A(o), A(RELAXED), S(s)); r[1] = e)
#define ADD(o, s) K(add, o, s, *r = __nv_atomic_fetch_add(p, v, A(o), S(s)))
#define SUB(o, s) K(sub, o, s, *r = __nv_atomic_fetch_sub(p, v, A(o), S(s)))
#define AND(o, s) K(and, o, s, *r = __nv_atomic_fetch_and(p, v, A(o), S(s)))
#define OR(o, s) K(or, o, s, *r = __nv_atomic_fetch_or(p, v, A(o), S(s)))
#define XOR(o, s) K(xor, o, s, *r = __nv_atomic_fetch_xor(p, v, A(o), S(s)))
#define MIN(o, s) K(min, o, s, *r = __nv_atomic_fetch_min(p, v, A(o), S(s)))
#define MAX(o, s) K(max, o, s, *r = __nv_atomic_fetch_max(p, v, A(o), S(s)))
#define RMW(o, s) SWAP(o, s) CAS(o, s) ADD(o, s) SUB(o, s) AND(o, s) OR(o, s) XOR(o, s) MIN(o, s) MAX(o, s)
#define ALL(s) LOAD(RELAXED, s) LOAD(CONSUME, s) LOAD(ACQUIRE, s) LOAD(SEQ_CST, s) STORE(RELAXED, s) STORE(RELEASE, s) STORE(SEQ_CST, s) \
  RMW(RELAXED, s) RMW(CONSUME, s) RMW(ACQUIRE, s) RMW(RELEASE, s) RMW(ACQ_REL, s) RMW(SEQ_CST, s)
ALL(THREAD) ALL(BLOCK) ALL(CLUSTER) ALL(DEVICE) ALL(SYSTEM)
CU
# from each kernel, the instructions that name a scope: "ld.acquire.gpu", "fence.sc.sys"; and what its name says they are
cat > orders.awk <<'AWK'
/\.entry/ { k = $0; sub(/.*\.entry /, "", k); sub(/[( ].*/, "", k); if (!(k in got)) { got[k] = ""; names[++m] = k } }
/^[ \t]*(@!?%p[0-9]+[ \t]+)?(ld|st|atom|fence)\./ && /\.(cta|cluster|gpu|sys)[.;]/ {
  l = $0; sub(/^[ \t]*(@!?%p[0-9]+[ \t]+)?/, "", l); sub(/[ \t;].*/, "", l); c = split(l, w, "."); s = w[1]
  for (i = 2; i <= c; i++) if (w[i] ~ /^(relaxed|acquire|release|acq_rel|sc|cta|cluster|gpu|sys)$/) s = s "." w[i]
  got[k] = got[k] (got[k] == "" ? "" : " ") s
}
END {
  split("THREAD cta BLOCK cta CLUSTER cluster DEVICE gpu SYSTEM sys", z, " "); for (i = 1; i < 10; i += 2) scope[z[i]] = z[i + 1]
  split("RELAXED relaxed CONSUME acquire ACQUIRE acquire RELEASE release ACQ_REL acq_rel SEQ_CST acquire", z, " "); for (i = 1; i < 12; i += 2) sem[z[i]] = z[i + 1]
  for (j = 1; j <= m; j++) {
    split(names[j], w, "__"); s = scope[w[3]]; op = w[1] ~ /^(ld|st)$/ ? w[1] : "atom"; o = sem[w[2]]
    if (op == "st" && w[2] == "SEQ_CST") o = "relaxed"
    want = (w[2] == "SEQ_CST" ? "fence.sc." s " " : "") op "." o "." s
    if (got[names[j]] != want) { bad++; if (bad < 9) print names[j] ": " got[names[j]] ", and nvcc: " want }
  }
  print m + 0, bad + 0
}
AWK
v=$("$N" --version | sed -n 's/.*clang version \([0-9]*\).*/\1/p')
if [ "${v:-0}" -ge 23 ]; then
  t "nvcc's atomic functions compile" ptx at.cu
  awk -f orders.awk out.ptx > err 2>/dev/null
  t "each with the order and the scope nvcc writes ($(tail -1 err | cut -d' ' -f1) of them)" eval '[ "$(tail -1 err)" = "305 0" ]'
  cat > more.cu <<'CU'
#include <cuda_runtime.h>
static_assert(__NV_ATOMIC_RELAXED == 0 && __NV_ATOMIC_CONSUME == 1 && __NV_ATOMIC_ACQUIRE == 2 && __NV_ATOMIC_RELEASE == 3 && __NV_ATOMIC_ACQ_REL == 4 && __NV_ATOMIC_SEQ_CST == 5, "orders");
static_assert(__NV_THREAD_SCOPE_THREAD == 0 && __NV_THREAD_SCOPE_BLOCK == 1 && __NV_THREAD_SCOPE_CLUSTER == 2 && __NV_THREAD_SCOPE_DEVICE == 3 && __NV_THREAD_SCOPE_SYSTEM == 4, "scopes");
struct P { int a, b; };
__host__ __device__ int both(int *p) { return __nv_atomic_load_n(p, __NV_ATOMIC_ACQUIRE); }   // no scope: the system's
extern "C" __global__ void k(P *p, float *f, double *d, unsigned long long *u, unsigned char *c, unsigned __int128 *w, int *i) {
  P x, y;
  __nv_atomic_load(p, &x, __NV_ATOMIC_ACQUIRE, __NV_THREAD_SCOPE_DEVICE);
  __nv_atomic_store(p + 1, &x, __NV_ATOMIC_RELEASE, __NV_THREAD_SCOPE_DEVICE);
  __nv_atomic_exchange(p, &x, &y, __NV_ATOMIC_ACQ_REL, __NV_THREAD_SCOPE_DEVICE);
  *i = __nv_atomic_compare_exchange(p, &x, &y, true, __NV_ATOMIC_ACQ_REL, __NV_ATOMIC_ACQUIRE, __NV_THREAD_SCOPE_DEVICE);
  f[1] = __nv_atomic_fetch_add(f, 1, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE);          // the value converts, as with nvcc
  d[1] = __nv_atomic_fetch_add(d, 1, __NV_ATOMIC_SEQ_CST, __NV_THREAD_SCOPE_DEVICE);
  u[1] = __nv_atomic_fetch_max(u, 1, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE);
  __nv_atomic_store_n(c, 3, __NV_ATOMIC_RELEASE, __NV_THREAD_SCOPE_BLOCK);
  w[1] = __nv_atomic_exchange_n(w, 5, __NV_ATOMIC_SEQ_CST, __NV_THREAD_SCOPE_DEVICE);
  __nv_atomic_add(i, 2, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE); __nv_atomic_min(i, 2, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_DEVICE);
  __nv_atomic_thread_fence(__NV_ATOMIC_SEQ_CST, __NV_THREAD_SCOPE_SYSTEM);
  i[1] = both(i);
}
CU
  t "structures, floating point, 1 and 16 bytes, no return, a fence, and in a function for both sides" ptx more.cu
  t "and an object of it, host code included" eval '"$N" -arch=sm_90 -c more.cu -o more.o > err 2>&1'
  t "a card with no clusters takes the whole device for one, as nvcc does" eval '"$N" -arch=sm_75 -ptx at.cu -o out.ptx > err 2>&1 && ! grep -q "[.]cluster[.;]" out.ptx && sed -n "/entry ld__ACQUIRE__CLUSTER/,/^}/p" out.ptx | grep -q "ld[.]acquire[.]gpu"'
else echo "nvcc's atomic functions: not with clang $v, whose backend does not write their orders"; fi
# the program that says at the install whether CUDA works, for each series of cards (sm_75: no card answered when it was built)
for a in 75 86 89 90 120; do
  t "sdk_feat_gpu.cu builds for sm_$a" eval '"$N" -arch=sm_$a -std=c++17 -O2 -c "$H/../sdk_feat_gpu.cu" -o feat.o > err 2>&1'
done
[ $fails = 0 ] && { echo "DEVICE_CODE PASS $n checks"; exit 0; }
echo "DEVICE_CODE FAIL $fails of $n"; exit 1
