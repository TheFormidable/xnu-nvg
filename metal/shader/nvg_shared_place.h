#ifndef NVG_SHARED_PLACE_H
#define NVG_SHARED_PLACE_H
#include <stdint.h>

/* Threadgroup arrays (records of class 0x20000: the array, then its element): each at its own byte offset, element
 * word 29, 16-byte aligned, in record order. The rules leave word 29 0 (pb41 measured one array per kernel), and with
 * two arrays at 0 the compiler merges them: nvgm-c5 (13th K1) probe_shared's static own[64] and its [[threadgroup(0)]]
 * read the same words (out = 2 * dyn[63 - tid]). Returns the bytes they span.
 * The rules also write an element stride of 4 (head word 31): a [N x i8|i16] block then spreads over 4x|2x the bytes it
 * declares, and what lands past the allocation reads 0 (gemv IQ3, Mac probe iq3_tab 22-dic). The stride is the element
 * size: STS.U8 at +1, U16 at +2 (cloud SASS, 620.85.02). */
static inline uint32_t nvg_place_shared(uint32_t *rec, uint32_t nrec) {
    uint32_t off = 0;
    for (uint32_t i = 0; i + 1 < nrec; i++) {
        uint32_t *a = rec + 66u * i, *e = a + 66;
        if (a[1] != 2 || (a[2] & 0x3ffffu) != 0x20000u || (e[2] & 0x3ffffu) != 0x20000u) continue;
        e[29] = off;
        off = (off + a[22] + 15u) & ~15u;
        if (e[22] && e[22] < 4) a[31] = e[22];
        i++;
    }
    return off;
}

#endif
