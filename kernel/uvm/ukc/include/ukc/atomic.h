/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: atomics (linux/atomic.h), cmpxchg/xchg, refcount_t and kref, over the compiler's __atomic builtins (sequentially
 * consistent for value-returning operations, relaxed for plain read/set, as Linux documents). Header only. */
#ifndef UKC_ATOMIC_H
#define UKC_ATOMIC_H

#define ATOMIC_INIT(i) { (i) }
#define ATOMIC64_INIT(i) { (i) }
#define ATOMIC_LONG_INIT(i) { (i) }

#define xchg(p, v)            __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define cmpxchg(p, o, n)      ({ __typeof__(*(p)) __o = (o); \
                                 __atomic_compare_exchange_n((p), &__o, (n), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); __o; })
#define cmpxchg64(p, o, n)    cmpxchg(p, o, n)
#define cmpxchg_relaxed(p, o, n) cmpxchg(p, o, n)
#define try_cmpxchg(p, po, n) __atomic_compare_exchange_n((p), (po), (n), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)

static inline int atomic_read(const atomic_t *v) { return (int)__atomic_load_n(&v->counter, __ATOMIC_RELAXED); }
static inline int atomic_read_acquire(const atomic_t *v) { return (int)__atomic_load_n(&v->counter, __ATOMIC_ACQUIRE); }
static inline void atomic_set(atomic_t *v, int i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELAXED); }
static inline void atomic_set_release(atomic_t *v, int i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELEASE); }
static inline void atomic_add(int i, atomic_t *v) { __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_sub(int i, atomic_t *v) { __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_inc(atomic_t *v) { atomic_add(1, v); }
static inline void atomic_dec(atomic_t *v) { atomic_sub(1, v); }
static inline void atomic_or(int i, atomic_t *v) { __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_and(int i, atomic_t *v) { __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_add_return(int i, atomic_t *v) { return (int)__atomic_add_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_sub_return(int i, atomic_t *v) { return (int)__atomic_sub_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_inc_return(atomic_t *v) { return atomic_add_return(1, v); }
static inline int atomic_dec_return(atomic_t *v) { return atomic_sub_return(1, v); }
static inline int atomic_fetch_add(int i, atomic_t *v) { return (int)__atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_fetch_sub(int i, atomic_t *v) { return (int)__atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_fetch_or(int i, atomic_t *v) { return (int)__atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_fetch_and(int i, atomic_t *v) { return (int)__atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline int atomic_fetch_inc(atomic_t *v) { return atomic_fetch_add(1, v); }
static inline int atomic_fetch_dec(atomic_t *v) { return atomic_fetch_sub(1, v); }
static inline bool atomic_dec_and_test(atomic_t *v) { return atomic_dec_return(v) == 0; }
static inline bool atomic_inc_and_test(atomic_t *v) { return atomic_inc_return(v) == 0; }
static inline bool atomic_sub_and_test(int i, atomic_t *v) { return atomic_sub_return(i, v) == 0; }
static inline int atomic_xchg(atomic_t *v, int n) { return (int)__atomic_exchange_n(&v->counter, n, __ATOMIC_SEQ_CST); }
static inline int atomic_cmpxchg(atomic_t *v, int o, int n)
{
    __typeof__(v->counter) e = o;
    __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return (int)e;
}
static inline bool atomic_try_cmpxchg(atomic_t *v, int *o, int n)
{
    __typeof__(v->counter) e = *o;
    bool ok = __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    *o = (int)e;
    return ok;
}
static inline bool atomic_add_unless(atomic_t *v, int a, int u)
{
    int c = atomic_read(v);
    do { if (c == u) return false; } while (!atomic_try_cmpxchg(v, &c, c + a));
    return true;
}
static inline bool atomic_inc_not_zero(atomic_t *v) { return atomic_add_unless(v, 1, 0); }

static inline s64 atomic64_read(const atomic64_t *v) { return (s64)__atomic_load_n(&v->counter, __ATOMIC_RELAXED); }
static inline s64 atomic64_read_acquire(const atomic64_t *v) { return (s64)__atomic_load_n(&v->counter, __ATOMIC_ACQUIRE); }
static inline void atomic64_set(atomic64_t *v, s64 i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELAXED); }
static inline void atomic64_set_release(atomic64_t *v, s64 i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELEASE); }
static inline void atomic64_add(s64 i, atomic64_t *v) { __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic64_sub(s64 i, atomic64_t *v) { __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic64_inc(atomic64_t *v) { atomic64_add(1, v); }
static inline void atomic64_dec(atomic64_t *v) { atomic64_sub(1, v); }
static inline void atomic64_or(s64 i, atomic64_t *v) { __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic64_and(s64 i, atomic64_t *v) { __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_add_return(s64 i, atomic64_t *v) { return (s64)__atomic_add_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_sub_return(s64 i, atomic64_t *v) { return (s64)__atomic_sub_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_inc_return(atomic64_t *v) { return atomic64_add_return(1, v); }
static inline s64 atomic64_dec_return(atomic64_t *v) { return atomic64_sub_return(1, v); }
static inline s64 atomic64_fetch_add(s64 i, atomic64_t *v) { return (s64)__atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_fetch_sub(s64 i, atomic64_t *v) { return (s64)__atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_fetch_or(s64 i, atomic64_t *v) { return (s64)__atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_fetch_and(s64 i, atomic64_t *v) { return (s64)__atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_fetch_inc(atomic64_t *v) { return atomic64_fetch_add(1, v); }
static inline s64 atomic64_fetch_dec(atomic64_t *v) { return atomic64_fetch_sub(1, v); }
static inline bool atomic64_dec_and_test(atomic64_t *v) { return atomic64_dec_return(v) == 0; }
static inline bool atomic64_inc_and_test(atomic64_t *v) { return atomic64_inc_return(v) == 0; }
static inline bool atomic64_sub_and_test(s64 i, atomic64_t *v) { return atomic64_sub_return(i, v) == 0; }
static inline s64 atomic64_xchg(atomic64_t *v, s64 n) { return (s64)__atomic_exchange_n(&v->counter, n, __ATOMIC_SEQ_CST); }
static inline s64 atomic64_cmpxchg(atomic64_t *v, s64 o, s64 n)
{
    __typeof__(v->counter) e = o;
    __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return (s64)e;
}
static inline bool atomic64_try_cmpxchg(atomic64_t *v, s64 *o, s64 n)
{
    __typeof__(v->counter) e = *o;
    bool ok = __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    *o = (s64)e;
    return ok;
}
static inline bool atomic64_add_unless(atomic64_t *v, s64 a, s64 u)
{
    s64 c = atomic64_read(v);
    do { if (c == u) return false; } while (!atomic64_try_cmpxchg(v, &c, c + a));
    return true;
}
static inline bool atomic64_inc_not_zero(atomic64_t *v) { return atomic64_add_unless(v, 1, 0); }

static inline long atomic_long_read(const atomic_long_t *v) { return (long)__atomic_load_n(&v->counter, __ATOMIC_RELAXED); }
static inline long atomic_long_read_acquire(const atomic_long_t *v) { return (long)__atomic_load_n(&v->counter, __ATOMIC_ACQUIRE); }
static inline void atomic_long_set(atomic_long_t *v, long i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELAXED); }
static inline void atomic_long_set_release(atomic_long_t *v, long i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELEASE); }
static inline void atomic_long_add(long i, atomic_long_t *v) { __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_long_sub(long i, atomic_long_t *v) { __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_long_inc(atomic_long_t *v) { atomic_long_add(1, v); }
static inline void atomic_long_dec(atomic_long_t *v) { atomic_long_sub(1, v); }
static inline void atomic_long_or(long i, atomic_long_t *v) { __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline void atomic_long_and(long i, atomic_long_t *v) { __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_add_return(long i, atomic_long_t *v) { return (long)__atomic_add_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_sub_return(long i, atomic_long_t *v) { return (long)__atomic_sub_fetch(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_inc_return(atomic_long_t *v) { return atomic_long_add_return(1, v); }
static inline long atomic_long_dec_return(atomic_long_t *v) { return atomic_long_sub_return(1, v); }
static inline long atomic_long_fetch_add(long i, atomic_long_t *v) { return (long)__atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_fetch_sub(long i, atomic_long_t *v) { return (long)__atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_fetch_or(long i, atomic_long_t *v) { return (long)__atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_fetch_and(long i, atomic_long_t *v) { return (long)__atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); }
static inline long atomic_long_fetch_inc(atomic_long_t *v) { return atomic_long_fetch_add(1, v); }
static inline long atomic_long_fetch_dec(atomic_long_t *v) { return atomic_long_fetch_sub(1, v); }
static inline bool atomic_long_dec_and_test(atomic_long_t *v) { return atomic_long_dec_return(v) == 0; }
static inline bool atomic_long_inc_and_test(atomic_long_t *v) { return atomic_long_inc_return(v) == 0; }
static inline bool atomic_long_sub_and_test(long i, atomic_long_t *v) { return atomic_long_sub_return(i, v) == 0; }
static inline long atomic_long_xchg(atomic_long_t *v, long n) { return (long)__atomic_exchange_n(&v->counter, n, __ATOMIC_SEQ_CST); }
static inline long atomic_long_cmpxchg(atomic_long_t *v, long o, long n)
{
    __typeof__(v->counter) e = o;
    __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return (long)e;
}
static inline bool atomic_long_try_cmpxchg(atomic_long_t *v, long *o, long n)
{
    __typeof__(v->counter) e = *o;
    bool ok = __atomic_compare_exchange_n(&v->counter, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    *o = (long)e;
    return ok;
}
static inline bool atomic_long_add_unless(atomic_long_t *v, long a, long u)
{
    long c = atomic_long_read(v);
    do { if (c == u) return false; } while (!atomic_long_try_cmpxchg(v, &c, c + a));
    return true;
}
static inline bool atomic_long_inc_not_zero(atomic_long_t *v) { return atomic_long_add_unless(v, 1, 0); }

static inline int atomic_dec_if_positive(atomic_t *v)
{
    int c = atomic_read(v);
    do { if (c <= 0) return c - 1; } while (!atomic_try_cmpxchg(v, &c, c - 1));
    return c - 1;
}
#define atomic_cmpxchg_relaxed atomic_cmpxchg
#define atomic64_cmpxchg_relaxed atomic64_cmpxchg
#define atomic_long_cmpxchg_relaxed atomic_long_cmpxchg

/* refcount_t: saturating counter; Linux WARNs and saturates instead of wrapping. */
typedef struct { atomic_t refs; } refcount_t;
#define REFCOUNT_INIT(n) { .refs = ATOMIC_INIT(n) }
void ukc_refcount_warn(const char *what);
static inline void refcount_set(refcount_t *r, int n) { atomic_set(&r->refs, n); }
static inline unsigned int refcount_read(const refcount_t *r) { return (unsigned int)atomic_read(&r->refs); }
static inline void refcount_inc(refcount_t *r) { if (atomic_fetch_inc(&r->refs) <= 0) ukc_refcount_warn("increment on 0"); }
static inline bool refcount_inc_not_zero(refcount_t *r) { return atomic_inc_not_zero(&r->refs); }
static inline bool refcount_dec_and_test(refcount_t *r)
{
    int old = atomic_fetch_dec(&r->refs);
    if (old <= 0) ukc_refcount_warn("decrement below 0");
    return old == 1;
}
static inline void refcount_dec(refcount_t *r) { if (atomic_fetch_dec(&r->refs) <= 1) ukc_refcount_warn("decrement to 0"); }

struct kref { refcount_t refcount; };
#define KREF_INIT(n) { .refcount = REFCOUNT_INIT(n) }
static inline void kref_init(struct kref *k) { refcount_set(&k->refcount, 1); }
static inline unsigned int kref_read(const struct kref *k) { return refcount_read(&k->refcount); }
static inline void kref_get(struct kref *k) { refcount_inc(&k->refcount); }
static inline int kref_get_unless_zero(struct kref *k) { return refcount_inc_not_zero(&k->refcount); }
static inline int kref_put(struct kref *k, void (*release)(struct kref *k))
{
    if (refcount_dec_and_test(&k->refcount)) { release(k); return 1; }
    return 0;
}

#endif
