/* SPDX-License-Identifier: GPL-3.0-only -- see nvga_gamma_core.h */
#include "nvga_gamma_core.h"

static void put32(uint8_t *p, uint32_t v) { for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t) (v >> (8 * i)); }
static void put64(uint8_t *p, uint64_t v) { for (unsigned i = 0; i < 8; i++) p[i] = (uint8_t) (v >> (8 * i)); }

/* Fields IOPresentment reads (__GatherAGDCDisplayPipelineCapabilities / IOPresentmentCreateGammaDictionary):
 * +0x00 flags, +0x04 planes mask (u64), +0x0c non-atomic period (float), +0x10 type, +0x14 fixed format,
 * +0x18 configuration id (s64), +0x20 min (float), +0x24 max (float), +0x28 maximum size (s64). */
void nvga_gamma_agdc_entry(uint8_t *e)
{
    put32(e + 0x00, 0);
    put64(e + 0x04, 1);                    /* plane 0 */
    put32(e + 0x10, NVGA_GAMMA_TYPE_16BIT);
    put64(e + 0x18, 0);
    put32(e + 0x20, 0x00000000u);          /* 0.0f */
    put32(e + 0x24, 0x3f800000u);          /* 1.0f */
    put64(e + 0x28, NVGA_GAMMA_ENTRIES);
}

int32_t nvga_gamma_q16(uint32_t b)
{
    const uint32_t e = (b >> 23) & 0xffu, neg = b >> 31;
    if (e == 0xffu)
        return (b & 0x7fffffu) ? 0 : (neg ? INT32_MIN : INT32_MAX);
    if (e == 0)
        return 0;                          /* denormals are below 2^-126: 0 in Q16.16 */
    const uint64_t m = (b & 0x7fffffu) | 0x800000u;   /* value = m * 2^(e - 150); Q16.16 = m * 2^(e - 134) */
    const int sh = (int) e - 134;
    uint64_t v;
    if (sh >= 0)
        v = sh > 30 ? (uint64_t) 1 << 62 : m << sh;
    else
        v = -sh > 40 ? 0 : m >> -sh;
    if (v > (uint64_t) INT32_MAX)
        return neg ? INT32_MIN : INT32_MAX;
    return neg ? -(int32_t) v : (int32_t) v;
}

static uint16_t to16(uint32_t bits, int64_t lo, int64_t span)
{
    int64_t v = (int64_t) nvga_gamma_q16(bits) - lo;
    if (v <= 0)
        return 0;
    if (v >= span)
        return 0xffffu;
    return (uint16_t) ((v * 65535 + span / 2) / span);
}

int nvga_gamma_to_u16(const uint32_t *rgb, uint32_t n, uint32_t min_bits, uint32_t max_bits, uint16_t *out, uint32_t m)
{
    if (!rgb || !out || n < 2 || m < 2)
        return -1;
    const int64_t lo = nvga_gamma_q16(min_bits), span = (int64_t) nvga_gamma_q16(max_bits) - lo;
    if (span <= 0)
        return -1;
    for (uint32_t i = 0; i < m; i++) {
        /* position i of m in the source, 16.16, interpolated linearly between its two neighbours */
        const uint64_t pos = (uint64_t) i * (n - 1) * 65536u / (m - 1);
        const uint32_t k = (uint32_t) (pos >> 16), f = (uint32_t) (pos & 0xffffu), k1 = k + 1 < n ? k + 1 : k;
        for (uint32_t c = 0; c < 3; c++) {
            const uint32_t a = to16(rgb[3 * k + c], lo, span), b = to16(rgb[3 * k1 + c], lo, span);
            out[c * m + i] = (uint16_t) ((a * (65536u - f) + b * f + 32768u) >> 16);
        }
    }
    return 0;
}

uint16_t nvga_gamma_peak(const uint16_t *out, uint32_t m)
{
    uint16_t p = 0;
    for (uint32_t i = 0; out && i < 3 * m; i++)
        if (out[i] > p)
            p = out[i];
    return p;
}
