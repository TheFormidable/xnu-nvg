/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of the S3 state words that follow what a pipeline uses (nvg_s3_blob.h nvg_s3_state_compute_used,
 * nvg_s3_state_graphics_used) against every driver export of NVGMetal's layouts: pb41 (otex, oimg, oheap, nvgl, nvgls,
 * donor, otab, ostor, gdonor) and pb42 (19 compute and 7 fragment variants), as tools/s3_states.py listed them (the
 * export's words that differ from nvg_s3_state_compute with its local size and threadgroup bytes, or from
 * nvg_s3_state_graphics). bank0_16 is the export's own +0x68: the compiler's report of it is checked against the SASS
 * separately (nvg_s3_compile.h). The uses are those of the GLSL each variant was made from (pb/oracle/sweep/sweep.txt,
 * the pb/oracle shaders): ctex1hi binds texture 132 (bank 3) and a sampler at 260, outside the layout, which the
 * driver ignored. pb43 and pb44's graphics exports (nvg_render's create info) through nvg_s3_state_graphics_mem. Also:
 * nvg_s3_nvuc_memory on hand-made NVuc. */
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
/* the stages with an ALD of a[0x2f8] (instance index) or an IPA.CONSTANT (flat input), from pb43's disassembly */
static const struct { const char *name; int instance_id, flat_input; } io_rows[] = {
    { "v_inst-0", 1, 0 }, { "v_quad-1", 1, 0 }, { "v_quad-0", 0, 1 } };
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
    /* pb45 l_comp: local memory (1056 bytes), push constants and a global store: cpush's words */
    { "l_comp-0", 0, 64, 1, 1, 0, { 3, 0, 0, 0, 0, 1 }, 0, 0, 5, { { 0x34, 0x0 }, { 0x50, 0x100 }, { 0x64, 0x2 }, { 0x68, 0x3 }, { 0x2dc, 0x5 } } },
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
    /* pb43 (nvg_render's create info): depth, stencil and samples change no word; the instance index (vertex) and a
     * flat input (fragment) do. pb44 (Core Animation's formats and write masks, no blending): no word. */
#define G(n, k) { n, k, 0, 0, 0, 0, { 0 }, 0, 0, 0, { { 0, 0 } } }
    G("r_plain-0", 1), G("r_plain-1", 2), G("r_d32-0", 1), G("r_d32-1", 2), G("r_d32s8-0", 1), G("r_d32s8-1", 2),
    G("r_ms4-0", 1), G("r_ms4-1", 2), G("r_ms4d32-0", 1), G("r_ms4d32-1", 2), G("v_const-0", 2), G("v_const-1", 1),
    G("v_inst-1", 1),
    G("c_rgba8-0", 1), G("c_bgra8-0", 1), G("c_bgra8s-0", 1), G("c_rgba16f-0", 1), G("c_bgr10a2-0", 1),
    G("m_rgb-0", 1), G("m_a-0", 1), G("m_none-0", 1), G("m_none-1", 2),
    /* pb45: local memory (NVuc section 0x15) changes no word of a graphics stage */
    G("l_frag-0", 1), G("l_frag-1", 2), G("l_frag8-0", 1), G("l_frag8-1", 2), G("l_vert-0", 2), G("l_vert-1", 1),
#undef G
    { "v_inst-0", 2, 0, 0, 0, 0, { 0 }, 0, 0, 1, { { 0x000, 0x10000 } } },
    { "v_quad-1", 2, 0, 0, 0, 0, { 0 }, 0, 0, 1, { { 0x000, 0x10000 } } },
    { "v_quad-0", 1, 0, 0, 0, 0, { 0 }, 0, 0, 1, { { 0x028, 0x1 } } },
};

static void wr(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }   /* the test hosts are little-endian, as the driver's */

static void uc_with(uint8_t *uc, size_t len, const uint32_t *ops, unsigned n) {
    memset(uc, 0, len);
    memcpy(uc, "NVuc", 4); wr(uc + 4, 1); uc[8] = 1; wr(uc + 0x18, (uint32_t)len);
    uc[0x10] = NVG_S3_STAGE_COMPUTE; uc[0x12] = 4;
    wr(uc + 0x20, 1); wr(uc + 0x24, 16 * n); wr(uc + 0x28, 0x40);   /* kind 1 at offset 0x40 (normalized) */
    for (unsigned i = 0; i < n; i++) wr(uc + 0x40 + 16 * i, ops[i]);
}

