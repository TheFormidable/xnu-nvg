/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of rm_heap_profile.h: which allocation profiles the native layer admits. */
#include <stdio.h>
#include <string.h>
#include "../rm_heap_profile.h"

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
    /* NVIDIA's GL memory, general rules: every combination seen on K1 (probes, Chess, the format sweep) is admitted */
    {
        static const struct { uint32_t owner, type, flags, attr; uint32_t w; } seen[] = {
            { 0x474c0463u, 0, 0xc000u, 0x22004u, 64 }, { 0x474c0000u, 0, 0xc000u, 0x22004u, 64 },
            { 0x474c0000u, 1, 0xc000u, 0x222004u, 256 }, { 0x474c0000u, 1, 0xc000u, 0x2222004u, 256 },
            { 0x474c0000u, 1, 0xc00du, 0xa2004u, 0 }, { 0x474c0000u, 2, 0xc00du, 0x22004u, 0 },
            { 0x474c0000u, 2, 0xc00du, 0xa2022004u, 0 }, { 0x474c0000u, 2, 0xc00du, 0x20001u, 0 },
            { 0x474c0000u, 2, 0xc00du, 0xa2020001u, 0 }, { 0x474c0000u, 2, 0xc00du, 0x20002u, 0 },
            { 0x474c0000u, 2, 0xc00du, 0xa2020002u, 0 }, { 0x474c0000u, 2, 0xc00du, 0x20004u, 0 },
            { 0x474c0000u, 2, 0xc00du, 0xa2020004u, 0 }, { 0x474c0000u, 2, 0xc00du, 0x8022004u, 0 },
            { 0x474c0000u, 2, 0xc00du, 0xaa022004u, 0 },
        };
        for (unsigned i = 0; i < sizeof seen / sizeof seen[0]; i++) {
            struct nvg_heap_alloc g = mk(seen[i].flags, seen[i].attr, 4, 0x15c00, 0);
            g.owner = seen[i].owner; g.type = seen[i].type; g.width = g.height = seen[i].w;
            g.range_end = i & 1 ? 0 : UINT64_MAX;
            CHECK(gl_phys_profile(&g) == 1 && heap_extra_profile(&g) == 1);
        }
        /* and what the same rules admit for other apps: 64/128-bit float, MSAA, pitch, cached sysmem, prefer-ZBC */
        static const uint32_t more[] = { 0x22005u, 0x22006u, 0x22024u, 0x22064u, 0x2004u, 0x22a2022004u & 0xffffffffu,
                                         0x3a022004u, 0x1822004u, 0x41022004u & 0x1fffffffu };
        for (unsigned i = 0; i < sizeof more / sizeof more[0]; i++) {
            struct nvg_heap_alloc g = mk(0xc00du, more[i], 6, 0x10000, 0);
            g.type = 2;
            CHECK(gl_phys_profile(&g) == 1);
        }
        /* what they still refuse */
        struct nvg_heap_alloc g = mk(0xc00du, 0x22004u, 4, 0x10000, 0); g.type = 2;
        CHECK(gl_phys_profile(&g) == 1);
        g.owner = 0x474c0001u;                              /* no other tag */
        CHECK(gl_phys_profile(&g) == 0 && heap_extra_profile(&g) == 0);
        g.owner = 0x474c0000u; g.flags = 0x400du;           /* CPU-mappable form */
        CHECK(gl_phys_profile(&g) == 0);
        g.flags = 0x4000u;
        CHECK(gl_phys_profile(&g) == 0);
        g.flags = 0xc00du; g.alignment = 4096;
        CHECK(gl_phys_profile(&g) == 0);
        g.alignment = 0; g.type = 3;
        CHECK(gl_phys_profile(&g) == 0);
        g.type = 2; g.memory = 0;
        CHECK(gl_phys_profile(&g) == 0);
        g.memory = 0x1234; g.range_begin = 0x1000;
        CHECK(gl_phys_profile(&g) == 0);
        g.range_begin = 0; g.range_end = 0xdfffffffffu;
        CHECK(gl_phys_profile(&g) == 0);
        g.range_end = UINT64_MAX; g.width = 64; g.height = 0;   /* half an extent */
        CHECK(gl_phys_profile(&g) == 0);
        g.height = 65536; g.width = 65536;
        CHECK(gl_phys_profile(&g) == 0);
        g.width = g.height = 0; g.size = NVG_WORKER_HEAP_MAX;
        CHECK(gl_phys_profile(&g) == 0);
        g.size = 0x10000;
        static const uint32_t bad_attr[] = { 0x22000u, 0x22007u, 0x2200cu, 0x22094u, 0x22c04u, 0x26004u, 0x32004u,
                                             0x6022004u, 0x62022004u, 0x82022004u, 0x22104u };
        for (unsigned i = 0; i < sizeof bad_attr / sizeof bad_attr[0]; i++) {
            g.attr = bad_attr[i];
            CHECK(gl_phys_profile(&g) == 0);
        }
        g.attr = 0x22004u;
        static const uint32_t bad_attr2[] = { 3u, 0xcu, 0x10u, 0x40u, 0x400u, 0x200000u, 0x1000000u, 0x80000000u };
        for (unsigned i = 0; i < sizeof bad_attr2 / sizeof bad_attr2[0]; i++) {
            g.attr2 = bad_attr2[i];
            CHECK(gl_phys_profile(&g) == 0);
        }
    }
    /* the VA it reserves (kind 2): every form seen, then the rules' limits */
    {
        static const struct { uint32_t attr, attr2; uint64_t size, begin, end; } seen[] = {
            { 0x1022004u, 4, 0x4000, 0, 0 },
            { 0x11021004u, 6, 0x160000, 0x4000000u, 0xdfffffffffu }, { 0x11821004u, 0x100006u, 0x200000, 0x4000000u, 0xdfffffffffu },
            { 0x11820001u, 0x100005u, 0x600000, 0x4000000u, 0xdfffffffffu }, { 0x11020001u, 5, 0x60000, 0x4000000u, 0xdfffffffffu },
            { 0x11820002u, 0x100005u, 0x200000, 0x4000000u, 0xdfffffffffu }, { 0x11020002u, 5, 0xb0000, 0x4000000u, 0xdfffffffffu },
            { 0x11820004u, 0x100005u, 0x200000, 0x4000000u, 0xdfffffffffu }, { 0x11020004u, 5, 0x10000, 0x4000000u, 0xdfffffffffu },
            { 0x9821004u, 0x100006u, 0x1600000, 0x4000000u, 0xdfffffffffu },
        };
        for (unsigned i = 0; i < sizeof seen / sizeof seen[0]; i++) {
            struct nvg_heap_alloc v = mk(0xa0000u, seen[i].attr, seen[i].attr2, seen[i].size, 0);
            v.memory = 0; v.range_begin = seen[i].begin; v.range_end = seen[i].end;
            CHECK(gl_va_profile(&v) == 1 && heap_extra_profile(&v) == 2);
        }
        struct nvg_heap_alloc v = mk(0xa0000u, 0x11821004u, 0x100006u, 0x160000, 0); v.memory = 0;
        CHECK(gl_va_profile(&v) == 0);                       /* 2 MiB huge pages: whole 2 MiB only */
        v.size = 0x200000; v.attr = 0x11021004u;             /* and only with PAGE_SIZE HUGE */
        CHECK(gl_va_profile(&v) == 0);
        v.attr2 = 6; v.size = 0x15c00;                       /* whole 4 KiB pages */
        CHECK(gl_va_profile(&v) == 0);
        v.size = 0x10000; v.memory = 0x55;
        CHECK(gl_va_profile(&v) == 0);
        v.memory = 0; v.alignment = 65536;
        CHECK(gl_va_profile(&v) == 0);
        v.alignment = 0; v.type = 1;
        CHECK(gl_va_profile(&v) == 0);
        v.type = 0; v.attr2 = 0x200006u;                     /* 512 MiB pages */
        CHECK(gl_va_profile(&v) == 0);
        v.attr2 = 6; v.flags = 0xa0100u;
        CHECK(gl_va_profile(&v) == 0);
    }
    /* R8: an owned physical allocation with a provided handle goes to RM whatever the owner tag (RM decides) */
    a = mk(0xc10du, 0xa3000000u, 4, 0x870000, 65536); a.owner = 0x474c0463u;
    CHECK(heap_extra_profile(&a) == 1);
    a.flags |= 0x80000u;                                     /* but never a VIRTUAL one by this rule */
    CHECK(generic_phys_heap_profile(&a) == 0);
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
    CHECK(heap_extra_profile(&a) == 3);   /* alloc_extra_heap checks the range against the VASPACE */
    a.range_end = UINT64_C(0xdfffffffff); a.attr = 0x1002001u;
    CHECK(heap_extra_profile(&a) == 3);   /* RM checks attr */
    a.type = 3;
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
    /* B5 (K1 16-dic rebuild_core_probe): the VA of exportable noncontiguous device-local memory, COMPR = REQUIRED */
    a = mk(0xa0100u, 0x9001000u, 6, 0x4000000, 65536); a.memory = 0; a.range_begin = 0xe000000000ull; a.range_end = 0xffffffffffull;
    CHECK(heap_extra_profile(&a) == 2);
    a.offset = 0xe004000000ull; a.flags = 0xa0110u;          /* and at its captured address */
    CHECK(heap_fixed_va_profile(&a) == 1);
    a = mk(0xa0100u, 0x9001000u, 6, 0x4000000, 512); a.memory = 0;   /* only 64 KiB pages */
    CHECK(heap_extra_profile(&a) == 0);
    /* B5: the import VA at its captured address (FIXED_ADDRESS_ALLOCATE), K1 15-dic recover_probe */
    a = mk(0xa0110u, 0x1002000u, 4, 0x100000, 65536); a.memory = 0; a.offset = 0xe000100000ull;
    a.range_begin = 0xe000000000ull; a.range_end = 0xffffffffffull;
    CHECK(heap_extra_profile(&a) == 0 && heap_fixed_va_profile(&a) == 1);
    a.offset = 0;                                           /* no address named */
    CHECK(heap_fixed_va_profile(&a) == 0);
    a = mk(0xa0110u, 0x1002000u, 5, 0x100000, 65536); a.memory = 0x21; a.offset = 0xe000100000ull;   /* not a VA profile without the flag (a provided handle) */
    CHECK(heap_fixed_va_profile(&a) == 0);
    a = mk(0xc11du, 0xa3000000u, 4, 0x870000, 65536); a.offset = 0xe000100000ull;   /* physical memory never at a fixed address */
    CHECK(heap_fixed_va_profile(&a) == 0);
    a = mk(0xa0010u, 0xa2800000u, 4, 0x100000, 0); a.memory = 0; a.offset = 0xe000000000ull;   /* the imported host-visible VA, fixed */
    a.range_begin = 0xe000000000ull; a.range_end = 0xffffffffffull;
    CHECK(heap_fixed_va_profile(&a) == 1);
    /* G5b (Minecraft 26.4.1): the depth target's VA, VIDMEM huge compressed Z, then its sysmem retry; both type DEPTH */
    a = mk(0xa0000u, 0x11961004u, 0x100006u, 0xa00000, 0); a.memory = 0; a.type = 1;
    CHECK(heap_extra_profile(&a) == 2);
    a = mk(0xa0000u, 0xaa960004u, 5, 0x870000, 0); a.memory = 0; a.type = 1;
    CHECK(heap_extra_profile(&a) == 2);
    a.size = 0x870800;   /* partial pages */
    CHECK(heap_extra_profile(&a) == 0);
    /* R12: the VA of the pager's device-local memory (No Man's Sky, final13): RM decides; never with a handle, a type,
     * SPARSE, a bad alignment or partial pages */
    a = mk(0xa0100u, 0xab000000u, 5, 0x4000000, 65536); a.memory = 0;
    CHECK(heap_extra_profile(&a) == 2);
    a.flags = 0xa0000u; a.alignment = 0;
    CHECK(heap_extra_profile(&a) == 2);
    a.memory = 0x21;
    CHECK(generic_va_profile(&a) == 0);
    a.memory = 0; a.type = 3;   /* VIDEO: not an image type */
    CHECK(generic_va_profile(&a) == 0);
    a.type = 2;                 /* TEXTURE: an image's VA (G5b) */
    CHECK(generic_va_profile(&a) == 1);
    a.width = 854; a.height = 480;   /* a VA has no extent */
    CHECK(generic_va_profile(&a) == 0);
    a.width = a.height = 0; a.type = 0; a.flags = 0x40a0100u; a.alignment = 65536;
    CHECK(generic_va_profile(&a) == 0);
    a.flags = 0xa0100u; a.alignment = 3 << 16;
    CHECK(generic_va_profile(&a) == 0);
    a.alignment = 65536; a.size = 0x4000800;
    CHECK(generic_va_profile(&a) == 0);
    a.size = 0x4000000; a.attr2 = 0x100005u;                 /* 2 MiB pages need PAGE_SIZE HUGE */
    CHECK(generic_va_profile(&a) == 0);
    /* NVGGL's 1080p present surface: the imported NVGA plane's VA, huge pages, partial 2 MiB (RM rounds it up) */
    a = mk(0xa0000u, 0x1822004u, 0x100004u, 0x7e9000, 0); a.memory = 0;
    CHECK(heap_extra_profile(&a) == 2);
    a.attr = 0x1022004u;                                       /* 2 MiB pages without PAGE_SIZE HUGE */
    CHECK(generic_va_profile(&a) == 0);
    a.attr = 0x1822004u; a.size = 0x7e9800;                    /* partial 4 KiB pages */
    CHECK(generic_va_profile(&a) == 0);
    printf("test_heap_profile: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
