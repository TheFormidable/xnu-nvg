// SPDX-License-Identifier: GPL-3.0-only
// ukc: find_bit and bitmap operations (ukc/bitops.h), with Linux's documented semantics: the find routines return
// size when nothing is found; bits past nbits in the last word are ignored on input; and/andnot/shift results have
// them cleared, copy/fill/zero/or/xor/complement work on whole words as Linux's do.
#include "ukc_internal.h"

#define LAST_WORD_MASK(n) (~0UL >> (-(n) & (BITS_PER_LONG - 1)))

/* first bit >= off whose value, after xor with invert, is 1 */
static unsigned long find_next(const unsigned long *a, unsigned long size, unsigned long off, unsigned long invert)
{
    unsigned long w;
    if (off >= size) return size;
    w = (a[BIT_WORD(off)] ^ invert) & (~0UL << (off % BITS_PER_LONG));
    off &= ~(unsigned long)(BITS_PER_LONG - 1);
    while (!w) {
        off += BITS_PER_LONG;
        if (off >= size) return size;
        w = a[BIT_WORD(off)] ^ invert;
    }
    off += __ffs(w);
    return off < size ? off : size;
}

unsigned long _find_next_bit(const unsigned long *a, unsigned long size, unsigned long off)
{ return find_next(a, size, off, 0); }
unsigned long _find_next_zero_bit(const unsigned long *a, unsigned long size, unsigned long off)
{ return find_next(a, size, off, ~0UL); }
unsigned long _find_first_bit(const unsigned long *a, unsigned long size) { return find_next(a, size, 0, 0); }
unsigned long _find_first_zero_bit(const unsigned long *a, unsigned long size) { return find_next(a, size, 0, ~0UL); }

unsigned long _find_last_bit(const unsigned long *a, unsigned long size)
{
    unsigned long idx, w;
    if (!size) return size;
    idx = (size - 1) / BITS_PER_LONG;
    w = a[idx] & LAST_WORD_MASK(size);
    for (;;) {
        if (w) return idx * BITS_PER_LONG + __fls(w);
        if (idx == 0) return size;
        w = a[--idx];
    }
}

void bitmap_zero(unsigned long *dst, unsigned int nbits) { memset(dst, 0, BITS_TO_LONGS(nbits) * sizeof(long)); }
void bitmap_fill(unsigned long *dst, unsigned int nbits) { memset(dst, 0xff, BITS_TO_LONGS(nbits) * sizeof(long)); }
void bitmap_copy(unsigned long *dst, const unsigned long *src, unsigned int nbits)
{ memcpy(dst, src, BITS_TO_LONGS(nbits) * sizeof(long)); }

bool bitmap_and(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits)
{
    unsigned int k, n = BITS_TO_LONGS(nbits);
    unsigned long r = 0;
    for (k = 0; k < n; k++) {
        dst[k] = a[k] & b[k];
        if (k == n - 1) dst[k] &= LAST_WORD_MASK(nbits);
        r |= dst[k];
    }
    return r != 0;
}

bool bitmap_andnot(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits)
{
    unsigned int k, n = BITS_TO_LONGS(nbits);
    unsigned long r = 0;
    for (k = 0; k < n; k++) {
        dst[k] = a[k] & ~b[k];
        if (k == n - 1) dst[k] &= LAST_WORD_MASK(nbits);
        r |= dst[k];
    }
    return r != 0;
}

void bitmap_or(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits)
{ unsigned int k; for (k = 0; k < BITS_TO_LONGS(nbits); k++) dst[k] = a[k] | b[k]; }
void bitmap_xor(unsigned long *dst, const unsigned long *a, const unsigned long *b, unsigned int nbits)
{ unsigned int k; for (k = 0; k < BITS_TO_LONGS(nbits); k++) dst[k] = a[k] ^ b[k]; }
void bitmap_complement(unsigned long *dst, const unsigned long *src, unsigned int nbits)
{ unsigned int k; for (k = 0; k < BITS_TO_LONGS(nbits); k++) dst[k] = ~src[k]; }