static void uc_with4(uint8_t *uc, size_t len, const uint32_t (*ins)[4], unsigned n, int stage) {
    uc_with(uc, len, (const uint32_t[]){ 0 }, 0);
    uc[0x10] = (uint8_t)stage; wr(uc + 0x24, 16 * n);
    for (unsigned i = 0; i < n; i++) for (unsigned k = 0; k < 4; k++) wr(uc + 0x40 + 16 * i + 4 * k, ins[i][k]);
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
            struct nvg_s3_mem m = { .global_load = r->global, .surface_store = r->surface_store };
            for (size_t j = 0; j < sizeof io_rows / sizeof io_rows[0]; j++)
                if (!strcmp(io_rows[j].name, r->name)) { m.instance_id = io_rows[j].instance_id; m.flat_input = io_rows[j].flat_input; }
            nvg_s3_state_graphics_mem(got, r->kind == 1, &m);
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
    /* pb41 ofst / ofsts / ofsib (K1 19-dic, k1-results/ofst-20261219): a fragment that stores to device memory, with or
     * without a device load, exports +0x05c = 1 and +0x2dc = 5 (and +0x018 = 1 inside the interlock) */
    for (int load = 0; load < 2; load++) {
        uint8_t want[NVG_S3_STATE_SIZE], got[NVG_S3_STATE_SIZE];
        nvg_s3_state_graphics(want); wr(want + 0x5c, 1); wr(want + 0x2dc, 5);
        struct nvg_s3_mem m = { .global_load = load, .global_store = 1 };
        nvg_s3_state_graphics_mem(got, 1, &m);
        CHECK(!memcmp(want, got, NVG_S3_STATE_SIZE));
        nvg_s3_state_fragment_interlock(got); wr(want + 0x018, 1);
        CHECK(!memcmp(want, got, NVG_S3_STATE_SIZE));
    }
    /* pb41 ovso / omso / otso, ovsso / omsso / otsso, ofsld / omfsld (K1 20-dic, k1-results/m43-20261220): a vertex,
     * mesh or object stage storing to device memory with no device load exports +0x2dc = 5; storing only to a storage
     * texture, and a fragment that only reads storage textures, export no word */
    {
        uint8_t want[NVG_S3_STATE_SIZE], got[NVG_S3_STATE_SIZE];
        struct nvg_s3_mem gs = { .global_store = 1 }, ss = { .surface_store = 1 }, sl = { .surface_load = 1 };
        nvg_s3_state_graphics(want); wr(want + 0x2dc, 5);
        nvg_s3_state_graphics_mem(got, 0, &gs); CHECK(!memcmp(want, got, NVG_S3_STATE_SIZE));
        nvg_s3_state_graphics(want);
        nvg_s3_state_graphics_mem(got, 0, &ss); CHECK(!memcmp(want, got, NVG_S3_STATE_SIZE));
        nvg_s3_state_graphics_mem(got, 1, &sl); CHECK(!memcmp(want, got, NVG_S3_STATE_SIZE));
    }

    /* nvg_s3_nvuc_memory: LDG (0x981), STG (0x986), SUST (0xf9b), SULD (0xf97), EXIT (0x94d), an unknown opcode */
    uint8_t uc[0x100]; struct nvg_s3_mem m;
    const uint32_t a[] = { 0x94d }, b[] = { 0x981, 0x94d }, c[] = { 0xf9b, 0x94d }, d[] = { 0xf97, 0x986 }, e[] = { 0xfff };
    uc_with(uc, sizeof uc, a, 1); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.global_load && !m.global_store);
    uc_with(uc, sizeof uc, b, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.global_load && !m.global_store);
    uc_with(uc, sizeof uc, c, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.surface_store && !m.surface_load);
    uc_with(uc, sizeof uc, d, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.surface_load && m.global_store);
    uc_with(uc, sizeof uc, e, 1); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.unknown_op == 0xfff && m.global_load && !m.global_store);
    CHECK(nvg_s3_nvuc_memory((const uint8_t *)"nope", 4, &m) == NVG_S3_BAD_NVUC);
    /* generic LD/ST: device memory, a store for ST (0x385, 0x985) */
    const uint32_t g1[] = { 0x980, 0x94d }, g2[] = { 0x985, 0x94d };
    uc_with(uc, sizeof uc, g1, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.generic && !m.generic_store);
    nvg_s3_mem_generic_as_global(&m); CHECK(m.global_load && !m.global_store && !m.generic);
    uc_with(uc, sizeof uc, g2, 2); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.generic && m.generic_store);
    nvg_s3_mem_generic_as_global(&m); CHECK(m.global_load && m.global_store && !m.generic);
    /* pb43's instructions as nvdisasm named them: ALD R0, a[0x2f8] / a[0x2fc]; IPA.CONSTANT R0, a[0x80] / IPA.PASS R0, a[0x7c] */
    static const uint32_t ald_inst[][4] = { { 0xff007321, 0x0002f8ff, 0, 0x000e2200 }, { 0x0000794d, 0, 0, 0 } },
                          ald_vid[][4] = { { 0xff007321, 0x0002fcff, 0, 0x000e2200 }, { 0x0000794d, 0, 0, 0 } },
                          ipa_flat[][4] = { { 0x00007326, 0x000000ff, 0x000e4020, 0x000ff000 }, { 0x0000794d, 0, 0, 0 } },
                          ipa_pass[][4] = { { 0x00007326, 0x000000ff, 0x000e001f, 0x000e3000 }, { 0x0000794d, 0, 0, 0 } };
    uc_with4(uc, sizeof uc, ald_inst, 2, NVG_S3_STAGE_VERTEX); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.instance_id && !m.flat_input);
    uc_with4(uc, sizeof uc, ald_vid, 2, NVG_S3_STAGE_VERTEX); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.instance_id);
    uc_with4(uc, sizeof uc, ipa_flat, 2, NVG_S3_STAGE_FRAGMENT); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.flat_input && !m.instance_id);
    uc_with4(uc, sizeof uc, ipa_pass, 2, NVG_S3_STAGE_FRAGMENT); CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.flat_input);
    /* K1 2026-12-11 math_precision: the f32<->f64 conversions ptxas emitted for sm_120, named F2F by nvdisasm 13.5.37 (0x310) */
    static const uint32_t f2f[][4] = { { 0x00167310, 0x0000000a, 0x00301000, 0x000e6200 }, { 0x00137310, 0x0000000a, 0x0030d000, 0x000ea200 },
                                       { 0x00047310, 0x00000004, 0x00201800, 0x010f2400 }, { 0x0000794d, 0, 0, 0 } };
    uc_with4(uc, sizeof uc, f2f, 4, NVG_S3_STAGE_COMPUTE);
    CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.global_load && !m.global_store && !m.unknown_op);
    /* K1 2026-12-11 22:45, pb48 (k1-results/oracles-20261211-224318/pb48.tar.xz, s3_states.py): the 20 tessellation pipelines'
     * control (6) and evaluation (7) exports, the words each differs from nvg_s3_state_graphics in. name, stage, domain,
     * spacing, ccw, point mode, global (the control stage loads the table from global memory), words. */
    struct trow { const char *name; int stage, domain, spacing, ccw, point, global; unsigned n; struct { uint32_t off, v; } w[5]; };
    static const struct trow tess_rows[] = {
    { "tq_p-6", 6, 1, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_p-7", 7, 1, 1, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 } } },
    { "tt_p-6", 6, 0, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_p-7", 7, 0, 0, 0, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x900 } } },
    { "tq_eq-6", 6, 1, 0, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_eq-7", 7, 1, 0, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x202 }, { 0x00c, 0x901 } } },
    { "tq_ev-6", 6, 1, 2, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_ev-7", 7, 1, 2, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7c }, { 0x00c, 0x901 } } },
    { "tq_cw-6", 6, 1, 1, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_cw-7", 7, 1, 1, 0, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x900 } } },
    { "tq_pt-6", 6, 1, 1, 1, 1, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_pt-7", 7, 1, 1, 1, 1, 0, 4, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 }, { 0x010, 0x1 } } },
    { "tq_pv-6", 6, 1, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_pv-7", 7, 1, 1, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 } } },
    { "tq_x-6", 6, 1, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_x-7", 7, 1, 1, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 } } },
    { "tq_o3-6", 6, 1, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_o3-7", 7, 1, 1, 1, 0, 0, 3, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 } } },
    { "tt_od-6", 6, 0, 1, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_od-7", 7, 0, 1, 0, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x8e7b }, { 0x00c, 0x900 } } },
    { "tt_ev-6", 6, 0, 2, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_ev-7", 7, 0, 2, 0, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x8e7c }, { 0x00c, 0x900 } } },
    { "tt_ccw-6", 6, 0, 0, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_ccw-7", 7, 0, 0, 1, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 } } },
    { "tt_pt-6", 6, 0, 0, 0, 1, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_pt-7", 7, 0, 0, 0, 1, 0, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x900 }, { 0x010, 0x1 } } },
    { "tt_pv-6", 6, 0, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_pv-7", 7, 0, 0, 0, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x900 } } },
    { "tt_x-6", 6, 0, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_x-7", 7, 0, 0, 0, 0, 0, 3, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x900 } } },
    { "ti_eq-6", 6, 2, 0, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "ti_eq-7", 7, 2, 0, 1, 0, 0, 3, { { 0x004, 0x8e7a }, { 0x008, 0x202 }, { 0x00c, 0x901 } } },
    { "ti_od-6", 6, 2, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "ti_od-7", 7, 2, 1, 1, 0, 0, 3, { { 0x004, 0x8e7a }, { 0x008, 0x8e7b }, { 0x00c, 0x901 } } },
    { "ti_ev-6", 6, 2, 2, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "ti_ev-7", 7, 2, 2, 1, 0, 0, 3, { { 0x004, 0x8e7a }, { 0x008, 0x8e7c }, { 0x00c, 0x901 } } },
    { "ti_cw-6", 6, 2, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "ti_cw-7", 7, 2, 0, 0, 0, 0, 3, { { 0x004, 0x8e7a }, { 0x008, 0x202 }, { 0x00c, 0x900 } } },
    { "ti_x-6", 6, 2, 0, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "ti_x-7", 7, 2, 0, 1, 0, 0, 3, { { 0x004, 0x8e7a }, { 0x008, 0x202 }, { 0x00c, 0x901 } } },
    /* pb51 (K1 11-dic 23:15, the device's own widened layout): the resource variants; an evaluation stage that samples or loads gets +0x2dc=5 like any
     * stage that reads memory (the plain ones above have none) */
    { "tq_r-6", 6, 1, 1, 1, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_r-7", 7, 1, 1, 1, 0, 1, 4, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tq_rx-7", 7, 1, 1, 1, 0, 1, 4, { { 0x004, 0x7 }, { 0x008, 0x8e7b }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_r-6", 6, 0, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    { "tt_r-7", 7, 0, 0, 0, 0, 1, 4, { { 0x004, 0x4 }, { 0x008, 0x202 }, { 0x00c, 0x900 }, { 0x2dc, 0x5 } } },
    { "ti_r-7", 7, 2, 0, 1, 0, 1, 4, { { 0x004, 0x8e7a }, { 0x008, 0x202 }, { 0x00c, 0x901 }, { 0x2dc, 0x5 } } },
    };
    for (size_t i = 0; i < sizeof tess_rows / sizeof tess_rows[0]; i++) {
        const struct trow *r = &tess_rows[i];
        uint8_t want[NVG_S3_STATE_SIZE], got[NVG_S3_STATE_SIZE];
        struct nvg_s3_tess t = { r->domain, r->spacing, r->ccw, r->point };
        nvg_s3_state_graphics(want);
        for (unsigned j = 0; j < r->n; j++) wr(want + r->w[j].off, r->w[j].v);
        if (r->stage == NVG_S3_STAGE_TESS_CONTROL) nvg_s3_state_tess_control(got, r->global);
        else CHECK(nvg_s3_state_tess_eval(got, &t, r->global) == 0);
        if (memcmp(want, got, NVG_S3_STATE_SIZE)) { fprintf(stderr, "FAIL tess %s\n", r->name); fails++; }
    }
    { uint8_t st[NVG_S3_STATE_SIZE]; struct nvg_s3_tess bad = { 3, 0, 0, 0 }; CHECK(nvg_s3_state_tess_eval(st, &bad, 0) == -1); }
    {   /* pb50 tq_st (store: 5) and tq_rst (load and store: 8), quad, fractional odd, ccw */
        uint8_t st[NVG_S3_STATE_SIZE]; struct nvg_s3_tess q = { NVG_S3_TESS_QUADS, 1, 1, 0 }; uint32_t v;
        CHECK(nvg_s3_state_tess_eval(st, &q, 1) == 0); memcpy(&v, st + 0x2dc, 4); CHECK(v == 5);
        memcpy(&v, st + 0x008, 4); CHECK(v == 0x8e7b);
        CHECK(nvg_s3_state_tess_eval(st, &q, 2) == 0); memcpy(&v, st + 0x2dc, 4); CHECK(v == 8);
    }
    CHECK(nvg_s3_key_slot(NVG_S3_STAGE_TESS_CONTROL) == 3 && nvg_s3_key_slot(NVG_S3_STAGE_TESS_EVAL) == 4);
    /* K1 2026-12-11 22:45 math_precision: 0xe2a is DSETP with a uniform-register operand (nvdisasm 13.5.37: DSETP.LT.AND P2, PT, R20, UR6, P2) */
    static const uint32_t dsetp[][4] = { { 0x14007e2a, 0x00000006, 0x09741000, 0x001e2400 }, { 0x0000794d, 0, 0, 0 } };
    uc_with4(uc, sizeof uc, dsetp, 2, NVG_S3_STAGE_COMPUTE);
    CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.global_load && !m.global_store && !m.unknown_op);
    /* the description of a refused NVuc: its sections and the record of the unknown one */
    uc_with(uc, sizeof uc, a, 1); wr(uc + 0x20, 99);
    char what[256]; uint32_t kk = 0;
    /* 23 55 58 83 in compute: int64 division's subroutines (K1 2026-12-11 int64_math, CALL.REL), known there */
    uc_with(uc, sizeof uc, a, 1); wr(uc + 0x20, 23);
    CHECK(!nvg_s3_nvuc_unknown_kind(uc, sizeof uc, &kk));
    uc_with(uc, sizeof uc, a, 1); wr(uc + 0x20, 99);
    CHECK(nvg_s3_nvuc_unknown_kind(uc, sizeof uc, &kk) && kk == 99);
    nvg_s3_nvuc_describe(uc, sizeof uc, what, sizeof what);
    /* a record with its kind alone (no data, no size, no word) is never a reason to refuse: 0x3e in a fragment before the RTX 50 */
    uint8_t em[128]; memset(em, 0, sizeof em); memcpy(em, uc, 0x20); wr(em + 0x20, 0x3e); wr(em + 0x18, 0x40); em[8] = 1; em[9] = 0;
    CHECK(!nvg_s3_nvuc_unknown_kind(em, sizeof em, &kk));
    wr(em + 0x30, 1);
    CHECK(nvg_s3_nvuc_unknown_kind(em, sizeof em, &kk) && kk == 0x3e);
    /* 0x3e in a fragment with its four words: the constant colour (float4(0, 1, 0, 1)) of a fragment that writes constants
     * alone, inline (RTX 20 to 40); with data behind it, or in another stage, it stays unknown */
    uint8_t fc[128]; memcpy(fc, em, sizeof fc); memset(fc + 0x20, 0, 0x20); wr(fc + 0x20, 0x3e);
    wr(fc + 0x34, 0x3f800000u); wr(fc + 0x3c, 0x3f800000u); fc[0x10] = NVG_S3_STAGE_FRAGMENT; fc[0x11] = 0;   /* the stage (u16 at 0x10) */
    CHECK(nvg_s3_nvuc_stage(fc, sizeof fc) == NVG_S3_STAGE_FRAGMENT && !nvg_s3_nvuc_unknown_kind(fc, sizeof fc, &kk));
    wr(fc + 0x28, 0x40);
    CHECK(nvg_s3_nvuc_unknown_kind(fc, sizeof fc, &kk) && kk == 0x3e);
    CHECK(strstr(what, "99(16)") && strstr(what, "first unknown record 00000063"));
    /* +0x12 is the card's generation (1 Turing, 2 Ampere, 5 Ada, 4 Blackwell): every one is a compute NVuc */
    for (unsigned g = 1; g <= 5; g++) {
        uc_with(uc, sizeof uc, a, 1); uc[0x12] = (uint8_t)g;
        CHECK(nvg_s3_nvuc_stage(uc, sizeof uc) == NVG_S3_STAGE_COMPUTE);
    }
    /* sm_75 to sm_89 opcodes: a constant-bank IMAD touches no memory, a bindful surface store and a generic atomic do */
    uc_with(uc, sizeof uc, (const uint32_t[]){ 0x624 }, 1);
    CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && !m.unknown_op && !m.global_load);
    uc_with(uc, sizeof uc, (const uint32_t[]){ 0xb9d, 0x38a }, 2);
    CHECK(nvg_s3_nvuc_memory(uc, sizeof uc, &m) == NVG_S3_OK && m.surface_store && m.generic && m.generic_store);
    uc_with(uc, sizeof uc, a, 1); wr(uc + 0x20, 99);
    nvg_s3_nvuc_describe(uc, sizeof uc, what, 12);
    CHECK(strlen(what) < 12);
    printf("%s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
