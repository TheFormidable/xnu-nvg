/* SPDX-License-Identifier: Apache-2.0
 * S3 pipeline binary builder for NVIDIA's proprietary ICD 620.70.06: see nvg_s3_blob.h. Host-testable C, no GPU. */
#include "nvg_s3_blob.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }

#define UC_SECTIONS 0x20u
#define UC_REC 0x20u
#define UC_TYPE_COMPUTE 4u

/* section kinds the compute exports of pb2-pb8 carried (pb.comp, inj.comp, air2nvvm's inj, s1-s4): 3, 69, 1, 33, 57 */
/* + 24, which comes with threadgroup memory (pb8 s1/s2; pb9 u3/u5/u2 ran with it) */
static int kind_known(uint32_t k) { return k == 1 || k == 3 || k == 24 || k == 33 || k == 57 || k == 69; }

static int uc_check(const uint8_t *uc, size_t len, uint32_t *n, uint32_t *total, uint64_t *base) {
    if (len < UC_SECTIONS || memcmp(uc, "NVuc", 4) || rd32(uc + 4) != 1) return NVG_S3_BAD_NVUC;
    *n = rd16(uc + 8);
    *total = rd32(uc + 0x18);
    uint64_t hdr = UC_SECTIONS + (uint64_t)UC_REC * *n;
    if (*total > len || hdr > *total) return NVG_S3_BAD_NVUC;
    /* the NVuc as the compiler returns it holds absolute addresses of its own sections, the first right after the
     * records (nvuc.py parse); a normalized one holds offsets, so base is 0 */
    uint64_t lo = UINT64_MAX;
    for (uint32_t i = 0; i < *n; i++) { uint64_t p = rd64(uc + UC_SECTIONS + UC_REC * i + 8); if (p && p < lo) lo = p; }
    *base = lo == UINT64_MAX ? 0 : lo - hdr;
    for (uint32_t i = 0; i < *n; i++) {
        const uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        uint64_t p = rd64(r + 8), sz = rd32(r + 4);
        if (p && (p - *base < hdr || p - *base + sz > *total)) return NVG_S3_BAD_NVUC;
    }
    return NVG_S3_OK;
}

int nvg_s3_nvuc_normalize(uint8_t *uc, size_t len, size_t *size) {
    uint32_t n, total; uint64_t base;
    int rc = uc_check(uc, len, &n, &total, &base);
    if (rc) return rc;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        uint64_t p = rd64(r + 8);
        if (p) wr64(r + 8, p - base);
    }
    *size = total;
    return NVG_S3_OK;
}

