#pragma once
/* Force-included (-include) on CUDA compiles by clang older than 21. Its CUDA header passes the two arguments of the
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
