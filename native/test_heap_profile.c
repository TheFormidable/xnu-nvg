/* SPDX-License-Identifier: Apache-2.0 */
/* Host test of rm_heap_profile.h: which allocation profiles the native layer admits. */
#include <stdio.h>
#include <string.h>
#include "rm_heap_profile.h"

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct nvg_heap_alloc mk(uint32_t flags, uint32_t attr, uint32_t attr2, uint64_t size, uint64_t align)
{
    struct nvg_heap_alloc a;
    memset(&a, 0, sizeof a);
    a.owner = 0x474c0000u; a.memory = 0x1234; a.flags = flags; a.attr = attr; a.attr2 = attr2; a.size = size; a.alignment = align;
    a.range_end = UINT64_MAX;
    return a;
}

int main(void)
{
    /* already admitted before: device-local 64 KiB BIG pages and the sysmem retry */
    struct nvg_heap_alloc a = mk(0xc10du, 0x1000000u, 4, 0x100000, 65536);
    CHECK(heap_extra_profile(&a) == 1);
    a = mk(0xc10du, 0xaa000000u, 4, 0x1100000, 65536);
    CHECK(heap_extra_profile(&a) == 1);
    /* the pageable profile the driver asked for with VK_EXT_pageable_device_local_memory on (K1 24H241, 0x870000) */
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536);
    CHECK(icd_heap_profile(&a) == 1 && heap_extra_profile(&a) == 1);
    a.attr = 0xab000000u;
    CHECK(icd_heap_profile(&a) == 1);                      /* noncontiguous twin */
    /* Zink's host-visible VIDMEM slab (GL1b): mappable, so without MAP_NOT_REQUIRED */
    a = mk(0x410du, 0x1000000u, 4, 0x200000, 65536);
    CHECK(icd_heap_profile(&a) == 1);
    /* NVIDIA's GL image allocation (GL-E1, 64x64): the two observed owner tags, exact fields only */
    a = mk(0xc000u, 0x22004u, 4, 0x4000, 0); a.owner = 0x474c0463u; a.range_end = 0; a.width = a.height = 64;
    CHECK(gl_image_profile(&a) == 1 && heap_extra_profile(&a) == 1 && icd_heap_profile(&a) == 0);
    a.owner = 0x474c0000u;                                 /* the FBO renderbuffer's tag, same fields */
    CHECK(gl_image_profile(&a) == 1 && heap_extra_profile(&a) == 1 && icd_heap_profile(&a) == 0);
    a.owner = 0x474c0001u;                                 /* no other tag */
    CHECK(gl_image_profile(&a) == 0 && heap_extra_profile(&a) == 0);
    a.owner = 0x474c0463u; a.flags = 0x4000u;              /* mappable form: not observed */
    CHECK(heap_extra_profile(&a) == 0);
    a.flags = 0xc000u; a.attr = 0x22005u;
    CHECK(heap_extra_profile(&a) == 0);
    /* NVIDIA's GL depth/stencil renderbuffer (E4b-1, 256x256 D24S8): type 1, the two observed attr words only */
    {
        struct nvg_heap_alloc d = mk(0xc000u, 0x222004u, 4, 0x50000, 0);
        d.owner = 0x474c0000u; d.range_end = 0; d.type = 1; d.width = d.height = 256;
        CHECK(gl_depth_profile(&d) == 1 && heap_extra_profile(&d) == 1 && gl_image_profile(&d) == 0);
        d.attr = 0x2222004u;
        CHECK(gl_depth_profile(&d) == 1 && heap_extra_profile(&d) == 1);
        d.attr = 0x2222005u;
        CHECK(gl_depth_profile(&d) == 0 && heap_extra_profile(&d) == 0);
        d.attr = 0x222004u; d.owner = 0x474c0463u;          /* only the ICD tag was observed */
        CHECK(gl_depth_profile(&d) == 0);
        d.owner = 0x474c0000u; d.type = 2;
        CHECK(gl_depth_profile(&d) == 0);
        d.type = 1; d.width = 0;                            /* eglcore names the extent */
        CHECK(gl_depth_profile(&d) == 0);
        d.width = 256; d.flags = 0x4000u;
        CHECK(gl_depth_profile(&d) == 0);
    }
    /* NVIDIA's GL in Chess.app (K1 12-dic): flags 0xc00d, no extent, the two observed type/attr pairs only */
    {
        struct nvg_heap_alloc g = mk(0xc00du, 0x22004u, 4, 0x200000, 0);
        g.owner = 0x474c0000u; g.range_end = UINT64_MAX; g.type = 2;
        CHECK(gl_app_profile(&g) == 1 && heap_extra_profile(&g) == 1);
        g.size = 0x15c00;
        CHECK(gl_app_profile(&g) == 1);
        g.type = 1; g.attr = 0xa2004u; g.size = 0x4a6000;
        CHECK(gl_app_profile(&g) == 1 && heap_extra_profile(&g) == 1);
        g.attr = 0x22004u;                                  /* DEPTH with the texture attrs: not observed */
        CHECK(gl_app_profile(&g) == 0);
        g.type = 2; g.attr = 0xa2004u;                      /* TEXTURE with the depth attrs: not observed */
        CHECK(gl_app_profile(&g) == 0);
        g.attr = 0x22004u; g.width = g.height = 64;         /* no extent was named */
        CHECK(gl_app_profile(&g) == 0);
        g.width = g.height = 0; g.owner = 0x474c0463u;
        CHECK(gl_app_profile(&g) == 0);
        g.owner = 0x474c0000u; g.flags = 0x400du;
        CHECK(gl_app_profile(&g) == 0);
        g.flags = 0xc00du; g.alignment = 4096;
        CHECK(gl_app_profile(&g) == 0);
        g.alignment = 0; g.type = 0;
        CHECK(gl_app_profile(&g) == 0);
        g.type = 2; g.attr = 0xa2022004u; g.size = 0x155c00;   /* compatibility profile textures */
        CHECK(gl_app_profile(&g) == 1 && heap_extra_profile(&g) == 1);
        g.type = 1;
        CHECK(gl_app_profile(&g) == 0);
        /* the format sweep (L/A/I, LA, RGB, big RGB) and their retries */
        static const uint32_t tex[] = { 0x20001u, 0xa2020001u, 0x20002u, 0xa2020002u, 0x20004u, 0xa2020004u, 0x8022004u, 0xaa022004u };
        g.type = 2; g.size = 0x6400;
        for (unsigned i = 0; i < sizeof tex / sizeof tex[0]; i++) {
            g.attr = tex[i];
            CHECK(gl_app_profile(&g) == 1 && heap_extra_profile(&g) == 1);
        }
        g.attr = 0x20008u;
        CHECK(gl_app_profile(&g) == 0);
        g.attr = 0x20001u; g.type = 1;
        CHECK(gl_app_profile(&g) == 0);
    }
    /* and the VA it reserves for them (kind 2), exact fields only */
    {
        struct nvg_heap_alloc v = mk(0xa0000u, 0x11021004u, 6, 0x160000, 0);
        v.memory = 0; v.range_begin = 0x4000000u; v.range_end = UINT64_C(0xdfffffffff);
        CHECK(gl_tex_va_profile(&v) == 1 && heap_extra_profile(&v) == 2);
        v.attr = 0x11821004u; v.attr2 = 0x100006u; v.size = 0x200000;
        CHECK(gl_tex_va_profile(&v) == 1 && heap_extra_profile(&v) == 2);
        v.size = 0x160000;                                       /* huge-page form: whole 2 MiB only */
        CHECK(gl_tex_va_profile(&v) == 0);
        v.size = 0x200000; v.attr2 = 6;
        CHECK(gl_tex_va_profile(&v) == 0);
        v.attr = 0x11021004u; v.size = 0x15c00;                   /* whole 64 KiB pages */
        CHECK(gl_tex_va_profile(&v) == 0);
        v.size = 0x10000; v.range_end = UINT64_MAX;
        CHECK(gl_tex_va_profile(&v) == 0);
        v.range_end = UINT64_C(0xdfffffffff); v.memory = 0x55;
        CHECK(gl_tex_va_profile(&v) == 0);
        v.memory = 0; v.alignment = 65536;
        CHECK(gl_tex_va_profile(&v) == 0);
        v.alignment = 0;
        static const struct { uint32_t attr, attr2; uint64_t size; int ok; } fv[] = {
            { 0x11820001u, 0x100005u, 0x600000, 1 }, { 0x11020001u, 5, 0x60000, 1 }, { 0x11820002u, 0x100005u, 0x200000, 1 },
            { 0x11020002u, 5, 0xb0000, 1 }, { 0x11820004u, 0x100005u, 0x200000, 1 }, { 0x11020004u, 5, 0x10000, 1 },
            { 0x9821004u, 0x100006u, 0x1600000, 1 }, { 0x11820001u, 0x100005u, 0x110000, 0 }, { 0x11020001u, 6, 0x10000, 0 },
            { 0xaa820001u, 5, 0x100000, 0 }, { 0x9821004u, 0x100005u, 0x1600000, 0 },
        };
        for (unsigned i = 0; i < sizeof fv / sizeof fv[0]; i++) {
            v.attr = fv[i].attr; v.attr2 = fv[i].attr2; v.size = fv[i].size;
            CHECK(gl_tex_va_profile(&v) == fv[i].ok);
        }
    }
    a.attr = 0x22004u; a.type = 1;
    CHECK(heap_extra_profile(&a) == 0);
    a.type = 0; a.alignment = 4096;
    CHECK(heap_extra_profile(&a) == 0);
    /* and the GL tag opens none of the ICD's families */
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536); a.owner = 0x474c0463u;
    CHECK(heap_extra_profile(&a) == 0);
    /* the VA GL reserves for memory it imports (GL-E2): a virtual profile (kind 2), exact fields only */
    a = mk(0xa0000u, 0x1022004u, 4, 0x4000, 0); a.memory = 0;
    CHECK(heap_extra_profile(&a) == 2);
    a.attr = 0x22004u;                                     /* default page size: only when the page-size query failed */
    CHECK(heap_extra_profile(&a) == 0);
    a.attr = 0x1022004u; a.attr2 = 5;
    CHECK(heap_extra_profile(&a) == 0);
    a.attr2 = 4; a.type = 1;
    CHECK(heap_extra_profile(&a) == 0);
    a.type = 0; a.memory = 7;
    CHECK(heap_extra_profile(&a) == 0);
    /* GL's sparse VA for a texture over imported memory: kind 3, exact fields only */
    a = mk(0x408c100u, 0x1022004u, 4, 0x10000, 65536); a.owner = 0x474c0000u; a.memory = 0x21; a.range_end = 0;
    CHECK(heap_extra_profile(&a) == 3);
    a.owner = 0x474c0463u;
    CHECK(heap_extra_profile(&a) == 0);
    a.owner = 0x474c0000u; a.size = 0x4000;
    CHECK(heap_extra_profile(&a) == 0);
    a.size = 0x10000; a.range_end = UINT64_MAX;
    CHECK(heap_extra_profile(&a) == 0);
    /* GL's sparse VA for a buffer over imported memory: kind 3, with exactly its range */
    a = mk(0x40ac10du, 0x1002000u, 4, 0x10000, 65536); a.owner = 0x474c0000u; a.memory = 0x21;
    a.range_begin = 0x4000000u; a.range_end = UINT64_C(0xdfffffffff);
    CHECK(heap_extra_profile(&a) == 3);
    a.range_end = UINT64_MAX;
    CHECK(heap_extra_profile(&a) == 0);
    a.range_end = UINT64_C(0xdfffffffff); a.attr = 0x1002001u;
    CHECK(heap_extra_profile(&a) == 0);
    /* what it must still refuse */
    a = mk(0xc10du, 0xa3000000u, 4, 0x870001, 65536);      /* not whole 64 KiB pages */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 4096);       /* alignment */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 5, 0x870000, 65536);      /* attr2 */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536); a.owner = 0x1;   /* not the registry's client */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536); a.memory = 0;    /* no provided name */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 4, NVG_WORKER_HEAP_MAX, 65536);       /* over the ceiling */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3800000u, 4, 0x870000, 65536);      /* a neighbour not seen */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xb3000000u, 4, 0x870000, 65536);      /* other coherency */
    CHECK(icd_heap_profile(&a) == 0);
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536); a.range_begin = 1;
    CHECK(icd_heap_profile(&a) == 0);
    printf("test_heap_profile: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
