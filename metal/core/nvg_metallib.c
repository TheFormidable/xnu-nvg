/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: Metal library container reader (nvg_metallib.h). */
#include "nvg_metallib.h"
#include <stdlib.h>
#include <string.h>

#define FAT_MAGIC 0xCAFEBABEu
#define CPU_TYPE_AIR64 0x01000017u
#define WRAPPER_MAGIC 0x0B17C0DEu

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
/* [off, off + len) inside [0, size) without overflow */
static int in(uint64_t off, uint64_t len, uint64_t size) { return off <= size && len <= size - off; }

static int fail(const char **why, const char *msg) { if (why) *why = msg; return -1; }

int nvg_mtlb_parse(const void *data, size_t size, struct nvg_mtlb *out, const char **why)
{
    const uint8_t *d = data;
    memset(out, 0, sizeof *out);
    if (!d || size < 8) return fail(why, "too short for a Metal library");
    if (be32(d) == FAT_MAGIC) {
        uint32_t n = be32(d + 4);
        if (!n || !in(8, (uint64_t)n * 20, size)) return fail(why, "universal header: bad slice count");
        const uint8_t *slice = NULL;
        size_t slen = 0;
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t *a = d + 8 + 20 * i;
            if (be32(a) != CPU_TYPE_AIR64) continue;
            uint32_t off = be32(a + 8), len = be32(a + 12);
            if (!in(off, len, size)) return fail(why, "universal header: AIR slice outside the file");
            slice = d + off; slen = len;
            break;
        }
        if (!slice) return fail(why, "universal library without an AIR slice (only binaries for other GPUs)");
        d = slice; size = slen;
    }
    if (size < 88 || memcmp(d, "MTLB", 4)) return fail(why, "not a Metal library (no MTLB header)");
    uint64_t fl_off = le64(d + 24), fl_size = le64(d + 32), bc_off = le64(d + 72), bc_size = le64(d + 80);
    /* the list size counts the entries, not the u32 count before them */
    if (fl_size > UINT64_MAX - 4 || !in(fl_off, fl_size + 4, size)) return fail(why, "function list outside the library");
    if (!in(bc_off, bc_size, size)) return fail(why, "bitcode section outside the library");
    const uint8_t *fl = d + fl_off, *fl_end = fl + 4 + fl_size;
    uint32_t count = le32(fl);
    if (count > fl_size / 8) return fail(why, "function count larger than the list");
    struct nvg_mtlb_function *fn = calloc(count ? count : 1, sizeof *fn);
    if (!fn) return fail(why, "out of memory");
    const uint8_t *p = fl + 4;
    for (uint32_t i = 0; i < count; i++) {
        if (fl_end - p < 4) { free(fn); return fail(why, "function entry outside the list"); }
        uint32_t esz = le32(p);
        if (esz < 8 || (uint64_t)(fl_end - p) < esz) { free(fn); return fail(why, "function entry size outside the list"); }
        const uint8_t *q = p + 4, *e = p + esz;
        int have_name = 0, have_offt = 0, have_size = 0, have_type = 0;
        uint64_t mod_off = 0, mod_size = 0;
        for (;;) {
            if (e - q < 4) { free(fn); return fail(why, "function entry without ENDT"); }
            if (!memcmp(q, "ENDT", 4)) break;
            if (e - q < 6) { free(fn); return fail(why, "tag header outside the entry"); }
            uint16_t ts = le16(q + 4);
            const uint8_t *v = q + 6;
            if (e - v < ts) { free(fn); return fail(why, "tag outside the entry"); }
            if (!memcmp(q, "NAME", 4)) {
                if (!ts || !memchr(v, 0, ts)) { free(fn); return fail(why, "NAME without its terminating NUL"); }
                fn[i].name = (const char *)v; have_name = 1;
            } else if (!memcmp(q, "TYPE", 4) && ts >= 1) {
                fn[i].kind = v[0]; have_type = 1;
            } else if (!memcmp(q, "HASH", 4) && ts == 32) {
                memcpy(fn[i].hash, v, 32);
            } else if (!memcmp(q, "OFFT", 4) && ts == 24) {
                mod_off = le64(v + 16); have_offt = 1;
            } else if (!memcmp(q, "MDSZ", 4) && ts == 8) {
                mod_size = le64(v); have_size = 1;
            }
            q = v + ts;
        }
        if (!have_name || !have_type || !have_offt || !have_size) { free(fn); return fail(why, "function without NAME, TYPE, OFFT or MDSZ"); }
        if (!in(mod_off, mod_size, bc_size) || mod_size < 20) { free(fn); return fail(why, "function module outside the bitcode section"); }
        fn[i].air = d + bc_off + mod_off;
        fn[i].air_size = (size_t)mod_size;
        if (le32(fn[i].air) != WRAPPER_MAGIC) { free(fn); return fail(why, "function module is not wrapped bitcode"); }
        p += esz;
    }
    out->base = d; out->size = size; out->count = count; out->fn = fn;
    return 0;
}

void nvg_mtlb_free(struct nvg_mtlb *m)
{
    free(m->fn);
    memset(m, 0, sizeof *m);
}

const struct nvg_mtlb_function *nvg_mtlb_find(const struct nvg_mtlb *m, const char *name)
{
    for (uint32_t i = 0; i < m->count; i++)
        if (!strcmp(m->fn[i].name, name)) return &m->fn[i];
    return NULL;
}

uint32_t nvg_mtlb_function_type(uint32_t kind)
{
    switch (kind) {
    case NVG_MTLB_VERTEX: return 1;
    case NVG_MTLB_FRAGMENT: return 2;
    case NVG_MTLB_KERNEL: return 3;
    case NVG_MTLB_VISIBLE: return 5;
    case NVG_MTLB_INTERSECTION: return 6;
    case NVG_MTLB_MESH: return 7;
    case NVG_MTLB_OBJECT: return 8;
    default: return 0;
    }
}
