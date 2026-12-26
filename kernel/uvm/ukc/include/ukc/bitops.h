/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: bit operations, bitmaps and find_bit (linux/bitops.h, linux/bitmap.h, linux/find.h), log2.h, hash.h, jhash.h,
 * sort.h. Single-bit atomics are __atomic builtins; the bitmap and find routines are in src/ukc_bitmap.c. */
#ifndef UKC_BITOPS_H
#define UKC_BITOPS_H

#define BIT(nr)             (1UL << (nr))
#define BIT_ULL(nr)         (1ULL << (nr))
#define BIT_MASK(nr)        (1UL << ((nr) % BITS_PER_LONG))
#define BIT_WORD(nr)        ((nr) / BITS_PER_LONG)
#define GENMASK(h, l)       (((~0UL) - (1UL << (l)) + 1) & (~0UL >> (BITS_PER_LONG - 1 - (h))))
#define GENMASK_ULL(h, l)   (((~0ULL) - (1ULL << (l)) + 1) & (~0ULL >> (BITS_PER_LONG_LONG - 1 - (h))))
#define BITS_TO_LONGS(n)    DIV_ROUND_UP(n, BITS_PER_LONG)
#define BITS_TO_U64(n)      DIV_ROUND_UP(n, 64)
#define DECLARE_BITMAP(name, bits) unsigned long name[BITS_TO_LONGS(bits)]

static inline void set_bit(long nr, volatile unsigned long *a)   { __atomic_fetch_or((unsigned long *)&a[BIT_WORD(nr)], BIT_MASK(nr), __ATOMIC_SEQ_CST); }
static inline void clear_bit(long nr, volatile unsigned long *a) { __atomic_fetch_and((unsigned long *)&a[BIT_WORD(nr)], ~BIT_MASK(nr), __ATOMIC_SEQ_CST); }
static inline void change_bit(long nr, volatile unsigned long *a) { __atomic_fetch_xor((unsigned long *)&a[BIT_WORD(nr)], BIT_MASK(nr), __ATOMIC_SEQ_CST); }
static inline bool test_and_set_bit(long nr, volatile unsigned long *a)
{ return (__atomic_fetch_or((unsigned long *)&a[BIT_WORD(nr)], BIT_MASK(nr), __ATOMIC_SEQ_CST) & BIT_MASK(nr)) != 0; }
static inline bool test_and_clear_bit(long nr, volatile unsigned long *a)
{ return (__atomic_fetch_and((unsigned long *)&a[BIT_WORD(nr)], ~BIT_MASK(nr), __ATOMIC_SEQ_CST) & BIT_MASK(nr)) != 0; }
static inline bool test_and_set_bit_lock(long nr, volatile unsigned long *a) { return test_and_set_bit(nr, a); }
static inline void clear_bit_unlock(long nr, volatile unsigned long *a) { clear_bit(nr, a); }
static inline void __set_bit(long nr, volatile unsigned long *a)   { ((unsigned long *)a)[BIT_WORD(nr)] |= BIT_MASK(nr); }
static inline void __clear_bit(long nr, volatile unsigned long *a) { ((unsigned long *)a)[BIT_WORD(nr)] &= ~BIT_MASK(nr); }
static inline void __change_bit(long nr, volatile unsigned long *a) { ((unsigned long *)a)[BIT_WORD(nr)] ^= BIT_MASK(nr); }
static inline bool __test_and_set_bit(long nr, volatile unsigned long *a)
{ bool o = (a[BIT_WORD(nr)] & BIT_MASK(nr)) != 0; __set_bit(nr, a); return o; }
static inline bool __test_and_clear_bit(long nr, volatile unsigned long *a)
{ bool o = (a[BIT_WORD(nr)] & BIT_MASK(nr)) != 0; __clear_bit(nr, a); return o; }
static inline bool test_bit(long nr, const volatile unsigned long *a) { return (READ_ONCE(a[BIT_WORD(nr)]) & BIT_MASK(nr)) != 0; }
#define assign_bit(nr, a, v)   ((v) ? set_bit(nr, a) : clear_bit(nr, a))
#define __assign_bit(nr, a, v) ((v) ? __set_bit(nr, a) : __clear_bit(nr, a))

/* ffs/fls family: Linux semantics (ffs/fls 1-based with 0 for 0; __ffs/__fls 0-based, undefined for 0). */
static inline int ffs(int x) { return __builtin_ffs(x); }
static inline int fls(unsigned int x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; }
static inline unsigned long __ffs(unsigned long x) { return (unsigned long)__builtin_ctzl(x); }
static inline unsigned long __fls(unsigned long x) { return (unsigned long)(63 - __builtin_clzl(x)); }
static inline unsigned long ffz(unsigned long x) { return __ffs(~x); }
static inline unsigned int __ffs64(u64 x) { return (unsigned int)__builtin_ctzll(x); }
static inline unsigned int hweight8(unsigned int w)  { return (unsigned int)__builtin_popcount(w & 0xff); }
static inline unsigned int hweight16(unsigned int w) { return (unsigned int)__builtin_popcount(w & 0xffff); }
static inline unsigned int hweight32(unsigned int w) { return (unsigned int)__builtin_popcount(w); }
static inline unsigned long hweight64(u64 w) { return (unsigned long)__builtin_popcountll(w); }
static inline unsigned long hweight_long(unsigned long w) { return (unsigned long)__builtin_popcountl(w); }
static inline u32 ror32(u32 w, unsigned int s) { return (w >> (s & 31)) | (w << ((-s) & 31)); }
static inline u32 rol32(u32 w, unsigned int s) { return (w << (s & 31)) | (w >> ((-s) & 31)); }
static inline u64 rol64(u64 w, unsigned int s) { return (w << (s & 63)) | (w >> ((-s) & 63)); }

