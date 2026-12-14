/* SPDX-License-Identifier: Apache-2.0 */
/* Host tests of nvg-core against what the RTX 5050 reported (metal/caps/ files of 620.70.06, probe windows 1-3). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_core.h"
#include "nvg_glvc_state.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const struct nvg_format *by_name(const char *name)
{
    for (size_t i = 0; i < nvg_format_count(); i++)
        if (!strcmp(nvg_format_at(i)->name, name)) return nvg_format_at(i);
    return NULL;
}
static struct nvg_texture_desc tex(const char *fmt, uint32_t type, uint64_t w, uint64_t h, uint32_t usage)
{
    struct nvg_texture_desc d = { 0 };
    const struct nvg_format *f = by_name(fmt);
    d.pixel_format = f ? f->mtl : 0;
    d.type = type; d.width = w; d.height = h; d.depth = 1; d.mipmaps = 1; d.array_length = 1; d.samples = 1;
    d.storage = NVG_MTL_STORAGE_PRIVATE; d.usage = usage;
    return d;
}

static struct nvg_check chk(const char *fmt, uint32_t type, uint64_t w, uint64_t h, uint32_t usage)
{
    struct nvg_texture_desc d = tex(fmt, type, w, h, usage);
    return nvg_check_texture(&d);
}

static void test_formats(void)
{
    uint32_t prev = 0;
    int astc = 0, bc = 0;
    for (size_t i = 0; i < nvg_format_count(); i++) {
        const struct nvg_format *f = nvg_format_at(i);
        CHECK(i == 0 || f->mtl > prev, "table not sorted at %s", f->name);
        prev = f->mtl;
        CHECK(nvg_format_lookup(f->mtl) == f, "lookup %u", f->mtl);
        if (f->cls == NVG_FMT_ASTC) { astc++; CHECK(!f->vk && !f->vk_features, "ASTC %s must have no driver format", f->name); }
        if (f->cls == NVG_FMT_BC) { bc++; CHECK(f->vk && f->vk_features == 0x1d401u, "BC %s features 0x%x", f->name, f->vk_features); }
        if ((f->cls == NVG_FMT_PLAIN && f->mtl != 1) || f->cls == NVG_FMT_DEPTH) CHECK(f->vk != 0, "%s has no VkFormat", f->name);
        if (f->cls == NVG_FMT_ETC || f->cls == NVG_FMT_PVRTC || f->cls == NVG_FMT_APPLE) CHECK(!f->vk_features, "%s", f->name);
    }
    CHECK(astc == 42, "ASTC formats %d", astc);   /* 14 block sizes x (LDR, sRGB, HDR) */
    CHECK(bc == 14, "BC formats %d", bc);
    CHECK(!nvg_format_lookup(0) && !nvg_format_lookup(9999), "invalid lookups");
    const struct nvg_format *f = nvg_format_lookup(70);
    CHECK(f && !strcmp(f->name, "RGBA8Unorm") && f->vk == 37 && f->vk_features == 0x1dd83u, "RGBA8Unorm");
    f = nvg_format_lookup(152);
    CHECK(f && !strcmp(f->name, "BC7_RGBAUnorm") && f->vk == 145 && f->block_w == 4 && f->bytes_per_block == 16, "BC7");
    f = nvg_format_lookup(261);
    CHECK(f && (f->flags & NVG_FMT_STENCIL_VIEW) && f->vk == 130, "X32_Stencil8");
    CHECK(nvg_supports_bc() && !nvg_supports_astc() && !nvg_supports_memoryless() && !nvg_supports_tile_shaders(), "device answers");
    CHECK(nvg_sparse_tile_size_in_bytes() == 65536, "sparseTileSizeInBytes");
}

static void expect(struct nvg_check c, enum nvg_verdict v, const char *what)
{
    CHECK(c.verdict == v, "%s: verdict %d, want %d (%s)", what, c.verdict, v, c.why);
    CHECK(c.why && *c.why, "%s: no reason", what);
}

