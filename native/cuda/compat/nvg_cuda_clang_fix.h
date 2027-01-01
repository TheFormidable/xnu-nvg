#pragma once
/* Force-included (-include) on CUDA compiles, after clang's own CUDA wrapper and the toolkit headers it brings: what
 * clang gets wrong in CUDA and can be put right, or at least stopped, from a header.
 *
 * clang older than 21: its CUDA header passes the two arguments of the
 * warp reduction builtins in the wrong order (__nvvm_redux_sync_*(mask, value) where the builtin takes value, mask),
 * so `redux.sync` receives the data as its member mask and the card raises an illegal instruction parameter
 * (Xid 13). clang 21 has the order right. These overloads call the builtins in the right order and take the
 * names the CUDA headers document. */
#if defined(__clang__) && defined(__CUDA__) && __clang_major__ < 21 && (!defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 800)
#define NVG_REDUX_ static __attribute__((device)) inline __attribute__((always_inline))
NVG_REDUX_ unsigned __nvg_reduce_add_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_add(v, m); }
NVG_REDUX_ unsigned __nvg_reduce_min_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_umin(v, m); }
NVG_REDUX_ unsigned __nvg_reduce_max_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_umax(v, m); }
NVG_REDUX_ int __nvg_reduce_min_sync(unsigned m, int v) { return __nvvm_redux_sync_min(v, m); }
NVG_REDUX_ int __nvg_reduce_max_sync(unsigned m, int v) { return __nvvm_redux_sync_max(v, m); }
NVG_REDUX_ unsigned __nvg_reduce_or_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_or(v, m); }
NVG_REDUX_ unsigned __nvg_reduce_and_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_and(v, m); }
NVG_REDUX_ unsigned __nvg_reduce_xor_sync(unsigned m, unsigned v) { return __nvvm_redux_sync_xor(v, m); }
#undef NVG_REDUX_
#define __reduce_add_sync __nvg_reduce_add_sync
#define __reduce_min_sync __nvg_reduce_min_sync
#define __reduce_max_sync __nvg_reduce_max_sync
#define __reduce_or_sync __nvg_reduce_or_sync
#define __reduce_and_sync __nvg_reduce_and_sync
#define __reduce_xor_sync __nvg_reduce_xor_sync
#endif

/* tanhf with nvcc's -use_fast_math is libdevice's __nv_fast_tanhf: the card's own instruction on sm_75 and later,
 * libdevice's exact tanh on an older card. libdevice says it with an intrinsic that LLVM knows from 22 on. An older
 * clang leaves a call to a function that does not exist, and NVIDIA's PTX compiler refuses the file. For such a
 * clang the compiler driver gives tanhf this function instead (-D__nv_tanhf=__nvg_fast_tanhf, device code only),
 * which is the same thing written out. */
#if defined(__clang__) && defined(__CUDA__) && defined(__CUDA_ARCH__) && defined(__nv_tanhf)
#pragma push_macro("__nv_tanhf")
#undef __nv_tanhf
extern "C" __attribute__((device)) float __nv_tanhf(float);
extern "C" __attribute__((device)) inline __attribute__((always_inline)) float __nvg_fast_tanhf(float a) {
#if __CUDA_ARCH__ >= 750
  float r;
  __asm__("tanh.approx.f32 %0, %1;" : "=f"(r) : "f"(a));
  return r;
#else
  return __nv_tanhf(a);
#endif
}
#pragma pop_macro("__nv_tanhf")
#endif

/* __nv_atomic_*: atomic functions nvcc has built in (from CUDA 12.8 on) and no header declares. These are the same over
 * clang's scoped atomics, and what LLVM writes for them is what nvcc writes: each load, store, atom and fence with its
 * order and scope (tools/test_device_code.sh). Two things are said here as nvcc says them: a sequentially consistent one
 * is a fence and an acquire (a relaxed store), and on a card with no clusters a cluster is the whole device. LLVM's NVPTX
 * backend writes the orders of every one of them in 23; in 20 it does not, so there they stay unknown and do not compile. */