#define ilog2(n)                  ((n) ? (int)(63 - __builtin_clzll((u64)(n))) : -1)
#define is_power_of_2(n)          ((n) != 0 && (((n) & ((n) - 1)) == 0))
#define roundup_pow_of_two(n)     ((n) <= 1 ? 1UL : 1UL << fls64((u64)(n) - 1))
#define rounddown_pow_of_two(n)   (1UL << ilog2(n))
#define order_base_2(n)           ((n) > 1 ? ilog2((n) - 1) + 1 : 0)
static inline int get_count_order(unsigned int count) { return count == 0 ? -1 : fls(count - 1); }
static inline int get_count_order_long(unsigned long l) { return l == 0 ? -1 : fls64(l - 1); }

/* find_bit (src/ukc_bitmap.c): size when nothing is found, as Linux. */
unsigned long _find_first_bit(const unsigned long *a, unsigned long size);
unsigned long _find_first_zero_bit(const unsigned long *a, unsigned long size);
unsigned long _find_next_bit(const unsigned long *a, unsigned long size, unsigned long off);
unsigned long _find_next_zero_bit(const unsigned long *a, unsigned long size, unsigned long off);
unsigned long _find_last_bit(const unsigned long *a, unsigned long size);
#define find_first_bit(a, s)          _find_first_bit(a, s)
#define find_first_zero_bit(a, s)     _find_first_zero_bit(a, s)
#define find_next_bit(a, s, o)        _find_next_bit(a, s, o)
#define find_next_zero_bit(a, s, o)   _find_next_zero_bit(a, s, o)
#define find_last_bit(a, s)           _find_last_bit(a, s)
#define for_each_set_bit(bit, a, size) \
    for ((bit) = find_first_bit((a), (size)); (bit) < (size); (bit) = find_next_bit((a), (size), (bit) + 1))
#define for_each_clear_bit(bit, a, size) \
    for ((bit) = find_first_zero_bit((a), (size)); (bit) < (size); (bit) = find_next_zero_bit((a), (size), (bit) + 1))
#define for_each_set_bit_from(bit, a, size) \
    for ((bit) = find_next_bit((a), (size), (bit)); (bit) < (size); (bit) = find_next_bit((a), (size), (bit) + 1))
#define for_each_clear_bit_from(bit, a, size) \
    for ((bit) = find_next_zero_bit((a), (size), (bit)); (bit) < (size); (bit) = find_next_zero_bit((a), (size), (bit) + 1))

/* bitmaps: bits past nbits in the last word are don't-care on input, as Linux. */
void bitmap_zero(unsigned long *dst, unsigned int nbits);
void bitmap_fill(unsigned long *dst, unsigned int nbits);
void bitmap_copy(unsigned long *dst, const unsigned long *src, unsigned int nbits);
bool bitmap_and(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits);
void bitmap_or(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits);
void bitmap_xor(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits);
bool bitmap_andnot(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits);
void bitmap_complement(unsigned long *dst, const unsigned long *src, unsigned int nbits);
bool bitmap_equal(const unsigned long *a, const unsigned long *b, unsigned int nbits);
bool bitmap_intersects(const unsigned long *a, const unsigned long *b, unsigned int nbits);
bool bitmap_subset(const unsigned long *a, const unsigned long *b, unsigned int nbits);
bool bitmap_empty(const unsigned long *src, unsigned int nbits);
bool bitmap_full(const unsigned long *src, unsigned int nbits);
unsigned int bitmap_weight(const unsigned long *src, unsigned int nbits);
void bitmap_set(unsigned long *map, unsigned int start, unsigned int len);
void bitmap_clear(unsigned long *map, unsigned int start, unsigned int len);
void bitmap_shift_left(unsigned long *dst, const unsigned long *src, unsigned int shift, unsigned int nbits);
void bitmap_shift_right(unsigned long *dst, const unsigned long *src, unsigned int shift, unsigned int nbits);
unsigned long *bitmap_alloc(unsigned int nbits, gfp_t flags);
unsigned long *bitmap_zalloc(unsigned int nbits, gfp_t flags);
void bitmap_free(const unsigned long *bitmap);

/* hash.h / jhash.h / stringhash.h (src/ukc_lib.c for jhash: Bob Jenkins' public-domain lookup3) */
#define GOLDEN_RATIO_32 0x61C88647U
#define GOLDEN_RATIO_64 0x61C8864680B583EBULL
static inline u32 __hash_32(u32 val) { return val * GOLDEN_RATIO_32; }
static inline u32 hash_32(u32 val, unsigned int bits) { return __hash_32(val) >> (32 - bits); }
static inline u32 hash_64(u64 val, unsigned int bits) { return (u32)((val * GOLDEN_RATIO_64) >> (64 - bits)); }
#define hash_long(val, bits) hash_64(val, bits)
static inline u32 hash_ptr(const void *ptr, unsigned int bits) { return hash_long((unsigned long)ptr, bits); }
u32 jhash(const void *key, u32 length, u32 initval);
u32 jhash2(const u32 *k, u32 length, u32 initval);
u32 jhash_1word(u32 a, u32 initval);
u32 jhash_2words(u32 a, u32 b, u32 initval);
u32 jhash_3words(u32 a, u32 b, u32 c, u32 initval);

void sort(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *),
          void (*swap)(void *, void *, int));
void sort_r(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *, const void *),
            void (*swap)(void *, void *, int), const void *priv);

#endif
