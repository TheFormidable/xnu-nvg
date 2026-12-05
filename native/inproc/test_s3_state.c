/* SPDX-License-Identifier: Apache-2.0
 * Host test of the S3 state words that follow what a pipeline uses (nvg_s3_blob.h nvg_s3_state_compute_used,
 * nvg_s3_state_graphics_used) against every driver export of NVGMetal's layouts: pb41 (otex, oimg, oheap, nvgl, nvgls,
 * donor, otab, ostor, gdonor) and pb42 (19 compute and 7 fragment variants), as tools/s3_states.py listed them (the
 * export's words that differ from nvg_s3_state_compute with its local size and threadgroup bytes, or from
 * nvg_s3_state_graphics). bank0_16 is the export's own +0x68: the compiler's report of it is checked against the SASS
 * separately (nvg_s3_compile.h). The uses are those of the GLSL each variant was made from (pb/oracle/sweep/sweep.txt,
 * the pb/oracle shaders): ctex1hi binds texture 132 (bank 3) and a sampler at 260, outside the layout, which the
 * driver ignored. Also: nvg_s3_nvuc_memory on hand-made NVuc. */
#include "nvg_s3_blob.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

struct row {
    const char *name; int kind;   /* 0 compute, 1 fragment, 2 vertex */
    uint32_t x, y, z, tg; struct nvg_s3_use use; int global, surface_store;
    unsigned n; struct { uint32_t off, v; } w[8];
};
static const struct row rows[] = {
    { "cfetch1-0", 0, 64, 1, 1, 0, { 14, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "cheap0-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "cheap01-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 1, 1 }, 0, 0, 5, { { 0x30, 0x5 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "cheap2-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "cheap3-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "cheap4-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "cimg1-0", 0, 64, 1, 1, 0, { 3, 1, 0, 1, 0, 1 }, 0, 0, 6, { { 0x30, 0x3 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "cimg2-0", 0, 64, 1, 1, 0, { 3, 1, 0, 1, 0, 1 }, 0, 0, 6, { { 0x30, 0x3 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "cimgbda-0", 0, 64, 1, 1, 0, { 3, 0, 0, 1, 0, 1 }, 0, 0, 6, { { 0x30, 0x2 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "cimgonly-0", 0, 64, 1, 1, 0, { 3, 0, 0, 1, 0, 0 }, 0, 0, 5, { { 0x30, 0x2 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 } } },
    { "cmix-0", 0, 64, 1, 1, 0, { 14, 1, 1, 1, 0, 1 }, 0, 0, 5, { { 0x30, 0x3 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "cpush-0", 0, 64, 1, 1, 0, { 3, 0, 0, 0, 0, 1 }, 0, 0, 5, { { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "ctex1-0", 0, 64, 1, 1, 0, { 14, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "ctex1hi-0", 0, 64, 1, 1, 0, { 3, 1, 0, 1, 0, 1 }, 0, 0, 6, { { 0x30, 0x3 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "ctex2-0", 0, 64, 1, 1, 0, { 14, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "ctex4-0", 0, 64, 1, 1, 0, { 14, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "ctexnoubo-0", 0, 64, 1, 1, 0, { 14, 0, 1, 0, 0, 1 }, 0, 0, 4, { { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
    { "cubo-0", 0, 64, 1, 1, 0, { 3, 1, 0, 0, 0, 1 }, 0, 0, 6, { { 0x30, 0x1 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "cubo16-0", 0, 16, 1, 1, 0, { 3, 1, 0, 0, 0, 1 }, 0, 0, 6, { { 0x30, 0x1 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "fbda-0", 1, 0, 0, 0, 0, { 0 }, 1, 0, 1, { { 0x2dc, 0x5 } } },
    { "fbda-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fimg-0", 1, 0, 0, 0, 0, { 0 }, 0, 1, 1, { { 0x5c, 0x1 } } },
    { "fimg-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fimgbda-0", 1, 0, 0, 0, 0, { 0 }, 1, 1, 2, { { 0x5c, 0x1 }, { 0x2dc, 0x5 } } },
    { "fimgbda-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fnone-0", 1, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fnone-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fpush-0", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fpush-1", 1, 0, 0, 0, 0, { 0 }, 1, 0, 1, { { 0x2dc, 0x5 } } },
    { "ftex-0", 1, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "ftex-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fubo-0", 1, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "fubo-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "donor-0", 0, 1, 1, 1, 0, { 0, 0, 0, 0, 0, 0 }, 0, 0, 2, { { 0x34, 0x0 }, { 0x50, 0x100 } } },
    { "gdonor-0", 1, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "gdonor-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } },
    { "nvgl-0", 0, 64, 1, 1, 0, { 3, 1, 0, 0, 0, 1 }, 0, 0, 6, { { 0x30, 0x1 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "nvgls-0", 0, 64, 1, 1, 256, { 3, 1, 0, 0, 0, 1 }, 0, 0, 8, { { 0x30, 0x1 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x54, 0x1000000 }, { 0x58, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
    { "oheap-0", 0, 64, 1, 1, 0, { 40, 1, 1, 0, 1, 1 }, 0, 0, 5, { { 0x30, 0x5 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x28 }, { 0x2dc, 0x5 } } },
    { "oimg-0", 0, 8, 8, 1, 0, { 4, 1, 0, 1, 0, 0 }, 0, 0, 5, { { 0x30, 0x3 }, { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x4 } } },
    { "ostor-0", 1, 0, 0, 0, 0, { 0 }, 0, 1, 1, { { 0x5c, 0x1 } } },
    { "ostor-1", 2, 0, 0, 0, 0, { 0 }, 1, 0, 1, { { 0x2dc, 0x5 } } },
    { "otab-0", 1, 0, 0, 0, 0, { 0 }, 1, 0, 1, { { 0x2dc, 0x5 } } },
    { "otab-1", 2, 0, 0, 0, 0, { 0 }, 1, 0, 1, { { 0x2dc, 0x5 } } },
    { "otex-0", 0, 64, 1, 1, 0, { 14, 1, 1, 0, 0, 1 }, 0, 0, 5, { { 0x30, 0x1 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0xe }, { 0x2dc, 0x5 } } },
};

static void wr(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }   /* the test hosts are little-endian, as the driver's */

static void uc_with(uint8_t *uc, size_t len, const uint32_t *ops, unsigned n) {
    memset(uc, 0, len);
    memcpy(uc, "NVuc", 4); wr(uc + 4, 1); uc[8] = 1; wr(uc + 0x18, (uint32_t)len);
    uc[0x10] = NVG_S3_STAGE_COMPUTE; uc[0x12] = 4;
    wr(uc + 0x20, 1); wr(uc + 0x24, 16 * n); wr(uc + 0x28, 0x40);   /* kind 1 at offset 0x40 (normalized) */
    for (unsigned i = 0; i < n; i++) wr(uc + 0x40 + 16 * i, ops[i]);
}

int main(void) {
    unsigned ok = 0;
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        const struct row *r = &rows[i];
        uint8_t want[NVG_S3_STATE_SIZE], got[NVG_S3_STATE_SIZE];
        if (r->kind == 0) {
            nvg_s3_state_compute(want, r->x, r->y, r->z);
            wr(want + NVG_S3_STATE_THREADGROUP, r->tg);
            nvg_s3_state_compute_used(got, r->x, r->y, r->z, r->tg, &r->use);
        } else {
            nvg_s3_state_graphics(want);
            nvg_s3_state_graphics_used(got, r->global, r->kind == 1 && r->surface_store);
        }
        for (unsigned k = 0; k < r->n; k++) wr(want + r->w[k].off, r->w[k].v);
        int same = !memcmp(want, got, NVG_S3_STATE_SIZE);
        if (!same) {
            for (unsigned o = 0; o < NVG_S3_STATE_SIZE; o += 4) {
                uint32_t a, b; memcpy(&a, want + o, 4); memcpy(&b, got + o, 4);
                if (a != b) fprintf(stderr, "%s +0x%03x export 0x%x ours 0x%x\n", r->name, o, a, b);
            }
        }
        CHECK(same);
        ok += (unsigned)same;
    }
    printf("states: %u of %zu exports\n", ok, sizeof rows / sizeof rows[0]);

    /* nvg_s3_nvuc_memory: LDG (0x981), STG (0x986), SUST (0xf9b), SULD (0xf97), EXIT (0x94d), an unknown opcode */
    uint8_t uc[0x100]; struct nvg_s3_mem m;
    const uint32_t a[] = { 0x94d }, b[] = { 0x981, 0x94d }, c[] = { 0xf9b, 0x94d }, d[] = { 0xf97, 0x986 }, e[] = { 0xfff };
    uc_with(uc, sizeof uc, a, 1); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.global_load && !m.global_store);
    uc_with(uc, sizeof uc, b, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.global_load && !m.global_store);
    uc_with(uc, sizeof uc, c, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.surface_store && !m.surface_load);
    uc_with(uc, sizeof uc, d, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.surface_load && m.global_store);
    uc_with(uc, sizeof uc, e, 1); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_UNSUPPORTED && m.unknown_op == 0xfff);
    CHECK(nvg_s3_nvuc_memory((const uint8_t *)"nope", 4, &m) == NVG_S3_BAD_NVUC);
    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