#if defined(__clang__) && defined(__CUDA__) && __clang_major__ >= 23
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Watomic-alignment"   // said of every 16-byte one: the card has them, from sm_90 on
enum { __NV_ATOMIC_RELAXED, __NV_ATOMIC_CONSUME, __NV_ATOMIC_ACQUIRE, __NV_ATOMIC_RELEASE, __NV_ATOMIC_ACQ_REL, __NV_ATOMIC_SEQ_CST };   // clang's __ATOMIC_*
enum { __NV_THREAD_SCOPE_THREAD, __NV_THREAD_SCOPE_BLOCK, __NV_THREAD_SCOPE_CLUSTER, __NV_THREAD_SCOPE_DEVICE, __NV_THREAD_SCOPE_SYSTEM };
#define NVG_AT_ static __attribute__((host)) __attribute__((device)) inline __attribute__((always_inline))
#define NVG_S_ int s = __NV_THREAD_SCOPE_SYSTEM
#define NVG_V_ typename __nvg_same<T>::type   // the value converts to what the pointer points to
template <class T> struct __nvg_same { typedef T type; };
NVG_AT_ constexpr int __nvg_scope(int s) {
  return s == __NV_THREAD_SCOPE_SYSTEM ? __MEMORY_SCOPE_SYSTEM : s == __NV_THREAD_SCOPE_DEVICE ? __MEMORY_SCOPE_DEVICE
#if defined(__CUDA_ARCH__) && __CUDA_ARCH__ < 900
       : s == __NV_THREAD_SCOPE_CLUSTER ? __MEMORY_SCOPE_DEVICE
#else
       : s == __NV_THREAD_SCOPE_CLUSTER ? __MEMORY_SCOPE_CLUSTR
#endif
       : __MEMORY_SCOPE_WRKGRP;
}
NVG_AT_ int __nvg_order(int o, int s) {
  if (o != __NV_ATOMIC_SEQ_CST) return o;
  __scoped_atomic_thread_fence(__ATOMIC_SEQ_CST, __nvg_scope(s));
  return __ATOMIC_ACQUIRE;
}
template <class T> NVG_AT_ T __nv_atomic_load_n(T *p, int o, NVG_S_) { return __scoped_atomic_load_n(p, __nvg_order(o, s), __nvg_scope(s)); }
template <class T> NVG_AT_ void __nv_atomic_store_n(T *p, NVG_V_ v, int o, NVG_S_) {
  o = __nvg_order(o, s);
  __scoped_atomic_store_n(p, v, o == __ATOMIC_ACQUIRE ? __ATOMIC_RELAXED : o, __nvg_scope(s));
}
template <class T> NVG_AT_ T __nv_atomic_exchange_n(T *p, NVG_V_ v, int o, NVG_S_) { return __scoped_atomic_exchange_n(p, v, __nvg_order(o, s), __nvg_scope(s)); }
template <class T> NVG_AT_ bool __nv_atomic_compare_exchange_n(T *p, T *e, NVG_V_ d, bool weak, int o, int f, NVG_S_) {
  o = __nvg_order(o, s);
  return __scoped_atomic_compare_exchange_n(p, e, d, weak, o, f == __NV_ATOMIC_SEQ_CST ? __ATOMIC_ACQUIRE : f, __nvg_scope(s));
}
#define NVG_OP_(op) \
  template <class T> NVG_AT_ T __nv_atomic_fetch_##op(T *p, NVG_V_ v, int o, NVG_S_) { return __scoped_atomic_fetch_##op(p, v, __nvg_order(o, s), __nvg_scope(s)); } \
  template <class T> NVG_AT_ void __nv_atomic_##op(T *p, NVG_V_ v, int o, NVG_S_) { __nv_atomic_fetch_##op(p, v, o, s); }
