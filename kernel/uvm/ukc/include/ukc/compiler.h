/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: compiler helpers, kernel.h arithmetic, err.h, build_bug.h, overflow.h, minmax.h, barriers. */
#ifndef UKC_COMPILER_H
#define UKC_COMPILER_H

#define __user
#define __kernel
#define __iomem
#define __force
#define __rcu
#define __percpu
#define __bitwise
#define __safe
#define __nocast
#define __must_hold(x)
#define __acquires(x)
#define __releases(x)
#define __cond_lock(x, c) (c)
#define __init
#define __exit
#define __initdata
#define __read_mostly
#define __ro_after_init
#define __cacheline_aligned
#define ____cacheline_aligned
#define ____cacheline_aligned_in_smp
#define __visible
#undef __weak
#define __weak                  __attribute__((weak))
#define __always_inline         inline __attribute__((always_inline))
#define noinline                __attribute__((noinline))
#define __noreturn              __attribute__((noreturn))
#define __must_check            __attribute__((warn_unused_result))
#define __maybe_unused          __attribute__((unused))
#define __always_unused         __attribute__((unused))
#define __used                  __attribute__((used))
#define __packed                __attribute__((packed))
#define __aligned(x)            __attribute__((aligned(x)))
#define __printf(a, b)          __attribute__((format(printf, a, b)))
#define __scanf(a, b)           __attribute__((format(scanf, a, b)))
#define __pure                  __attribute__((pure))
#define __cold                  __attribute__((cold))
#define __section(s)            __attribute__((section(s)))
#define __malloc                __attribute__((malloc))
#define __alloc_size(...)
#define __counted_by(m)
#define __randomize_layout
#define __no_randomize_layout
#define notrace
#define asmlinkage
#define fallthrough             __attribute__((fallthrough))
#define __inline__              inline
#define __inline                inline
#define __deprecated
#define __nostackprotector
#define __no_sanitize_address
#define noinstr

#define likely(x)   __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

#define barrier()           __asm__ __volatile__("" ::: "memory")
#define mb()                __asm__ __volatile__("mfence" ::: "memory")
#define rmb()               __asm__ __volatile__("lfence" ::: "memory")
#define wmb()               __asm__ __volatile__("sfence" ::: "memory")
#define smp_mb()            __asm__ __volatile__("lock; addl $0,-4(%%rsp)" ::: "memory", "cc")
#define smp_rmb()           barrier()
#define smp_wmb()           barrier()
#define smp_mb__before_atomic() barrier()
#define smp_mb__after_atomic()  barrier()
#define dma_rmb()           barrier()
#define dma_wmb()           barrier()
#define cpu_relax()         __asm__ __volatile__("pause" ::: "memory")

#define READ_ONCE(x)        (*(const volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, val)  do { *(volatile __typeof__(x) *)&(x) = (val); } while (0)
#define smp_store_release(p, v) do { barrier(); WRITE_ONCE(*(p), (v)); } while (0)
#define smp_load_acquire(p)     ({ __typeof__(*(p)) ___v = READ_ONCE(*(p)); barrier(); ___v; })
#define smp_store_mb(var, value) do { WRITE_ONCE(var, value); smp_mb(); } while (0)
#define ACCESS_ONCE(x)      (*(volatile __typeof__(x) *)&(x))

#define container_of(ptr, type, member) ((type *)(void *)((char *)(ptr) - offsetof(type, member)))
#define container_of_const(ptr, type, member) container_of(ptr, type, member)
#define ARRAY_SIZE(a)       (sizeof(a) / sizeof((a)[0]))
#define __stringify_1(x)    #x
#define __stringify(x)      __stringify_1(x)
#define __same_type(a, b)   __builtin_types_compatible_p(__typeof__(a), __typeof__(b))
#define __is_constexpr(x)   __builtin_constant_p(x)

