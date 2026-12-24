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