NVG_OP_(add) NVG_OP_(sub) NVG_OP_(and) NVG_OP_(or) NVG_OP_(xor) NVG_OP_(min) NVG_OP_(max)
#undef NVG_OP_
NVG_AT_ void __nv_atomic_thread_fence(int o, NVG_S_) { __scoped_atomic_thread_fence(o, __nvg_scope(s)); }
/* The ones that take what they read and write by its address take any type of 1, 2, 4, 8 or 16 bytes: as an integer of
 * that size, whose alignment is what the card needs */
template <int N> struct __nvg_bits {};
template <> struct __nvg_bits<1> { typedef unsigned char type; };
template <> struct __nvg_bits<2> { typedef unsigned short type; };
template <> struct __nvg_bits<4> { typedef unsigned type; };
template <> struct __nvg_bits<8> { typedef unsigned long long type; };
template <> struct __nvg_bits<16> { typedef unsigned __int128 type; };
#define NVG_B_ typename __nvg_bits<sizeof(T)>::type
template <class T> NVG_AT_ void __nv_atomic_load(T *p, T *r, int o, NVG_S_) { NVG_B_ b = __nv_atomic_load_n((NVG_B_ *)p, o, s); __builtin_memcpy(r, &b, sizeof b); }
template <class T> NVG_AT_ void __nv_atomic_store(T *p, T *v, int o, NVG_S_) { NVG_B_ b; __builtin_memcpy(&b, v, sizeof b); __nv_atomic_store_n((NVG_B_ *)p, b, o, s); }
template <class T> NVG_AT_ void __nv_atomic_exchange(T *p, T *v, T *r, int o, NVG_S_) {
  NVG_B_ b; __builtin_memcpy(&b, v, sizeof b);
  b = __nv_atomic_exchange_n((NVG_B_ *)p, b, o, s); __builtin_memcpy(r, &b, sizeof b);
}
template <class T> NVG_AT_ bool __nv_atomic_compare_exchange(T *p, T *e, T *d, bool weak, int o, int f, NVG_S_) {
  NVG_B_ b, c; __builtin_memcpy(&b, e, sizeof b); __builtin_memcpy(&c, d, sizeof c);
  bool done = __nv_atomic_compare_exchange_n((NVG_B_ *)p, &b, c, weak, o, f, s); __builtin_memcpy(e, &b, sizeof b);
  return done;
}
#undef NVG_B_
#undef NVG_V_
#undef NVG_S_
#undef NVG_AT_
#pragma clang diagnostic pop
#endif

/* What nvcc gives a kernel and clang does not. tools/test_device_api.py tries every function the toolkit declares. */
#if defined(__clang__) && defined(__CUDA__) && defined(__CUDA_RUNTIME_H__)
#include <new>   /* new and delete: nvcc needs no header for them */
#include <time.h>   /* nor for the clock_t of clock() */
#define NVG_D_ static __attribute__((device)) inline __attribute__((always_inline))
#define NVG_C_ extern "C" __attribute__((device)) inline __attribute__((always_inline))
NVG_D_ double nan(const char *) { return __builtin_nan(""); }   /* clang declares these two and never writes them */
NVG_D_ float nanf(const char *) { return __builtin_nanf(""); }
NVG_C_ unsigned short __nv_bswap16_impl(unsigned short v) { return __builtin_bswap16(v); }
NVG_C_ unsigned __nv_bswap32_impl(unsigned v) { return __builtin_bswap32(v); }
NVG_C_ unsigned long long __nv_bswap64_impl(unsigned long long v) { return __builtin_bswap64(v); }
NVG_C_ unsigned __nv_isGridConstant_impl(const void *p) {
  unsigned r = 0;
  asm("{ .reg .pred q; isspacep.param q, %1; selp.b32 %0, 1, 0, q; }" : "=r"(r) : "l"(p));
  return r;
}
/* assert: clang writes the card's side of the function Linux's macro calls, and the Mac's macro calls another */
NVG_C_ void __assert_rtn(const char *function, const char *file, int line, const char *what) { __assertfail(what, file, (unsigned)line, function, 1); }
extern "C" __attribute__((device)) void *__cuda_syscall_aligned_malloc(__SIZE_TYPE__ size, __SIZE_TYPE__ align);
NVG_D_ void *__nv_aligned_device_malloc(__SIZE_TYPE__ size, __SIZE_TYPE__ align) { return __cuda_syscall_aligned_malloc(size, align); }