static void test_rules(void)
{
    const uint32_t R = NVG_MTL_USAGE_SHADER_READ, W = NVG_MTL_USAGE_SHADER_WRITE, RT = NVG_MTL_USAGE_RENDER_TARGET;
    struct nvg_texture_desc d;

    expect(chk("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 1024, 1024, R | W | RT), NVG_OK, "RGBA8 RW RT");
    expect(chk("BC7_RGBAUnorm", NVG_MTL_TEXTURE_2D, 1024, 1024, R), NVG_OK, "BC7 sampled");
    d = tex("BC1_RGBA", NVG_MTL_TEXTURE_3D, 64, 64, R); d.depth = 16;
    expect(nvg_check_texture(&d), NVG_OK, "BC1 3D");
    expect(chk("Depth32Float", NVG_MTL_TEXTURE_2D, 1920, 1080, R | RT), NVG_OK, "D32F RT");

    /* What the GPU does not have: reported, never emulated. */
    const char *astc[] = { "ASTC_4x4_LDR", "ASTC_8x8_sRGB", "ASTC_12x12_HDR" };
    for (int i = 0; i < 3; i++) {
        struct nvg_check c = chk(astc[i], NVG_MTL_TEXTURE_2D, 256, 256, R);
        expect(c, NVG_UNSUPPORTED, astc[i]);
        CHECK(strstr(c.why, "ASTC") && strstr(c.why, "BC1-BC7"), "ASTC reason: %s", c.why);
    }
    expect(chk("ETC2_RGB8", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_UNSUPPORTED, "ETC2");
    expect(chk("EAC_R11Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_UNSUPPORTED, "EAC");
    expect(chk("PVRTC_RGBA_4BPP", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_UNSUPPORTED, "PVRTC");
    expect(chk("RG8Unorm_sRGB", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_UNSUPPORTED, "RG8Unorm_sRGB");
    /* the packed 16-bit formats and R8 sRGB are the driver's own (R5G6B5, A1R5G5B5, R5G5B5A1, R4G4B4A4, R8_SRGB) */
    expect(chk("B5G6R5Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_OK, "B5G6R5");
    expect(chk("B5G6R5Unorm", NVG_MTL_TEXTURE_2D, 256, 256, RT), NVG_OK, "B5G6R5 render target");
    expect(chk("BGR5A1Unorm", NVG_MTL_TEXTURE_2D, 256, 256, RT), NVG_OK, "BGR5A1 render target");
    expect(chk("ABGR4Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_OK, "ABGR4");
    expect(chk("A1BGR5Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_OK, "A1BGR5");
    expect(chk("ABGR4Unorm", NVG_MTL_TEXTURE_2D, 256, 256, RT), NVG_UNSUPPORTED, "ABGR4 render target (no attachment feature)");
    expect(chk("R8Unorm_sRGB", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_OK, "R8Unorm_sRGB");
    /* XR: kept in RGBA16F / A2R10G10B10 (the GPU sees the same values); render, blend and sample */
    expect(chk("BGRA10_XR", NVG_MTL_TEXTURE_2D, 256, 256, R | RT), NVG_OK, "BGRA10_XR");
    expect(chk("BGR10_XR_sRGB", NVG_MTL_TEXTURE_2D, 256, 256, R | RT), NVG_OK, "BGR10_XR_sRGB");
    expect(chk("A8Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_PENDING, "A8Unorm");
    expect(chk("GBGR422", NVG_MTL_TEXTURE_2D, 256, 256, R), NVG_UNSUPPORTED, "GBGR422");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 256, 256, RT); d.storage = NVG_MTL_STORAGE_MEMORYLESS;
    expect(nvg_check_texture(&d), NVG_UNSUPPORTED, "memoryless texture");

    /* Metal's own validation. */
    expect(chk("BC7_RGBAUnorm", NVG_MTL_TEXTURE_2D, 256, 256, R | RT), NVG_INVALID, "BC7 RT");
    expect(chk("BC3_RGBA", NVG_MTL_TEXTURE_2D, 256, 256, R | W), NVG_INVALID, "BC3 write");
    d = tex("BC1_RGBA", NVG_MTL_TEXTURE_2D_MS, 256, 256, R); d.samples = 4;
    expect(nvg_check_texture(&d), NVG_INVALID, "BC1 MSAA");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R); d.samples = 4;
    expect(nvg_check_texture(&d), NVG_INVALID, "2D with samples");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D_MS, 256, 256, RT); d.samples = 3;
    expect(nvg_check_texture(&d), NVG_INVALID, "3 samples");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R); d.mipmaps = 10;
    expect(nvg_check_texture(&d), NVG_INVALID, "too many mips");
    d.mipmaps = 9;
    expect(nvg_check_texture(&d), NVG_OK, "full mip chain");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_CUBE, 256, 128, R);
    expect(nvg_check_texture(&d), NVG_INVALID, "non-square cube");
    expect(chk("Depth32Float", NVG_MTL_TEXTURE_3D, 64, 64, R), NVG_INVALID, "3D depth");
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 256, 256, R); d.pixel_format = 0;
    expect(nvg_check_texture(&d), NVG_INVALID, "invalid format");

    /* The driver's feature bits decide usage: sRGB colour is not a storage image on this driver (0x1dd81). */
    expect(chk("RGBA8Unorm_sRGB", NVG_MTL_TEXTURE_2D, 64, 64, R | W), NVG_UNSUPPORTED, "sRGB write");
    expect(chk("RGBA8Unorm_sRGB", NVG_MTL_TEXTURE_2D, 64, 64, R | RT), NVG_OK, "sRGB RT");
    expect(chk("BGRA8Unorm_sRGB", NVG_MTL_TEXTURE_2D, 64, 64, R | W | RT), NVG_OK, "sRGB RT with write (Apple's GL drawable)");

    /* Sparse. */
    d = tex("RGBA8Unorm", NVG_MTL_TEXTURE_2D, 16384, 16384, R); d.sparse = 1; d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64; d.mipmaps = 15;
    expect(nvg_check_texture(&d), NVG_OK, "sparse RGBA8 64K");
    d.sparse_page_size = NVG_MTL_SPARSE_PAGE_16; expect(nvg_check_texture(&d), NVG_UNSUPPORTED, "sparse 16K pages");
    d.sparse_page_size = NVG_MTL_SPARSE_PAGE_256; expect(nvg_check_texture(&d), NVG_PENDING, "sparse 256K pages");
    d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64; d.storage = NVG_MTL_STORAGE_SHARED;
    expect(nvg_check_texture(&d), NVG_INVALID, "sparse shared");
    d = tex("Depth32Float", NVG_MTL_TEXTURE_2D_MS, 1024, 1024, RT); d.samples = 4; d.sparse = 1; d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64;
    expect(nvg_check_texture(&d), NVG_UNSUPPORTED, "sparse MSAA depth");
    d = tex("Depth32Float_Stencil8", NVG_MTL_TEXTURE_2D, 1024, 1024, RT); d.sparse = 1; d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64;
    expect(nvg_check_texture(&d), NVG_PENDING, "sparse depth+stencil");
    d = tex("ASTC_4x4_LDR", NVG_MTL_TEXTURE_2D, 1024, 1024, R); d.sparse = 1; d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64;
    expect(nvg_check_texture(&d), NVG_UNSUPPORTED, "sparse ASTC");

    struct nvg_heap_desc h = { NVG_MTL_HEAP_SPARSE, NVG_MTL_STORAGE_PRIVATE, 64u << 20, NVG_MTL_SPARSE_PAGE_64 };
    expect(nvg_check_heap(&h), NVG_OK, "sparse heap");
    h.sparse_page_size = NVG_MTL_SPARSE_PAGE_16; expect(nvg_check_heap(&h), NVG_UNSUPPORTED, "sparse heap 16K");
    h.sparse_page_size = 7; expect(nvg_check_heap(&h), NVG_INVALID, "sparse heap bad page size");
    h.type = NVG_MTL_HEAP_PLACEMENT; h.storage = NVG_MTL_STORAGE_MEMORYLESS; expect(nvg_check_heap(&h), NVG_UNSUPPORTED, "memoryless heap");
    h.storage = NVG_MTL_STORAGE_SHARED; expect(nvg_check_heap(&h), NVG_OK, "placement heap");

    struct nvg_render_pass_tile t = { 0 };
    expect(nvg_check_render_pass_tile(&t), NVG_OK, "no tile memory");
    t.tile_width = 32; t.tile_height = 32; expect(nvg_check_render_pass_tile(&t), NVG_UNSUPPORTED, "tile size");
    t.tile_width = t.tile_height = 0; t.imageblock_sample_length = 32;
    struct nvg_check c = nvg_check_render_pass_tile(&t);
    expect(c, NVG_UNSUPPORTED, "imageblocks");
    CHECK(strstr(c.why, "imageblock") != NULL, "imageblock reason: %s", c.why);
    t.imageblock_sample_length = 0; t.threadgroup_memory_length = 1024; expect(nvg_check_render_pass_tile(&t), NVG_UNSUPPORTED, "tile threadgroup memory");
}

/* Every SPARSE_FMT line of window 1: the rules agree with the driver, and one tile is one 64 KiB block. */
static void test_sparse_vectors(const char *path)
{
    FILE *fp = fopen(path, "r");
    CHECK(fp != NULL, "cannot open %s", path);
    if (!fp) return;
    char line[512];
    int lines = 0, tiles = 0;
    while (fgets(line, sizeof line, fp)) {
        char name[64], shape[16];
        int image;
        if (sscanf(line, "SPARSE_FMT %63s %15s image=%d", name, shape, &image) != 3) continue;
        lines++;
        const struct nvg_format *f = by_name(name);
        CHECK(f != NULL, "unknown format %s", name);
        if (!f) continue;
        uint32_t samples = 1, type = NVG_MTL_TEXTURE_2D;
        if (!strcmp(shape, "3D")) type = NVG_MTL_TEXTURE_3D;
        else if (shape[2] == 'x') { samples = (uint32_t)atoi(shape + 3); type = NVG_MTL_TEXTURE_2D_MS; }
        struct nvg_texture_desc d = tex(name, type, 1024, 1024, NVG_MTL_USAGE_SHADER_READ);
        d.samples = samples; d.sparse = 1; d.sparse_page_size = NVG_MTL_SPARSE_PAGE_64;
        if (type == NVG_MTL_TEXTURE_3D) d.depth = 64;
        struct nvg_check c = nvg_check_texture(&d);
        const char *a = strstr(line, "aspects=");
        int aspects = a ? atoi(a + 8) : 0;
        if (image != 0) {
            /* The driver refuses the image: ASTC (no decoder) or BC multisample (invalid in Metal too). */
            CHECK(c.verdict == NVG_UNSUPPORTED || c.verdict == NVG_INVALID, "%s %s: driver refuses, rules say %d", name, shape, c.verdict);
            continue;
        }
        if (!aspects) {
            CHECK(c.verdict == NVG_UNSUPPORTED, "%s %s: no sparse aspects, rules say %d (%s)", name, shape, c.verdict, c.why);
            continue;
        }
        if (aspects == 1) CHECK(c.verdict == NVG_OK, "%s %s: driver offers sparse, rules say %d (%s)", name, shape, c.verdict, c.why);
        for (const char *p = strstr(line, "[aspect="); p; p = strstr(p + 1, "[aspect=")) {
            unsigned asp, gw, gh, gd;
            if (sscanf(p, "[aspect=0x%x granularity=%ux%ux%u", &asp, &gw, &gh, &gd) != 4) continue;
            uint64_t bytes = f->bytes_per_block;
            if (asp == 0x4) bytes = 1;                                 /* stencil aspect */
            else if (asp == 0x2 && (f->flags & NVG_FMT_HAS_STENCIL)) bytes = f->bytes_per_block - 1;
            uint64_t blocks = (uint64_t)(gw / f->block_w) * (gh / f->block_h) * gd;
            CHECK(blocks * bytes * samples == NVG_SPARSE_PAGE, "%s %s: granularity %ux%ux%u is %llu bytes", name, shape, gw, gh, gd,
                  (unsigned long long)(blocks * bytes * samples));
            tiles++;
        }
    }
    fclose(fp);
    CHECK(lines == 112, "SPARSE_FMT lines %d", lines);
    CHECK(tiles == 71, "granularities checked %d", tiles);
    printf("sparse vectors: %d lines, %d granularities = 64 KiB\n", lines, tiles);
}

/* The mip tail the driver reported (probe P2, window 2): starts at the first level smaller than one tile in any
 * dimension, and sits after the tiles of the earlier levels in (level, layer, z, y, x) order. */
static uint32_t first_level_below(uint32_t w, uint32_t h, uint32_t d, uint32_t gw, uint32_t gh, uint32_t gd, uint32_t mips)
{
    for (uint32_t m = 0; m < mips; m++) {
        uint32_t mw = w >> m ? w >> m : 1, mh = h >> m ? h >> m : 1, md = d >> m ? d >> m : 1;
        if (mw < gw || mh < gh || md < gd) return m;
    }
    return mips;
}
static void test_tail_vectors(void)
{
    struct { const char *what; uint32_t w, h, d, mips, gw, gh, gd, lod; uint64_t size, offset, total; } v[] = {
        { "RGBA8 16384", 16384, 16384, 1, 15, 128, 128, 1, 8, 65536, 1431633920ull, 1431699456ull },
        { "RGBA16F 8192", 8192, 8192, 1, 14, 128, 64, 1, 7, 65536, 0, 0 },
        { "BC7 8192", 8192, 8192, 1, 14, 256, 256, 1, 6, 65536, 0, 0 },
        { "BC1 8192", 8192, 8192, 1, 14, 512, 256, 1, 5, 65536, 0, 0 },
        { "RGBA8 3D 512", 512, 512, 512, 10, 32, 32, 16, 5, 65536, 0, 0 },
        { "D32F no mips", 4096, 4096, 1, 1, 128, 128, 1, 1, 0, 0, 0 },
    };
    struct nvg_sparse_heap *heap = nvg_sparse_heap_create(1ull << 30);
    for (size_t i = 0; i < sizeof v / sizeof v[0]; i++) {
        CHECK(first_level_below(v[i].w, v[i].h, v[i].d, v[i].gw, v[i].gh, v[i].gd, v[i].mips) == v[i].lod, "%s: tail rule", v[i].what);
        struct nvg_sparse_layout l = { v[i].w, v[i].h, v[i].d, v[i].mips, 1, v[i].gw, v[i].gh, v[i].gd, v[i].lod, v[i].size, v[i].offset, 0, 0 };
        const char *why;
        struct nvg_sparse_texture *t = nvg_sparse_texture_create(heap, &l, &why);
        CHECK(t != NULL, "%s: %s", v[i].what, why);
        if (!t) continue;
        CHECK(nvg_sparse_first_mip_in_tail(t) == v[i].lod, "%s firstMipmapInTail", v[i].what);
        CHECK(nvg_sparse_tail_size(t) == v[i].size, "%s tailSizeInBytes", v[i].what);
        if (v[i].offset) {
            uint64_t tiles = 0;
            for (uint32_t m = 0; m < v[i].lod; m++) {
                struct nvg_size s = nvg_sparse_mip_tiles(t, m);
                tiles += s.width * s.height * s.depth;
            }
            CHECK(tiles * NVG_SPARSE_PAGE == v[i].offset, "%s: %llu tiles before the tail", v[i].what, (unsigned long long)tiles);
            CHECK(v[i].offset + v[i].size == v[i].total, "%s image size", v[i].what);
        }
        nvg_sparse_texture_destroy(t);
    }
    nvg_sparse_heap_destroy(heap);
}

static struct nvg_region reg(uint64_t x, uint64_t y, uint64_t z, uint64_t w, uint64_t h, uint64_t d)
{
    struct nvg_region r = { { x, y, z }, { w, h, d } };
    return r;
}

static void test_convert(void)
{
    struct nvg_size ts = { 128, 128, 1 };
    struct nvg_region px = reg(100, 0, 0, 200, 129, 1), tl, back;
    nvg_convert_sparse_pixel_regions(&px, &tl, ts, NVG_MTL_ALIGN_OUTWARD, 1);
    CHECK(tl.origin.x == 0 && tl.size.width == 3 && tl.origin.y == 0 && tl.size.height == 2 && tl.size.depth == 1, "outward");
    nvg_convert_sparse_pixel_regions(&px, &tl, ts, NVG_MTL_ALIGN_INWARD, 1);
    CHECK(tl.origin.x == 1 && tl.size.width == 1 && tl.origin.y == 0 && tl.size.height == 1, "inward");
    px = reg(10, 10, 0, 20, 20, 1);
    nvg_convert_sparse_pixel_regions(&px, &tl, ts, NVG_MTL_ALIGN_INWARD, 1);
    CHECK(tl.size.width == 0 && tl.size.height == 0, "inward inside one tile is empty");
    tl = reg(2, 3, 0, 4, 1, 1);
    nvg_convert_sparse_tile_regions(&tl, &back, ts, 1);
    CHECK(back.origin.x == 256 && back.origin.y == 384 && back.size.width == 512 && back.size.height == 128 && back.size.depth == 1, "tile->pixel");
}

static void test_update(void)
{
    struct nvg_sparse_bind b[64];
    size_t n;
    const char *why;
    /* 1000x1000 RGBA8, 10 levels, 128x128 tiles: level 0 is 8x8 tiles (the last ones 104 texels wide), the tail
     * starts at level 3 (125 < 128). Tail offset = (64 + 16 + 4) tiles. */
    struct nvg_sparse_heap *heap = nvg_sparse_heap_create(16 * NVG_SPARSE_PAGE);
    struct nvg_sparse_layout l = { 1000, 1000, 1, 10, 1, 128, 128, 1, 3, 65536, 84 * 65536ull, 0, 0 };
    struct nvg_sparse_texture *t = nvg_sparse_texture_create(heap, &l, &why);
    CHECK(t != NULL, "create: %s", why);
    if (!t) return;
    CHECK(nvg_sparse_mip_tiles(t, 0).width == 8 && nvg_sparse_mip_tiles(t, 2).width == 2 && nvg_sparse_mip_tiles(t, 3).width == 0, "mip tiles");

    struct nvg_region r = reg(0, 0, 0, 2, 2, 1);
    uint32_t mip = 0, slice = 0;
    struct nvg_check c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, NULL, 0, &n);
    CHECK(c.verdict == NVG_OK && n == 4 && nvg_sparse_heap_free_pages(heap) == 16 && !nvg_sparse_is_mapped(t, 0, 0, 0, 0, 0), "count only");
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 4 && nvg_sparse_heap_free_pages(heap) == 12, "map 2x2: %s n=%zu", c.why, n);
    CHECK(b[0].x == 0 && b[0].y == 0 && b[0].w == 128 && b[0].h == 128 && b[0].d == 1 && b[0].page != NVG_NO_PAGE && !b[0].tail, "bind 0");
    CHECK(b[3].x == 128 && b[3].y == 128, "bind 3");
    CHECK(nvg_sparse_is_mapped(t, 0, 0, 1, 1, 0) && !nvg_sparse_is_mapped(t, 0, 0, 2, 0, 0), "residency");
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 0 && nvg_sparse_heap_free_pages(heap) == 12, "map again is a no-op");

    /* Two overlapping regions in one call: each new tile once. */
    struct nvg_region rr[2] = { reg(1, 1, 0, 2, 2, 1), reg(2, 2, 0, 1, 1, 1) };
    uint32_t mm[2] = { 0, 0 }, ss[2] = { 0, 0 };
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, rr, mm, ss, 2, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 3 && nvg_sparse_heap_free_pages(heap) == 9, "overlap n=%zu", n);

    /* The last tile of level 0 ends at the edge: 1000 - 7 * 128 = 104. */
    r = reg(7, 7, 0, 1, 1, 1);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 1 && b[0].x == 896 && b[0].w == 104 && b[0].h == 104, "edge tile w=%u", b[0].w);

    /* Any region of a tail level maps the whole tail, once. */
    struct nvg_region tr[2] = { reg(0, 0, 0, 1, 1, 1), reg(0, 0, 0, 1, 1, 1) };
    uint32_t tm[2] = { 5, 9 };
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, tr, tm, ss, 2, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 1 && b[0].tail && b[0].resource_offset == 84 * 65536ull && b[0].size == 65536 && b[0].mip == 3,
          "tail bind n=%zu off=%llu", n, (unsigned long long)b[0].resource_offset);
    CHECK(nvg_sparse_is_mapped(t, 3, 0, 0, 0, 0) && nvg_sparse_is_mapped(t, 9, 0, 0, 0, 0), "tail resident");
    CHECK(nvg_sparse_mapped_bytes(t) == 9 * 65536ull, "mapped bytes %llu", (unsigned long long)nvg_sparse_mapped_bytes(t));

    /* Refusals change nothing. */
    uint32_t before = nvg_sparse_heap_free_pages(heap);
    r = reg(7, 0, 0, 2, 1, 1);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_INVALID && n == 0 && nvg_sparse_heap_free_pages(heap) == before, "region outside level");
    mip = 10; r = reg(0, 0, 0, 1, 1, 1);
    CHECK(nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n).verdict == NVG_INVALID, "mip outside");
    mip = 0; slice = 1;
    CHECK(nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n).verdict == NVG_INVALID, "slice outside");
    slice = 0;
    r = reg(0, 4, 0, 8, 1, 1);   /* 8 new tiles, 7 pages free */
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_INVALID && strstr(c.why, "full") && nvg_sparse_heap_free_pages(heap) == before && !nvg_sparse_is_mapped(t, 0, 0, 0, 4, 0),
          "heap full is all or nothing: %s", c.why);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 2, &n);
    CHECK(c.verdict == NVG_INVALID && n == 8 && nvg_sparse_heap_free_pages(heap) == before, "small bind array");

    /* Unmap: binds without memory, pages back to the heap, unmapping twice is a no-op. */
    r = reg(0, 0, 0, 2, 2, 1);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_UNMAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 4 && b[0].page == NVG_NO_PAGE && nvg_sparse_heap_free_pages(heap) == before + 4, "unmap");
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_UNMAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 0, "unmap again");

    /* A bind the caller could not submit is undone: a map gives its pages back, an unmap takes the same pages back. */
    r = reg(0, 0, 0, 2, 1, 1);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 2 && b[0].prev_page == NVG_NO_PAGE && nvg_sparse_heap_free_pages(heap) == before + 2, "map for revert");
    CHECK(nvg_sparse_revert(t, b, n) == 0 && !nvg_sparse_is_mapped(t, 0, 0, 0, 0, 0) && nvg_sparse_heap_free_pages(heap) == before + 4, "revert map");
    struct nvg_region ur[2] = { reg(7, 7, 0, 1, 1, 1), reg(0, 0, 0, 1, 1, 1) };
    uint32_t um[2] = { 0, 4 }, us[2] = { 0, 0 };
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_UNMAP, ur, um, us, 2, b, 64, &n);
    uint32_t edge_page = b[0].prev_page;
    CHECK(c.verdict == NVG_OK && n == 2 && edge_page != NVG_NO_PAGE && b[1].tail && b[1].prev_page != NVG_NO_PAGE &&
          nvg_sparse_heap_free_pages(heap) == before + 6, "unmap for revert n=%zu", n);
    CHECK(nvg_sparse_revert(t, b, n) == 0 && nvg_sparse_is_mapped(t, 0, 0, 7, 7, 0) && nvg_sparse_is_mapped(t, 9, 0, 0, 0, 0) &&
          nvg_sparse_heap_free_pages(heap) == before + 4, "revert unmap");
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_UNMAP, ur, um, us, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 1 && b[0].prev_page == edge_page, "same page after revert");
    struct nvg_sparse_bind keep = b[0];
    r = reg(7, 7, 0, 1, 1, 1);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);   /* the page may be taken again */
    CHECK(c.verdict == NVG_OK && n == 1, "remap edge");
    if (b[0].page == edge_page) CHECK(nvg_sparse_revert(t, &keep, 1) == 1, "stale revert is refused");

    /* A second texture shares the heap. */
    struct nvg_sparse_layout l2 = { 256, 256, 1, 1, 1, 128, 128, 1, 1, 0, 0, 0, 0 };
    struct nvg_sparse_texture *t2 = nvg_sparse_texture_create(heap, &l2, &why);
    CHECK(t2 != NULL, "second texture: %s", why);
    r = reg(0, 0, 0, 2, 2, 1);
    c = nvg_sparse_update(t2, NVG_MTL_SPARSE_MAP, &r, &mip, &slice, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 4 && nvg_sparse_heap_free_pages(heap) == before, "shared heap");

    size_t k = nvg_sparse_texture_release(t, b, 64);
    CHECK(k == 4 + 1 && b[k - 1].tail && b[k - 1].page == NVG_NO_PAGE, "release t: %zu", k);
    nvg_sparse_texture_destroy(t);
    nvg_sparse_texture_destroy(t2);   /* its pages go back without binds: the VkImage goes with it */
    CHECK(nvg_sparse_heap_free_pages(heap) == 16, "heap empty again: %u", nvg_sparse_heap_free_pages(heap));
    nvg_sparse_heap_destroy(heap);
}