void nvg_s3_state_compute(uint8_t st[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z) {
    /* the words every compute export shows (pb2 x1/x6 and pb3 exports): 0x34 = 0x10000; four runs of 0xffffffff
     * (0x7c-0xf8, 0x108-0x184, 0x194-0x210, 0x220-0x29c); 0x2d4 = 4, 0x2dc = 2, 0x2e4 = 1, 0x2e8 = 1. The hash at
     * 0x2a8 is not checked (pb4) and stays zero; so do the tail words (no GLVC tail, pb5 y2). */
    static const struct { uint16_t lo, hi; } ff[] = { { 0x7c, 0xf8 }, { 0x108, 0x184 }, { 0x194, 0x210 }, { 0x220, 0x29c } };
    memset(st, 0, NVG_S3_STATE_SIZE);
    wr32(st + 0x34, 0x10000);
    for (size_t i = 0; i < sizeof ff / sizeof ff[0]; i++)
        for (uint32_t o = ff[i].lo; o <= ff[i].hi; o += 4) wr32(st + o, 0xffffffffu);
    wr32(st + 0x2d4, 4); wr32(st + 0x2dc, 2); wr32(st + 0x2e4, 1); wr32(st + 0x2e8, 1);
    wr32(st + NVG_S3_STATE_LOCAL, x); wr32(st + NVG_S3_STATE_LOCAL + 4, y); wr32(st + NVG_S3_STATE_LOCAL + 8, z);
}

/* zstd frame (RFC 8878) with a 4-byte content size, single segment, no checksum, raw blocks of at most 128 KiB */
#define ZMAGIC 0xfd2fb528u
#define ZBLOCK (128u * 1024u)
static size_t frame_size(size_t n) { return 4 + 1 + 4 + 3 * (n ? (n + ZBLOCK - 1) / ZBLOCK : 1) + n; }

const uint8_t *nvg_s3_blob_inner(const uint8_t *b, size_t len, uint8_t *scratch, size_t cap, size_t *n) {
    if (len < 13 || rd32(b + 4) != ZMAGIC || b[8] != 0xa0) return NULL;
    uint32_t want = rd32(b), fcs = rd32(b + 9);
    if (want != fcs || want > cap) return NULL;
    size_t at = 13, got = 0;
    for (;;) {
        if (at + 3 > len) return NULL;
        uint32_t h = (uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16;
        uint32_t sz = h >> 3;
        at += 3;
        if (((h >> 1) & 3) != 0 || at + sz > len || got + sz > want) return NULL;   /* raw blocks only */
        memcpy(scratch + got, b + at, sz);
        at += sz; got += sz;
        if (h & 1) break;
    }
    if (got != want || at != len) return NULL;
    *n = got;
    return scratch;
}

int nvg_s3_state_from_blob(const uint8_t *blob, size_t len, uint8_t state[NVG_S3_STATE_SIZE]) {
    static uint8_t scratch[1u << 20];
    size_t n;
    const uint8_t *in = nvg_s3_blob_inner(blob, len, scratch, sizeof scratch, &n);
    if (!in || n < 8 + UC_SECTIONS || memcmp(in, NVG_S3_MAGIC, 8)) return NVG_S3_BAD_TEMPLATE;
    uint32_t total = rd32(in + 8 + 0x18);
    if (8 + (size_t)total + NVG_S3_STATE_SIZE > n) return NVG_S3_BAD_TEMPLATE;
    memcpy(state, in + 8 + total, NVG_S3_STATE_SIZE);
    return NVG_S3_OK;
}

int nvg_s3_blob_pack(const uint8_t *uc, size_t uc_len, const uint8_t st[NVG_S3_STATE_SIZE], unsigned flags,
                     uint8_t *out, size_t *out_size) {
    uint32_t n, total; uint64_t base;
    int rc = uc_check(uc, uc_len, &n, &total, &base);
    if (rc) return rc;
    if (rd16(uc + 0x12) != UC_TYPE_COMPUTE) return NVG_S3_UNSUPPORTED;
    for (uint32_t i = 0; i < n && !(flags & NVG_S3_ANY_KIND); i++)
        if (!kind_known(rd32(uc + UC_SECTIONS + UC_REC * i))) return NVG_S3_UNSUPPORTED;
    size_t inner = 8 + (size_t)total + NVG_S3_STATE_SIZE, need = 4 + frame_size(inner);
    if (!out || *out_size < need) { *out_size = need; return NVG_S3_NO_SPACE; }
    /* frame header */
    wr32(out, (uint32_t)inner);
    wr32(out + 4, ZMAGIC);
    out[8] = 0xa0;                     /* FCS field 4 bytes, single segment */
    wr32(out + 9, (uint32_t)inner);
    size_t at = 13, done = 0;
    while (done < inner) {
        size_t sz = inner - done < ZBLOCK ? inner - done : ZBLOCK;
        int last = done + sz == inner;
        uint32_t h = (uint32_t)sz << 3 | (last ? 1u : 0u);
        out[at] = (uint8_t)h; out[at + 1] = (uint8_t)(h >> 8); out[at + 2] = (uint8_t)(h >> 16);
        at += 3;
        for (size_t k = 0; k < sz; k++) {
            size_t i = done + k;
            uint8_t v;
            if (i < 8) v = (uint8_t)NVG_S3_MAGIC[i];
            else if (i < 8 + total) {
                size_t u = i - 8;
                v = uc[u];
                /* section pointers (bytes 8..15 of each record) as offsets */
                if (u >= UC_SECTIONS && u < UC_SECTIONS + (size_t)UC_REC * n && ((u - UC_SECTIONS) % UC_REC) / 8 == 1) {
                    size_t r = UC_SECTIONS + (u - UC_SECTIONS) / UC_REC * UC_REC;
                    uint64_t p = rd64(uc + r + 8);
                    if (p) p -= base;
                    v = (uint8_t)(p >> 8 * ((u - r - 8) & 7));
                }
            } else v = st[i - 8 - total];
            out[at + k] = v;
        }
        at += sz; done += sz;
    }
    *out_size = at;
    return NVG_S3_OK;
}

int nvg_s3_blob_build(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint32_t x, uint32_t y, uint32_t z,
                      uint32_t threadgroup_bytes, uint8_t *out, size_t *out_size) {
    uint8_t st[NVG_S3_STATE_SIZE];
    if (state) memcpy(st, state, NVG_S3_STATE_SIZE); else nvg_s3_state_compute(st, x, y, z);
    if (!state) wr32(st + NVG_S3_STATE_THREADGROUP, threadgroup_bytes);
    wr32(st + NVG_S3_STATE_LOCAL, x); wr32(st + NVG_S3_STATE_LOCAL + 4, y); wr32(st + NVG_S3_STATE_LOCAL + 8, z);
    wr32(st + 0x2d0, 0); wr32(st + 0x2d8, 0); wr32(st + 0x2e0, 0);
    return nvg_s3_blob_pack(uc, uc_len, st, 0, out, out_size);
}

void nvg_s3_key(const uint8_t identity[32], uint8_t key[NVG_S3_KEY_SIZE]) {
    memcpy(key, identity, 16);
    wr32(key + 16, 5);
}