/* atomicCAS and atomicExch of 16 bytes, from sm_90 on */
#if __clang_major__ >= 23 && (!defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 900)
template <class T, bool = sizeof(T) == 16 && __is_trivially_copyable(T)> struct __nvg_16 {};
template <class T> struct __nvg_16<T, true> { typedef T type; };
#define NVG_16_(name, scope) \
  template <class T> NVG_D_ typename __nvg_16<T>::type atomicCAS##name(T *p, T e, T v) { \
    __nv_atomic_compare_exchange(p, &e, &v, false, __NV_ATOMIC_RELAXED, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_##scope); return e; } \
  template <class T> NVG_D_ typename __nvg_16<T>::type atomicExch##name(T *p, T v) { \
    T r; __nv_atomic_exchange(p, &v, &r, __NV_ATOMIC_RELAXED, __NV_THREAD_SCOPE_##scope); return r; }
NVG_16_(, DEVICE) NVG_16_(_block, BLOCK) NVG_16_(_system, SYSTEM)
#undef NVG_16_
#endif

/* two floats in one instruction, from sm_100 on */
#if !defined(__CUDA_ARCH__) || __CUDA_ARCH__ >= 1000
#define NVG_F2_(name, op, params, in, ...) NVG_D_ float2 name params { \
  long long r = 0; \
  if (__nvvm_reflect("__CUDA_FTZ")) asm(op ".ftz.f32x2 %0, " in ";" : "=l"(r) : __VA_ARGS__); else asm(op ".f32x2 %0, " in ";" : "=l"(r) : __VA_ARGS__); \
  return __builtin_bit_cast(float2, r); }
#define NVG_L_(x) "l"(__builtin_bit_cast(long long, x))
#define NVG_R_(r, ptx) \
  NVG_F2_(__fadd2_##r, "add." ptx, (float2 a, float2 b), "%1, %2", NVG_L_(a), NVG_L_(b)) \
  NVG_F2_(__fmul2_##r, "mul." ptx, (float2 a, float2 b), "%1, %2", NVG_L_(a), NVG_L_(b)) \
  NVG_F2_(__ffma2_##r, "fma." ptx, (float2 a, float2 b, float2 c), "%1, %2, %3", NVG_L_(a), NVG_L_(b), NVG_L_(c))
NVG_R_(rn, "rn") NVG_R_(rz, "rz") NVG_R_(ru, "rp") NVG_R_(rd, "rm")
#undef NVG_R_
#undef NVG_L_
#undef NVG_F2_
#endif
#undef NVG_C_
#undef NVG_D_
#endif

/* __cluster_dims__(x, y, z) on a kernel: no clang this toolkit has been used with carries it to the device code.
 * 19 and 20 do not know the attribute; 23.1.7 takes it and writes no .reqnctapercluster in the PTX, without a
 * warning. The kernel would then be launched with clusters of one block (one engine built that way raised Xid 13,
 * out of range address, on the card). So a kernel declared with it does not compile here. The shape of the cluster
 * can be given when launching instead (cudaLaunchKernelEx with cudaLaunchAttributeClusterDimension): a program that
 * does so says it with -DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH, and the declaration is left as the toolkit writes it. */
#if !defined(NVG_CUDA_CLUSTER_DIMS_AT_LAUNCH)
#undef __cluster_dims__
#define __cluster_dims__(...) _Pragma("GCC error \"__cluster_dims__ is not carried to the device code by clang: the kernel would run with clusters of one block. Give the cluster shape when launching (cudaLaunchKernelEx with cudaLaunchAttributeClusterDimension) and compile with -DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH\"")
#endif
