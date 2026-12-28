/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests for nvg_metallib: a synthetic container built here, malformed variants, a universal wrapper, and,
 * when paths are given on the command line, real libraries (printed, not checked against fixed counts). */
#include "nvg_metallib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

struct buf { uint8_t *p; size_t n, cap; };
static void put(struct buf *b, const void *d, size_t n)
{
    if (b->n + n > b->cap) { b->cap = (b->n + n) * 2 + 64; b->p = realloc(b->p, b->cap); }
    memcpy(b->p + b->n, d, n); b->n += n;
}
static void put32(struct buf *b, uint32_t v) { uint8_t x[4] = { v, v >> 8, v >> 16, v >> 24 }; put(b, x, 4); }
static void putbe32(struct buf *b, uint32_t v) { uint8_t x[4] = { v >> 24, v >> 16, v >> 8, v }; put(b, x, 4); }
static void set64(struct buf *b, size_t at, uint64_t v) { for (int i = 0; i < 8; i++) b->p[at + i] = (uint8_t)(v >> 8 * i); }
static void tag(struct buf *b, const char *t, const void *d, uint16_t n) { put(b, t, 4); uint8_t s[2] = { n, n >> 8 }; put(b, s, 2); put(b, d, n); }

/* one wrapped module of n bytes (n >= 20) */
static void module(struct buf *b, uint32_t n, uint8_t fill)
{
    put32(b, 0x0B17C0DE); put32(b, 0); put32(b, 20); put32(b, n - 20); put32(b, 0x01000017);
    for (uint32_t i = 20; i < n; i++) put(b, &fill, 1);
}

struct fx { const char *name; uint8_t type; uint32_t size; };
static struct buf build(const struct fx *f, int n, int drop_endt)
{
    struct buf b = { 0 };
    put(&b, "MTLB", 4);
    uint8_t z[84] = { 0 };
    put(&b, z, 84);                                   /* header to 88 bytes */
    size_t fl = b.n;
    put32(&b, (uint32_t)n);
    uint64_t off = 0;
    for (int i = 0; i < n; i++) {
        struct buf e = { 0 };
        tag(&e, "NAME", f[i].name, (uint16_t)(strlen(f[i].name) + 1));
        tag(&e, "TYPE", &f[i].type, 1);
        uint8_t h[32]; memset(h, i + 1, 32); tag(&e, "HASH", h, 32);
        uint8_t o[24] = { 0 }; for (int k = 0; k < 8; k++) o[16 + k] = (uint8_t)(off >> 8 * k); tag(&e, "OFFT", o, 24);
        uint8_t v[8] = { 2, 0, 6, 0, 2, 0, 4, 0 }; tag(&e, "VERS", v, 8);
        uint8_t s[8] = { 0 }; for (int k = 0; k < 8; k++) s[k] = (uint8_t)((uint64_t)f[i].size >> 8 * k); tag(&e, "MDSZ", s, 8);
        if (!drop_endt) put(&e, "ENDT", 4);
        put32(&b, (uint32_t)(e.n + 4)); put(&b, e.p, e.n); free(e.p);
        off += f[i].size;
    }
    size_t fl_size = b.n - fl - 4;          /* the real format leaves out the count */
    put(&b, "ENDT", 4);                                /* public metadata stand-in */
    size_t bc = b.n;
    for (int i = 0; i < n; i++) module(&b, f[i].size, (uint8_t)(0xA0 + i));
    set64(&b, 24, fl); set64(&b, 32, fl_size);
    set64(&b, 72, bc); set64(&b, 80, b.n - bc);
    return b;
}