static void test_layers_and_3d(void)
{
    struct nvg_sparse_bind b[64];
    size_t n;
    const char *why;
    struct nvg_sparse_heap *heap = nvg_sparse_heap_create(64 * NVG_SPARSE_PAGE);
    /* 2D array, 3 layers, 256x256 RGBA8, tail per layer: offset after 3 x (4 + 1) tiles, stride 64 KiB. */
    struct nvg_sparse_layout l = { 256, 256, 1, 9, 3, 128, 128, 1, 2, 65536, 15 * 65536ull, 65536, 0 };
    struct nvg_sparse_texture *t = nvg_sparse_texture_create(heap, &l, &why);
    CHECK(t != NULL, "array: %s", why);
    struct nvg_region r[2] = { reg(0, 0, 0, 1, 1, 1), reg(0, 0, 0, 1, 1, 1) };
    uint32_t m[2] = { 4, 4 }, s[2] = { 2, 0 };
    struct nvg_check c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, r, m, s, 2, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 2 && b[0].resource_offset == 17 * 65536ull && b[1].resource_offset == 15 * 65536ull, "tail per layer");
    CHECK(nvg_sparse_is_mapped(t, 5, 2, 0, 0, 0) && !nvg_sparse_is_mapped(t, 5, 1, 0, 0, 0), "tail residency per layer");
    nvg_sparse_texture_destroy(t);

    l.single_miptail = 1; l.tail_stride = 0;
    t = nvg_sparse_texture_create(heap, &l, &why);
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, r, m, s, 2, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 1 && b[0].resource_offset == 15 * 65536ull, "single mip tail");
    CHECK(nvg_sparse_is_mapped(t, 5, 1, 0, 0, 0), "single tail covers every layer");
    nvg_sparse_texture_destroy(t);

    /* 3D 64x64x32 RGBA8, 32x32x16 tiles: 2x2x2 tiles at level 0, tail from level 1. */
    struct nvg_sparse_layout l3 = { 64, 64, 32, 7, 1, 32, 32, 16, 1, 65536, 8 * 65536ull, 0, 0 };
    t = nvg_sparse_texture_create(heap, &l3, &why);
    struct nvg_region r3 = reg(1, 0, 1, 1, 2, 1);
    uint32_t m3 = 0, s3 = 0;
    c = nvg_sparse_update(t, NVG_MTL_SPARSE_MAP, &r3, &m3, &s3, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 2 && b[0].x == 32 && b[0].z == 16 && b[0].d == 16 && b[1].y == 32, "3D tiles");
    nvg_sparse_texture_destroy(t);

    /* Malformed driver layouts are refused, not patched. */
    struct nvg_sparse_layout bad = l3; bad.gran_w = 0;
    CHECK(!nvg_sparse_texture_create(heap, &bad, &why), "zero granularity");
    bad = l3; bad.tail_size = 1000;
    CHECK(!nvg_sparse_texture_create(heap, &bad, &why), "tail not page sized");
    bad = l; bad.single_miptail = 0; bad.tail_stride = 4096;
    CHECK(!nvg_sparse_texture_create(heap, &bad, &why), "stride below tail");

    /* A tail needs a contiguous run: two free pages that are not adjacent cannot hold a 128 KiB tail. */
    struct nvg_sparse_heap *small = nvg_sparse_heap_create(4 * NVG_SPARSE_PAGE);
    struct nvg_sparse_layout lt = { 256, 256, 1, 9, 1, 128, 128, 1, 1, 2 * 65536ull, 4 * 65536ull, 0, 0 };
    struct nvg_sparse_texture *a = nvg_sparse_texture_create(small, &lt, &why);
    struct nvg_region q = reg(0, 0, 0, 2, 2, 1);
    uint32_t qm = 0, qs = 0;
    c = nvg_sparse_update(a, NVG_MTL_SPARSE_MAP, &q, &qm, &qs, 1, b, 64, &n);
    CHECK(c.verdict == NVG_OK && n == 4, "fill small heap");
    q = reg(0, 0, 0, 1, 1, 1);
    nvg_sparse_update(a, NVG_MTL_SPARSE_UNMAP, &q, &qm, &qs, 1, b, 64, &n);
    q = reg(1, 1, 0, 1, 1, 1);
    nvg_sparse_update(a, NVG_MTL_SPARSE_UNMAP, &q, &qm, &qs, 1, b, 64, &n);
    CHECK(nvg_sparse_heap_free_pages(small) == 2, "two holes");
    qm = 3;
    c = nvg_sparse_update(a, NVG_MTL_SPARSE_MAP, &q, &qm, &qs, 1, b, 64, &n);
    CHECK(c.verdict == NVG_INVALID && strstr(c.why, "contiguous") && nvg_sparse_heap_free_pages(small) == 2 && !nvg_sparse_is_mapped(a, 3, 0, 0, 0, 0),
          "fragmented tail: %s", c.why);
    nvg_sparse_texture_destroy(a);
    nvg_sparse_heap_destroy(small);
    nvg_sparse_heap_destroy(heap);
}