/* op over the words, the last one masked: 0 = equal, 1 = intersects, 2 = subset (a in b) */
static bool word_test(const unsigned long *a, const unsigned long *b, unsigned int nbits, int op)
{
    unsigned int k, n = BITS_TO_LONGS(nbits);
    for (k = 0; k < n; k++) {
        unsigned long m = k == n - 1 ? LAST_WORD_MASK(nbits) : ~0UL;
        unsigned long x = a[k] & m, y = b ? b[k] & m : 0;
        switch (op) {
        case 0: if (x != y) return false; break;
        case 1: if (x & y) return true; break;
        case 2: if (x & ~y) return false; break;
        }
    }
    return op != 1;
}

bool bitmap_equal(const unsigned long *a, const unsigned long *b, unsigned int nbits) { return word_test(a, b, nbits, 0); }
bool bitmap_intersects(const unsigned long *a, const unsigned long *b, unsigned int nbits) { return word_test(a, b, nbits, 1); }
bool bitmap_subset(const unsigned long *a, const unsigned long *b, unsigned int nbits) { return word_test(a, b, nbits, 2); }
bool bitmap_empty(const unsigned long *src, unsigned int nbits) { return find_next(src, nbits, 0, 0) >= nbits; }
bool bitmap_full(const unsigned long *src, unsigned int nbits) { return find_next(src, nbits, 0, ~0UL) >= nbits; }

unsigned int bitmap_weight(const unsigned long *src, unsigned int nbits)
{
    unsigned int k, n = BITS_TO_LONGS(nbits), w = 0;
    for (k = 0; k < n; k++) w += (unsigned int)hweight_long(k == n - 1 ? src[k] & LAST_WORD_MASK(nbits) : src[k]);
    return w;
}

void bitmap_set(unsigned long *map, unsigned int start, unsigned int len)
{
    while (len && (start % BITS_PER_LONG)) { __set_bit(start, map); start++; len--; }
    while (len >= BITS_PER_LONG) { map[BIT_WORD(start)] = ~0UL; start += BITS_PER_LONG; len -= BITS_PER_LONG; }
    while (len) { __set_bit(start, map); start++; len--; }
}

void bitmap_clear(unsigned long *map, unsigned int start, unsigned int len)
{
    while (len && (start % BITS_PER_LONG)) { __clear_bit(start, map); start++; len--; }
    while (len >= BITS_PER_LONG) { map[BIT_WORD(start)] = 0; start += BITS_PER_LONG; len -= BITS_PER_LONG; }
    while (len) { __clear_bit(start, map); start++; len--; }
}

/* bit i of the result is bit i - shift (left) or i + shift (right) of src; dst may be src */
void bitmap_shift_left(unsigned long *dst, const unsigned long *src, unsigned int shift, unsigned int nbits)
{
    unsigned int k, n = BITS_TO_LONGS(nbits), off = shift / BITS_PER_LONG, rem = shift % BITS_PER_LONG;
    for (k = n; k-- > 0;) {
        unsigned long lo = 0, hi = 0;
        if (k >= off) {
            hi = src[k - off] << rem;
            if (rem && k >= off + 1) lo = src[k - off - 1] >> (BITS_PER_LONG - rem);
        }
        dst[k] = hi | lo;
    }
    if (n) dst[n - 1] &= LAST_WORD_MASK(nbits);
}

void bitmap_shift_right(unsigned long *dst, const unsigned long *src, unsigned int shift, unsigned int nbits)
{
    unsigned int k, n = BITS_TO_LONGS(nbits), off = shift / BITS_PER_LONG, rem = shift % BITS_PER_LONG;
    for (k = 0; k < n; k++) {
        unsigned long lo = 0, hi = 0;
        if (k + off < n) {
            lo = src[k + off];
            if (k + off == n - 1) lo &= LAST_WORD_MASK(nbits);
            lo >>= rem;
            if (rem && k + off + 1 < n) {
                unsigned long h = src[k + off + 1];
                if (k + off + 1 == n - 1) h &= LAST_WORD_MASK(nbits);
                hi = h << (BITS_PER_LONG - rem);
            }
        }
        dst[k] = lo | hi;
    }
}

unsigned long *bitmap_alloc(unsigned int nbits, gfp_t flags)
{ return kmalloc_array(BITS_TO_LONGS(nbits), sizeof(unsigned long), flags); }
unsigned long *bitmap_zalloc(unsigned int nbits, gfp_t flags) { return bitmap_alloc(nbits, flags | __GFP_ZERO); }
void bitmap_free(const unsigned long *bitmap) { kfree(bitmap); }