static void synthetic(void)
{
    const struct fx f[] = { { "vs_main", 0, 64 }, { "fs_main", 1, 40 }, { "cs_fill", 2, 100 }, { "helper", 3, 20 } };
    struct buf b = build(f, 4, 0);
    struct nvg_mtlb m; const char *why = NULL;
    CHECK(nvg_mtlb_parse(b.p, b.n, &m, &why) == 0);
    CHECK(m.count == 4);
    const struct nvg_mtlb_function *cs = nvg_mtlb_find(&m, "cs_fill");
    CHECK(cs && cs->kind == NVG_MTLB_KERNEL && cs->air_size == 100 && cs->air[20] == 0xA2 && cs->hash[0] == 3);
    CHECK(nvg_mtlb_function_type(m.fn[0].kind) == 1 && nvg_mtlb_function_type(m.fn[1].kind) == 2);
    CHECK(nvg_mtlb_function_type(m.fn[2].kind) == 3 && nvg_mtlb_function_type(m.fn[3].kind) == 0);
    CHECK(!nvg_mtlb_find(&m, "missing"));
    CHECK(m.fn[3].air + m.fn[3].air_size == b.p + b.n);

    /* universal wrapper: one foreign slice, then the AIR slice */
    struct buf u = { 0 };
    putbe32(&u, 0xCAFEBABE); putbe32(&u, 2);
    uint32_t a_off = 8 + 40, a_len = 16, s_off = a_off + a_len;
    putbe32(&u, 0x01000013); putbe32(&u, 0); putbe32(&u, a_off); putbe32(&u, a_len); putbe32(&u, 0);
    putbe32(&u, 0x01000017); putbe32(&u, 0xc); putbe32(&u, s_off); putbe32(&u, (uint32_t)b.n); putbe32(&u, 0);
    uint8_t junk[16]; memset(junk, 0xCF, 16); put(&u, junk, 16);
    put(&u, b.p, b.n);
    struct nvg_mtlb mu;
    CHECK(nvg_mtlb_parse(u.p, u.n, &mu, &why) == 0 && mu.count == 4 && mu.base == u.p + s_off);
    CHECK(nvg_mtlb_find(&mu, "fs_main")->air[20] == 0xA1);
    nvg_mtlb_free(&mu);
    /* universal without AIR */
    u.p[8 + 20 + 3] = 0x13;
    CHECK(nvg_mtlb_parse(u.p, u.n, &mu, &why) == -1 && strstr(why, "AIR slice"));
    free(u.p);

    /* every truncation is refused, never read past the end */
    for (size_t n = 0; n < b.n; n++) {
        uint8_t *c = malloc(n ? n : 1);
        memcpy(c, b.p, n);
        struct nvg_mtlb t;
        int r = nvg_mtlb_parse(c, n, &t, &why);
        CHECK(r == -1);
        if (!r) nvg_mtlb_free(&t);
        free(c);
    }
    /* corrupted fields */
    struct buf c = { 0 }; put(&c, b.p, b.n);
    struct nvg_mtlb t;
    c.p[0] = 'X'; CHECK(nvg_mtlb_parse(c.p, c.n, &t, &why) == -1 && strstr(why, "MTLB")); c.p[0] = 'M';
    set64(&c, 32, c.n); CHECK(nvg_mtlb_parse(c.p, c.n, &t, &why) == -1);
    memcpy(c.p, b.p, b.n);
    set64(&c, 80, 1u << 30); CHECK(nvg_mtlb_parse(c.p, c.n, &t, &why) == -1);
    memcpy(c.p, b.p, b.n);
    c.p[88] = 0xFF; c.p[89] = 0xFF; CHECK(nvg_mtlb_parse(c.p, c.n, &t, &why) == -1);   /* huge count */
    memcpy(c.p, b.p, b.n);
    size_t bc = 0; for (int k = 0; k < 8; k++) bc |= (size_t)b.p[72 + k] << 8 * k;
    c.p[bc] = 0; CHECK(nvg_mtlb_parse(c.p, c.n, &t, &why) == -1 && strstr(why, "wrapped"));
    free(c.p);
    struct buf ne = build(f, 2, 1);
    CHECK(nvg_mtlb_parse(ne.p, ne.n, &t, &why) == -1);
    free(ne.p);
    nvg_mtlb_free(&m);
    free(b.p);
}

static void real(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) { fprintf(stderr, "cannot open %s\n", path); failures++; return; }
    fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (fread(d, 1, (size_t)n, fp) != (size_t)n) { fclose(fp); free(d); failures++; return; }
    fclose(fp);
    struct nvg_mtlb m; const char *why = NULL;
    checks++;
    if (nvg_mtlb_parse(d, (size_t)n, &m, &why)) { fprintf(stderr, "FAIL %s: %s\n", path, why); failures++; free(d); return; }
    unsigned kinds[9] = { 0 }; size_t air = 0;
    for (uint32_t i = 0; i < m.count; i++) { if (m.fn[i].kind < 9) kinds[m.fn[i].kind]++; air += m.fn[i].air_size; }
    printf("%s\t%u functions\tvertex %u fragment %u kernel %u other %u\tAIR %zu B\n", path, m.count, kinds[0], kinds[1],
           kinds[2], m.count - kinds[0] - kinds[1] - kinds[2], air);
    nvg_mtlb_free(&m);
    free(d);
}

int main(int argc, char **argv)
{
    synthetic();
    for (int i = 1; i < argc; i++) real(argv[i]);
    printf("test_metallib: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