/* ---- GLVC state keys: every pb32 configuration (research/nvvm_graphics/pb/p17_sweep.c), as a Metal pipeline, against
 * the driver's own text of its keys (metal/caps/glvc-state-pb32.txt, tools/state_sweep.py --vectors) ---- */
enum { FS_NONE, FS_F, FS_U, FS_R, FS_D, FS_K };
enum { B_OFF, B_ALPHA, B_ADD, B_CONST, B_MAX };
struct sweep { int fs, n; const char *fmt[8]; uint32_t vkmask[8]; int blend, depth_write, stencil_write, samples, a2c, sshading; };
static const struct sweep sweeps[] = {
    /* c000 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c001 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_ALPHA, 0, 0, 0, 0, 0 },
    /* c002 */ { FS_F, 1, { "RGBA8Unorm" }, { 3 }, 0, 0, 0, 0, 0, 0 },
    /* c003 */ { FS_F, 1, { "RGBA8Unorm" }, { 8 }, 0, 0, 0, 0, 0, 0 },
    /* c004 */ { FS_F, 1, { "R8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c005 */ { FS_F, 1, { "RG16Float" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c006 */ { FS_F, 1, { "RGBA16Float" }, { 15 }, B_ADD, 0, 0, 0, 0, 0 },
    /* c007 */ { FS_F, 1, { "RGBA16Float" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c008 */ { FS_F, 1, { "RGBA32Float" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c009 */ { FS_F, 1, { "BGRA8Unorm" }, { 15 }, B_ALPHA, 0, 0, 0, 0, 0 },
    /* c010 */ { FS_F, 1, { "RGBA8Unorm_sRGB" }, { 15 }, B_ALPHA, 0, 0, 0, 0, 0 },
    /* c011 */ { FS_F, 1, { "RGB10A2Unorm" }, { 15 }, B_ALPHA, 0, 0, 0, 0, 0 },
    /* c012 */ { FS_F, 1, { "B5G6R5Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },     /* VK_FORMAT_R5G6B5_UNORM_PACK16; Metal's is Apple-GPU only */
    /* c013 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_ADD, 0, 0, 0, 0, 0 },
    /* c014 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_CONST, 0, 0, 0, 0, 0 },
    /* c015 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_MAX, 0, 0, 0, 0, 0 },
    /* c016 */ { FS_U, 1, { "R32Uint" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c017 */ { FS_U, 2, { "RGBA8Uint", "RGBA8Unorm" }, { 15, 15 }, 0, 0, 0, 0, 0, 0 },
    /* c018 */ { FS_F, 2, { "RGBA8Unorm", "RGBA16Float" }, { 15, 15 }, 0, 0, 0, 0, 0, 0 },
    /* c019 */ { FS_F, 2, { "RGBA8Unorm", "RGBA8Unorm" }, { 15, 15 }, B_ALPHA, 0, 0, 0, 0, 0 },
    /* c020 */ { FS_F, 8, { "RGBA8Unorm", "RGBA8Unorm", "RGBA8Unorm", "RGBA8Unorm", "RGBA8Unorm", "RGBA8Unorm", "RGBA8Unorm",
                            "RGBA8Unorm" }, { 15, 1, 2, 4, 8, 3, 0, 15 }, 0, 0, 0, 0, 0, 0 },
    /* c021 */ { FS_F, 2, { NULL, "RGBA8Unorm" }, { 15, 15 }, 0, 0, 0, 0, 0, 0 },
    /* c022 */ { FS_F, 4, { "R8Unorm", "RG8Unorm", "RGB10A2Unorm", "RGBA32Float" }, { 15, 15, 15, 15 }, 0, 0, 0, 0, 0, 0 },
    /* c023 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_OFF, 1, 0, 0, 0, 0 },
    /* c024 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },     /* depth test only */
    /* c025 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_OFF, 0, 1, 0, 0, 0 },
    /* c026 */ { FS_D, 1, { "RGBA8Unorm" }, { 15 }, B_OFF, 1, 0, 0, 0, 0 },
    /* c027 */ { FS_K, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c028 */ { FS_R, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },
    /* c029 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },     /* points */
    /* c030 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, 0, 0, 0, 0, 0, 0 },     /* lines */
    /* c031 */ { FS_NONE, 0, { NULL }, { 0 }, 0, 0, 0, 0, 0, 0 },            /* rasterizer discard */
    /* c032 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_OFF, 0, 0, 4, 1, 0 },
    /* c033 */ { FS_F, 1, { "RGBA8Unorm" }, { 15 }, B_OFF, 0, 0, 4, 0, 1 },
    /* c034 */ { FS_U, 1, { "RGBA8Uint" }, { 15 }, 0, 0, 0, 0, 0, 0 },       /* logic op XOR: Metal has no logic op; its fragment keys are not compared */
};
static void sweep_state(const struct sweep *w, struct nvg_render_state *rs, struct nvg_fragment_reads *rd)
{
    memset(rs, 0, sizeof *rs); memset(rd, 0, sizeof *rd);
    rs->color_count = (uint32_t)w->n; rs->samples = w->samples ? (uint32_t)w->samples : 1; rs->alpha_to_coverage = w->a2c;
    rs->per_sample = w->sshading; rs->depth_write = w->depth_write; rs->stencil_write = w->stencil_write;
    rs->rasterization = w->fs != FS_NONE;
    for (int t = 0; t < w->n; t++) {
        struct nvg_color_attachment_state *a = &rs->color[t];
        const struct nvg_format *f = w->fmt[t] ? by_name(w->fmt[t]) : NULL;
        a->pixel_format = f ? f->mtl : 0;
        uint32_t m = w->vkmask[t];      /* Vulkan R 1 G 2 B 4 A 8 to MTLColorWriteMask R 8 G 4 B 2 A 1 */
        a->write_mask = (m & 1 ? NVG_MTL_WRITE_RED : 0) | (m & 2 ? NVG_MTL_WRITE_GREEN : 0) | (m & 4 ? NVG_MTL_WRITE_BLUE : 0) |
                        (m & 8 ? NVG_MTL_WRITE_ALPHA : 0);
        a->src_rgb = a->src_alpha = NVG_MTL_BLEND_ONE; a->dst_rgb = a->dst_alpha = NVG_MTL_BLEND_ZERO;
        a->blending = w->blend != B_OFF;
        if (w->blend == B_ALPHA) { a->src_rgb = a->src_alpha = NVG_MTL_BLEND_SOURCE_ALPHA; a->dst_rgb = a->dst_alpha = NVG_MTL_BLEND_ONE_MINUS_SOURCE_ALPHA; }
        if (w->blend == B_ADD) a->dst_rgb = a->dst_alpha = NVG_MTL_BLEND_ONE;
        if (w->blend == B_CONST) { a->src_rgb = 11; a->dst_rgb = 12; }   /* BlendColor, OneMinusBlendColor */
        if (w->blend == B_MAX) a->rgb_op = a->alpha_op = 4;
    }
    /* what air2nvvm's fragment twin, cut by the output mask, reads: the components some written target uses */
    struct nvg_glvc_state fs;
    nvg_glvc_fragment_state(rs, &fs);
    uint32_t used = 0;
    for (int t = 0; t < 8; t++) used |= (fs.fragment_output_mask >> (4 * t)) & 0xf;
    if (w->fs == FS_F) for (uint32_t l = 0; l < 4; l++) { rd->in[rd->count].location = l; rd->in[rd->count++].read = used; }
    if (w->fs == FS_U) { rd->in[0].location = 0; rd->in[0].read = w->n == 1 && !strcmp(w->fmt[0], "R32Uint") ? 1 : 15; rd->count = 1; }
    if (w->fs == FS_R) { rd->in[0].location = 1; rd->in[0].read = 15; rd->in[1].location = 2; rd->in[1].read = 2; rd->count = 2; }
    if (w->fs == FS_D || w->fs == FS_K) { rd->in[0].location = 0; rd->in[0].read = 15; rd->count = 1; }
}
static void unescape(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1] == 'n') { *o++ = '\n'; s++; }
        else if (*s == '\\' && s[1] == '\\') { *o++ = '\\'; s++; }
        else *o++ = *s;
    }
    *o = 0;
}
static void test_glvc_state(const char *path)
{
    FILE *f = fopen(path, "r");
    CHECK(f != NULL, "open %s", path);
    if (!f) return;
    static char line[8192];
    int compared = 0;
    while (fgets(line, sizeof line, f)) {
        unsigned cfg, model; char sec_key[96];
        int at = 0;
        if (line[0] == '#' || sscanf(line, "c%u %u %95s %n", &cfg, &model, sec_key, &at) != 3 || !at) continue;
        char *want = line + at;
        size_t len = strlen(want);
        if (len && want[len - 1] == '\n') want[len - 1] = 0;
        if (!strcmp(want, "-")) want[0] = 0;
        else {
            /* the vector keeps the block's two-space indent: put it back (sscanf's %n skipped it) */
            want -= 2; unescape(want);
        }
        if (cfg >= sizeof sweeps / sizeof *sweeps) continue;
        if (cfg == 34 && model == 4) continue;          /* logic op: not a Metal state */
        int key = -1;
        for (int k = 0; k < NVG_GLVC_NKEYS; k++) {
            char name[96];
            snprintf(name, sizeof name, "%s.%s", nvg_glvc_key_section(k), nvg_glvc_key_name(k));
            if (!strcmp(name, sec_key)) key = k;
        }
        CHECK(key >= 0, "c%03u: unknown key %s", cfg, sec_key);
        if (key < 0) continue;
        struct nvg_render_state rs; struct nvg_fragment_reads rd; struct nvg_glvc_state st;
        sweep_state(&sweeps[cfg], &rs, &rd);
        int stage = model == 4 ? NVG_GLVC_FRAGMENT : NVG_GLVC_PRE_RASTER;
        if (stage == NVG_GLVC_FRAGMENT) nvg_glvc_fragment_state(&rs, &st); else nvg_glvc_pre_raster_state(&rs, &rd, &st);
        char got[4096];
        nvg_glvc_state_block(&st, stage, key, got, sizeof got);
        CHECK(!strcmp(got, want), "c%03u model %u %s:\n  got  [%s]\n  want [%s]", cfg, model, sec_key, got, want);
        compared++;
    }
    fclose(f);
    CHECK(compared >= 680, "only %d GLVC state keys compared", compared);
    printf("glvc state: %d keys of the pb32 configurations compared\n", compared);

    /* the measured context of the blend optimizations, and what is reported unmeasured */
    struct nvg_render_state rs; struct nvg_fragment_reads rd; struct nvg_glvc_state st;
    sweep_state(&sweeps[1], &rs, &rd);
    nvg_glvc_fragment_state(&rs, &st);
    CHECK(st.blend_mode[0] == NVG_BLENDOPT_ALPHA_ZERO && !st.unmeasured, "alpha blend RGBA8: AlphaZero");
    rs.depth_write = 1; nvg_glvc_fragment_state(&rs, &st);
    CHECK(st.blend_mode[0] == NVG_BLENDOPT_NONE && st.unmeasured, "alpha blend with depth writes: None, unmeasured");
    sweep_state(&sweeps[1], &rs, &rd); rs.color[0].write_mask = NVG_MTL_WRITE_RED | NVG_MTL_WRITE_ALPHA; nvg_glvc_fragment_state(&rs, &st);
    CHECK(st.blend_mode[0] == NVG_BLENDOPT_NONE && st.unmeasured && st.fragment_output_mask == 9, "partial write mask: None");
    sweep_state(&sweeps[9], &rs, &rd); rs.color[0].dst_rgb = rs.color[0].dst_alpha = NVG_MTL_BLEND_ONE; nvg_glvc_fragment_state(&rs, &st);
    CHECK(st.blend_mode[0] == NVG_BLENDOPT_NONE && st.unmeasured, "BGRA8 additive was not swept: None");
    sweep_state(&sweeps[0], &rs, &rd); rd.frag_coord = 3; nvg_glvc_pre_raster_state(&rs, &rd, &st);
    CHECK(st.dead_output[0] == 0xfffffff4u && !st.unmeasured, "a read of the position's x, y keeps them live (pb30)");
    rd.frag_coord = 4; nvg_glvc_pre_raster_state(&rs, &rd, &st);
    CHECK(st.dead_output[0] == 0xfffffff3u && st.unmeasured, "a read of its z: live, unmeasured");
    /* pb35 cprim: gp.frag reads gl_FragCoord.xy, gl_PrimitiveID and a flat uint at location 1 behind gmp.mesh; the
     * driver's mesh GLVC: deadOutputMask [ 4294967028, 4294967295, 4294901759, 4294967295 x5 ] */
    rd.frag_coord = 3; rd.builtins = NVG_FRAG_READS_PRIMITIVE_ID; rd.count = 1; rd.in[0].location = 1; rd.in[0].read = 1;
    nvg_glvc_pre_raster_state(&rs, &rd, &st);
    CHECK(st.dead_output[0] == 4294967028u && st.dead_output[1] == 0xffffffffu && st.dead_output[2] == 4294901759u &&
          st.dead_output[7] == 0xffffffffu && !st.unmeasured, "the primitive id and a location-1 word live (pb35 cprim)");
    char dtxt[512]; nvg_glvc_state_block(&st, NVG_GLVC_PRE_RASTER, NVG_GLVC_DEAD_OUTPUT_MASK, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  deadOutputMask:  [ 4294967028, 4294967295, 4294901759, 4294967295, 4294967295, \n"
                        "                     4294967295, 4294967295, 4294967295 ]\n"), "pb35 cprim deadOutputMask text");
    /* pb35 ctask: meshUsesTaskShader true in the mesh stage of a pipeline with an object stage only; the object stage's
     * keys as a compute stage's */
    rs.object_stage = 1; nvg_glvc_pre_raster_state(&rs, &rd, &st);
    nvg_glvc_state_block(&st, NVG_GLVC_PRE_RASTER, NVG_GLVC_MESH_USES_TASK_SHADER, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  meshUsesTaskShader: true\n"), "mesh behind an object stage: meshUsesTaskShader true");
    nvg_glvc_fragment_state(&rs, &st);
    nvg_glvc_state_block(&st, NVG_GLVC_FRAGMENT, NVG_GLVC_MESH_USES_TASK_SHADER, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  meshUsesTaskShader: false\n"), "its fragment: false");
    rs.object_stage = 0;
    nvg_glvc_object_state(&st);
    nvg_glvc_state_block(&st, NVG_GLVC_PRE_RASTER, NVG_GLVC_DEAD_OUTPUT_MASK, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  deadOutputMask:  [ 0, 0, 0, 0, 0, 0, 0, 0 ]\n"), "object stage: deadOutputMask all zero (pb35 ctask 5267)");
    nvg_glvc_state_block(&st, NVG_GLVC_PRE_RASTER, NVG_GLVC_FRAGMENT_OUTPUT_MASK, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  fragmentOutputMask: 0xFFFFFFFF\n"), "object stage: fragmentOutputMask");
    nvg_glvc_state_block(&st, NVG_GLVC_PRE_RASTER, NVG_GLVC_MESH_USES_TASK_SHADER, dtxt, sizeof dtxt);
    CHECK(!strcmp(dtxt, "  meshUsesTaskShader: false\n"), "object stage: meshUsesTaskShader false");
    rd.builtins = 1; nvg_glvc_pre_raster_state(&rs, &rd, &st);
    CHECK(st.unmeasured, "front facing: unmeasured");
    rd.count = 0; rd.builtins = 0;
    CHECK(nvg_color_components(by_name("RG11B10Float")->mtl) == 7 && nvg_color_components(by_name("BGR10A2Unorm")->mtl) == 15 &&
          nvg_color_components(by_name("A8Unorm")->mtl) == 8 && nvg_color_components(by_name("BC1_RGBA")->mtl) == 0 &&
          nvg_color_components(by_name("Depth32Float")->mtl) == 0 && nvg_color_components(by_name("BGR10_XR")->mtl) == 7,
          "color components from the format name");
}

/* the YAML text of a GLVC made from a device template (tools/dp_template.py derive), as a GLVC with a 4-byte bitcode */
static uint8_t *template_glvc(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char y[65536];
    size_t yn = fread(y, 1, sizeof y - 1, f);
    fclose(f);
    y[yn] = 0;
    const char *body = y[0] == '#' ? strchr(y, '\n') + 1 : y;
    size_t bn = strlen(body);
    uint8_t *g = malloc(24 + bn + 1 + 4);
    if (!g) return NULL;
    uint32_t h[6] = { 4, 0, 0, 4, 3, 0 };
    for (int i = 0; i < 6; i++) for (int b = 0; b < 4; b++) g[4 * i + b] = (uint8_t)(h[i] >> (8 * b));
    memcpy(g + 24, body, bn);
    g[24 + bn] = 0;
    memcpy(g + 25 + bn, "BC\xc0\xde", 4);
    *n = 29 + bn;
    return g;
}
/* the YAML without the text of the given blocks (each a substring of it) */
static void strip_blocks(char *y, const char *blocks[], int nb)
{
    for (int i = 0; i < nb; i++) {
        if (!blocks[i][0]) continue;
        char *at = strstr(y, blocks[i]);
        if (at) memmove(at, at + strlen(blocks[i]), strlen(at + strlen(blocks[i])) + 1);
    }
}
static void test_glvc_splice(const char *tdir)
{
    char p0[512], p4[512];
    snprintf(p0, sizeof p0, "%s/model-0.yaml", tdir);
    snprintf(p4, sizeof p4, "%s/model-4.yaml", tdir);
    size_t n0, n4;
    uint8_t *g0 = template_glvc(p0, &n0), *g4 = template_glvc(p4, &n4);
    CHECK(g0 && g4, "device templates in %s", tdir);
    if (!g0 || !g4) { free(g0); free(g4); return; }
    int done = 0;
    for (unsigned c = 0; c < sizeof sweeps / sizeof *sweeps; c++)
        for (int stage = 0; stage < 2; stage++) {
            if (c == 34 || (c == 31 && stage == NVG_GLVC_FRAGMENT)) continue;
            struct nvg_render_state rs; struct nvg_fragment_reads rd; struct nvg_glvc_state st;
            sweep_state(&sweeps[c], &rs, &rd);
            if (stage == NVG_GLVC_FRAGMENT) nvg_glvc_fragment_state(&rs, &st); else nvg_glvc_pre_raster_state(&rs, &rd, &st);
            const uint8_t *g = stage == NVG_GLVC_FRAGMENT ? g4 : g0;
            size_t gn = stage == NVG_GLVC_FRAGMENT ? n4 : n0;
            static uint8_t out[70000];
            size_t on = nvg_glvc_with_state(g, gn, &st, stage, out, sizeof out);
            CHECK(on && on <= sizeof out, "c%03u stage %d: spliced", c, stage);
            if (!on || on > sizeof out) continue;
            struct nvg_glvc_view v;
            CHECK(!nvg_glvc_view(out, on, &v) && v.bc_len == 4 && !memcmp(out + on - 4, "BC\xc0\xde", 4) && !memcmp(out, g, 24),
                  "c%03u stage %d: container kept", c, stage);
            /* every key's text is in the result, and the result less those texts is the template less its own */
            static char blk[NVG_GLVC_NKEYS][2048], tblk[NVG_GLVC_NKEYS][2048], ya[70000], yb[70000];
            const char *bp[NVG_GLVC_NKEYS], *tp[NVG_GLVC_NKEYS];
            struct nvg_glvc_state ts;
            memset(&ts, 0, sizeof ts);
            memcpy(ya, out + 24, v.yaml_end - 24); ya[v.yaml_end - 24] = 0;
            memcpy(yb, g + 24, gn - 29); yb[gn - 29] = 0;
            for (int k = 0; k < NVG_GLVC_NKEYS; k++) {
                nvg_glvc_state_block(&st, stage, k, blk[k], sizeof blk[k]);
                bp[k] = blk[k];
                CHECK(!blk[k][0] || strstr(ya, blk[k]), "c%03u stage %d: %s in the result", c, stage, nvg_glvc_key_name(k));
                /* the template's own text of the key: its line through the next top-level key */
                tblk[k][0] = 0; tp[k] = tblk[k];
                char pat[96];
                snprintf(pat, sizeof pat, "\n  %s:", nvg_glvc_key_name(k));
                const char *t = strstr(yb, pat);
                if (t) {
                    const char *e = t + 1;
                    do { e = strchr(e, '\n'); if (e) e++; } while (e && e[0] == ' ' && e[1] == ' ' && e[2] == ' ');
                    size_t l = e ? (size_t)(e - t - 1) : strlen(t + 1);
                    if (l < sizeof tblk[k]) { memcpy(tblk[k], t + 1, l); tblk[k][l] = 0; }
                }
            }
            strip_blocks(ya, bp, NVG_GLVC_NKEYS);
            strip_blocks(yb, tp, NVG_GLVC_NKEYS);
            CHECK(!strcmp(ya, yb), "c%03u stage %d: only the state keys changed", c, stage);
            done++;
        }
    printf("glvc splice: %d GLVCs from the device templates with pb32 states\n", done);
    /* a GLVC without a key the stage has is refused */
    struct nvg_glvc_state st; memset(&st, 0, sizeof st);
    uint8_t tmp[70000];
    CHECK(nvg_glvc_with_state(g0, n0, &st, NVG_GLVC_FRAGMENT, tmp, sizeof tmp) == 0, "vertex template as fragment: no blendOptParams, refused");
    free(g0); free(g4);
}

int main(int argc, char **argv)
{
    test_formats();
    test_rules();
    test_sparse_vectors(argc > 1 ? argv[1] : "metal/caps/sparse-formats-620.70.06.txt");
    test_tail_vectors();
    test_convert();
    test_update();
    test_layers_and_3d();
    test_glvc_state(argc > 2 ? argv[2] : "metal/caps/glvc-state-pb32.txt");
    test_glvc_splice(argc > 3 ? argv[3] : "research/nvvm_graphics/interpose/dp-templates");
    printf("%s %d checks, %d failed\n", fails ? "NVG_CORE_TEST FAIL" : "NVG_CORE_TEST PASS", checks, fails);
    return fails != 0;
}