#define BUILD_BUG_ON(c)         _Static_assert(!(c), "BUILD_BUG_ON(" #c ")")
#define BUILD_BUG_ON_MSG(c, m)  _Static_assert(!(c), m)
#define BUILD_BUG_ON_ZERO(e)    ((int)(sizeof(struct { int:(-!!(e)); })))
#define BUILD_BUG_ON_NOT_POWER_OF_2(n) BUILD_BUG_ON((n) == 0 || (((n) & ((n) - 1)) != 0))
#define BUILD_BUG()             BUILD_BUG_ON(1)
#define static_assert(e, ...)   _Static_assert(e, #e)

#define unreachable()       __builtin_unreachable()

#define min(a, b)           ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a < _b ? _a : _b; })
#define max(a, b)           ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); _a > _b ? _a : _b; })
#define min3(a, b, c)       min(min(a, b), c)
#define max3(a, b, c)       max(max(a, b), c)
#define min_t(t, a, b)      ({ t _a = (a); t _b = (b); _a < _b ? _a : _b; })
#define max_t(t, a, b)      ({ t _a = (a); t _b = (b); _a > _b ? _a : _b; })
#define clamp(v, lo, hi)    min(max(v, lo), hi)
#define clamp_t(t, v, lo, hi) min_t(t, max_t(t, v, lo), hi)
#define clamp_val(v, lo, hi) clamp_t(__typeof__(v), v, lo, hi)
#define swap(a, b)          do { __typeof__(a) _t = (a); (a) = (b); (b) = _t; } while (0)
#define abs(x)              ({ __typeof__(x) _x = (x); _x < 0 ? -_x : _x; })

#define DIV_ROUND_UP(n, d)      (((n) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(n, d)  ((u64)DIV_ROUND_UP((u64)(n), (u64)(d)))
#define DIV_ROUND_CLOSEST(x, d) (((x) + ((d) / 2)) / (d))
#define __ALIGN_MASK(x, m)      (((x) + (m)) & ~(m))
#define ALIGN(x, a)             __ALIGN_MASK(x, (__typeof__(x))(a) - 1)
#define ALIGN_DOWN(x, a)        ((x) & ~((__typeof__(x))(a) - 1))
#define PTR_ALIGN(p, a)         ((__typeof__(p))ALIGN((unsigned long)(p), (a)))
#define IS_ALIGNED(x, a)        (((x) & ((__typeof__(x))(a) - 1)) == 0)
#define round_up(x, y)          ((((x) - 1) | ((__typeof__(x))((y) - 1))) + 1)
#define round_down(x, y)        ((x) & ~((__typeof__(x))((y) - 1)))
#define roundup(x, y)           ((((x) + ((y) - 1)) / (y)) * (y))
#define rounddown(x, y)         ((x) - ((x) % (y)))
#define upper_32_bits(n)        ((u32)(((n) >> 16) >> 16))
#define lower_32_bits(n)        ((u32)((n) & 0xffffffff))
#define do_div(n, base)         ({ u32 __b = (base); u32 __r = (u32)((u64)(n) % __b); (n) = (u64)(n) / __b; __r; })

#define check_add_overflow(a, b, d) __builtin_add_overflow(a, b, d)
#define check_sub_overflow(a, b, d) __builtin_sub_overflow(a, b, d)
#define check_mul_overflow(a, b, d) __builtin_mul_overflow(a, b, d)

#define MAX_ERRNO               4095
#define IS_ERR_VALUE(x)         unlikely((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)
static inline void *ERR_PTR(long error) { return (void *)error; }
static inline long PTR_ERR(const void *ptr) { return (long)ptr; }
static inline bool IS_ERR(const void *ptr) { return IS_ERR_VALUE((unsigned long)ptr); }
static inline bool IS_ERR_OR_NULL(const void *ptr) { return !ptr || IS_ERR_VALUE((unsigned long)ptr); }
static inline void *ERR_CAST(const void *ptr) { return (void *)ptr; }
static inline int PTR_ERR_OR_ZERO(const void *ptr) { return IS_ERR(ptr) ? (int)PTR_ERR(ptr) : 0; }

#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + ((c) > 255 ? 255 : (c)))

#endif
