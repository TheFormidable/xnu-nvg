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
