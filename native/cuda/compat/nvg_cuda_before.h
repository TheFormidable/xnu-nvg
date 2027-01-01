/* Read before clang's own CUDA header (-imacros: only its macros stay), unlike nvg_cuda_clang_fix.h.
 *
 * atomicAdd and the rest that name no scope are atomic for the card. LLVM 23 writes them atomic for the whole system, which
 * is another instruction: the builtins that clang's CUDA header makes them of get here the scope nvcc gives them
 * (tools/test_device_api.py). Before 23, LLVM wrote no scope, which is the card's. */
#if defined(__CUDA__) && defined(__NVPTX__) && __clang_major__ >= 23
#define __nvg_card __ATOMIC_RELAXED, __MEMORY_SCOPE_DEVICE
#define __nvg_cas(p, c, v) ({ __typeof__(*(p)) e_ = c; __scoped_atomic_compare_exchange_n(p, &e_, v, false, __ATOMIC_RELAXED, __nvg_card); e_; })
#define __nvvm_atom_add_gen_d(p, v) __scoped_atomic_fetch_add(p, v, __nvg_card)
#define __nvvm_atom_add_gen_f(p, v) __scoped_atomic_fetch_add(p, v, __nvg_card)
#define __nvvm_atom_add_gen_i(p, v) __scoped_atomic_fetch_add(p, v, __nvg_card)
#define __nvvm_atom_add_gen_ll(p, v) __scoped_atomic_fetch_add(p, v, __nvg_card)
#define __nvvm_atom_and_gen_i(p, v) __scoped_atomic_fetch_and(p, v, __nvg_card)
#define __nvvm_atom_and_gen_ll(p, v) __scoped_atomic_fetch_and(p, v, __nvg_card)
#define __nvvm_atom_or_gen_i(p, v) __scoped_atomic_fetch_or(p, v, __nvg_card)
#define __nvvm_atom_or_gen_ll(p, v) __scoped_atomic_fetch_or(p, v, __nvg_card)
#define __nvvm_atom_xor_gen_i(p, v) __scoped_atomic_fetch_xor(p, v, __nvg_card)
#define __nvvm_atom_xor_gen_ll(p, v) __scoped_atomic_fetch_xor(p, v, __nvg_card)
#define __nvvm_atom_max_gen_i(p, v) __scoped_atomic_fetch_max(p, v, __nvg_card)
#define __nvvm_atom_max_gen_ll(p, v) __scoped_atomic_fetch_max(p, v, __nvg_card)
#define __nvvm_atom_max_gen_ui(p, v) __scoped_atomic_fetch_max(p, v, __nvg_card)
#define __nvvm_atom_max_gen_ull(p, v) __scoped_atomic_fetch_max(p, v, __nvg_card)
#define __nvvm_atom_min_gen_i(p, v) __scoped_atomic_fetch_min(p, v, __nvg_card)
#define __nvvm_atom_min_gen_ll(p, v) __scoped_atomic_fetch_min(p, v, __nvg_card)
#define __nvvm_atom_min_gen_ui(p, v) __scoped_atomic_fetch_min(p, v, __nvg_card)
#define __nvvm_atom_min_gen_ull(p, v) __scoped_atomic_fetch_min(p, v, __nvg_card)
#define __nvvm_atom_inc_gen_ui(p, v) __scoped_atomic_fetch_uinc(p, v, __nvg_card)
#define __nvvm_atom_dec_gen_ui(p, v) __scoped_atomic_fetch_udec(p, v, __nvg_card)
#define __nvvm_atom_xchg_gen_i(p, v) __scoped_atomic_exchange_n(p, v, __nvg_card)
#define __nvvm_atom_xchg_gen_ll(p, v) __scoped_atomic_exchange_n(p, v, __nvg_card)
#define __nvvm_atom_cas_gen_i(p, c, v) __nvg_cas(p, c, v)
#define __nvvm_atom_cas_gen_ll(p, c, v) __nvg_cas(p, c, v)
#define __nvvm_atom_cas_gen_us(p, c, v) __nvg_cas(p, c, v)
#endif
