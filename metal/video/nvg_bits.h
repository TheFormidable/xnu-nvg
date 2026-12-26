/* NVGVideo: bit reader for RBSP data (H.264/HEVC Annex B/EBSP), Exp-Golomb codes and an optional syntax trace.
 * The trace reports every named element as (name, value, bits) so host tests can compare a parse, element by element,
 * against an independent parser (FFmpeg's trace_headers). GPL-3.0-only. Pure C11. */
#ifndef NVG_BITS_H
#define NVG_BITS_H
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef void (*nvg_trace_fn)(void *ctx, const char *name, int64_t value, int bits);

typedef struct nvg_br {
    const uint8_t *d;
    size_t nbits;      /* bits available */
    size_t pos;        /* next bit */
    int err;           /* set when a read went past the end or a code was malformed */
    nvg_trace_fn trace;
    void *tctx;
    char nm[96];
} nvg_br;

static inline void nvg_br_init(nvg_br *b, const uint8_t *d, size_t nbytes)
{
    b->d = d; b->nbits = nbytes * 8u; b->pos = 0; b->err = 0; b->trace = NULL; b->tctx = NULL; b->nm[0] = 0;
}

static inline const char *nvg_nm(nvg_br *b, const char *fmt, ...)
{
    if (!b->trace) return "";
    va_list ap; va_start(ap, fmt); vsnprintf(b->nm, sizeof b->nm, fmt, ap); va_end(ap);
    return b->nm;
}

static inline uint32_t nvg_bits_raw(nvg_br *b, int n)
{
    uint32_t v = 0;
    if (n < 0 || n > 32 || b->pos + (size_t)n > b->nbits) { b->err = 1; b->pos = b->nbits; return 0; }
    for (int i = 0; i < n; i++, b->pos++)
        v = (v << 1) | ((b->d[b->pos >> 3] >> (7 - (b->pos & 7))) & 1u);
    return v;
}

static inline uint32_t nvg_u(nvg_br *b, const char *nm, int n)
{
    uint32_t v = nvg_bits_raw(b, n);
    if (b->trace && !b->err) b->trace(b->tctx, nm, v, n);
    return v;
}

static inline uint32_t nvg_ue_raw(nvg_br *b, int *nbits)
{
    int z = 0;
    while (!b->err && nvg_bits_raw(b, 1) == 0) { if (++z > 32) { b->err = 1; return 0; } }
    if (b->err) return 0;
    uint32_t v = z ? nvg_bits_raw(b, z) : 0;
    *nbits = 2 * z + 1;
    return (uint32_t)((((uint64_t)1 << z) - 1) + v);
}

static inline uint32_t nvg_ue(nvg_br *b, const char *nm)
{
    int nb = 0; uint32_t v = nvg_ue_raw(b, &nb);
    if (b->trace && !b->err) b->trace(b->tctx, nm, v, nb);
    return v;
}

static inline int32_t nvg_se(nvg_br *b, const char *nm)
{
    int nb = 0; uint32_t k = nvg_ue_raw(b, &nb);
    int32_t v = (k & 1u) ? (int32_t)((k + 1u) >> 1) : -(int32_t)(k >> 1);
    if (b->trace && !b->err) b->trace(b->tctx, nm, v, nb);
    return v;
}

static inline void nvg_skip(nvg_br *b, size_t n)
{
    if (b->pos + n > b->nbits) { b->err = 1; b->pos = b->nbits; } else b->pos += n;
}

/* more_rbsp_data(): true when something other than the rbsp trailing bits (a 1 then zeros) remains */
static inline int nvg_more_rbsp(const nvg_br *b)
{
    size_t last = b->nbits;                       /* position of the last 1 bit */
    while (last > 0) {
        size_t i = last - 1;
        if ((b->d[i >> 3] >> (7 - (i & 7))) & 1u) break;
        last--;
    }
    if (last == 0) return 0;
    return b->pos < last - 1;
}

/* Removes emulation prevention bytes (00 00 03 -> 00 00). out must hold n bytes. Returns the RBSP size. */
static inline size_t nvg_unescape(const uint8_t *in, size_t n, uint8_t *out)
{
    size_t o = 0; int zeros = 0;
    for (size_t i = 0; i < n; i++) {
        if (zeros >= 2 && in[i] == 3) { zeros = 0; continue; }
        out[o++] = in[i];
        zeros = in[i] == 0 ? zeros + 1 : 0;
    }
    return o;
}

#endif
