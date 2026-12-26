/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of rm/nvga_vamap.c (NVGA P5) against a recording double of the RM ops (test only: the kext talks to
 * NVGRM's real rm_kernel_rmapi_op). The double keeps NV50_MEMORY_VIRTUAL reservations with the address they were given
 * and the DMA mappings in them, and answers a fixed-offset map as dma.c does (the address is absolute and must fall
 * inside the reservation). Faults are injected per test: a reservation refused or put elsewhere, a map refused or
 * answered at another address.
 */
#include <stdio.h>
#include <string.h>
#include "nvga_rm_int.h"
#include "class/cl50a0.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

#define KCLIENT 0xc1d00042u
#define KDEVICE 0xc1d00043u
#define MEM_A   0x4e47a001u
#define MEM_B   0x4e47a002u

struct win { uint32_t h, live; uint64_t base, size; NV_MEMORY_ALLOCATION_PARAMS p; };
struct map { uint32_t live, h_dma, h_mem, flags; uint64_t va, bytes; };
static struct {
    struct win w[8]; unsigned nw;
    struct map m[16];
    unsigned allocs, frees, maps, unmaps;
    uint32_t fail_alloc, fail_map;          /* inject: the RM's status */
    uint64_t alloc_shift, map_shift;        /* inject: the RM answers this much further */
} R;

static struct win *win(uint32_t h)
{
    for (unsigned i = 0; i < R.nw; i++) if (R.w[i].live && R.w[i].h == h) return &R.w[i];
    return 0;
}
static unsigned live_maps(void) { unsigned n = 0; for (unsigned i = 0; i < 16; i++) n += R.m[i].live; return n; }
static unsigned live_windows(void) { unsigned n = 0; for (unsigned i = 0; i < R.nw; i++) n += R.w[i].live; return n; }

static void rm_op(nvidia_modeset_stack_ptr sp, void *cmd)
{
    (void) sp;
    nvidia_kernel_rmapi_ops_t *o = cmd;
    switch (o->op) {
    case NV04_ALLOC: {
        NVOS64_PARAMETERS *a = &o->params.alloc;
        R.allocs++;
        if (a->hRoot != KCLIENT || a->hObjectParent != KDEVICE || a->hClass != NV50_MEMORY_VIRTUAL) {
            a->status = NV_ERR_INVALID_ARGUMENT; return;
        }
        NV_MEMORY_ALLOCATION_PARAMS *p = NvP64_VALUE(a->pAllocParms);
        if (R.fail_alloc) { a->status = R.fail_alloc; return; }
        if (!(p->flags & NVOS32_ALLOC_FLAGS_VIRTUAL) || !(p->flags & NVOS32_ALLOC_FLAGS_FIXED_ADDRESS_ALLOCATE) ||
            p->hVASpace != 0 || p->type != NVOS32_TYPE_DMA) { a->status = NV_ERR_INVALID_ARGUMENT; return; }
        for (unsigned i = 0; i < R.nw; i++)
            if (R.w[i].live && p->offset < R.w[i].base + R.w[i].size && R.w[i].base < p->offset + p->size) {
                a->status = NV_ERR_NO_MEMORY; return;   /* overlapping a live reservation */
            }
        struct win *w = &R.w[R.nw++];
        memset(w, 0, sizeof *w);
        w->h = a->hObjectNew; w->live = 1; w->p = *p;
        p->offset += R.alloc_shift;
        w->base = p->offset; w->size = p->size;
        a->status = NV_OK; return;
    }
    case NV01_FREE: {
        R.frees++;
        struct win *w = win(o->params.free.hObjectOld);
        if (!w) { o->params.free.status = NV_ERR_INVALID_OBJECT_HANDLE; return; }
        for (unsigned i = 0; i < 16; i++) if (R.m[i].live && R.m[i].h_dma == w->h) R.m[i].live = 0;
        w->live = 0;
        o->params.free.status = NV_OK; return;
    }
    case NV04_MAP_MEMORY_DMA: {
        NVOS46_PARAMETERS *p = &o->params.mapMemoryDma;
        R.maps++;
        struct win *w = win(p->hDma);
        if (p->hClient != KCLIENT || p->hDevice != KDEVICE || !w) { p->status = NV_ERR_INVALID_OBJECT_HANDLE; return; }
        if (R.fail_map) { p->status = R.fail_map; return; }
        if (!FLD_TEST_DRF(OS46, _FLAGS, _DMA_OFFSET_FIXED, _TRUE, p->flags) ||
            !FLD_TEST_DRF(OS46, _FLAGS, _PAGE_SIZE, _4KB, p->flags) ||
            !FLD_TEST_DRF(OS46, _FLAGS, _ACCESS, _READ_WRITE, p->flags)) { p->status = NV_ERR_INVALID_FLAGS; return; }
        uint64_t va = p->dmaOffset + R.map_shift;   /* absolute, as dma.c dmaAllocMap */
        if (va < w->base || va + p->length > w->base + w->size) { p->status = NV_ERR_INVALID_OFFSET; return; }
        for (unsigned i = 0; i < 16; i++)
            if (R.m[i].live && R.m[i].h_dma == w->h && va < R.m[i].va + R.m[i].bytes && R.m[i].va < va + p->length) {
                p->status = NV_ERR_STATE_IN_USE; return;
            }
        for (unsigned i = 0; i < 16; i++)
            if (!R.m[i].live) {
                R.m[i] = (struct map) { 1, w->h, p->hMemory, p->flags, va, p->length };
                p->dmaOffset = va;
                p->status = NV_OK;
                return;
            }
        p->status = NV_ERR_NO_MEMORY; return;
    }
    case NV04_UNMAP_MEMORY_DMA: {
        NVOS47_PARAMETERS *u = &o->params.unmapMemoryDma;
        R.unmaps++;
        for (unsigned i = 0; i < 16; i++)
            if (R.m[i].live && R.m[i].h_dma == u->hDma && R.m[i].h_mem == u->hMemory && R.m[i].va == u->dmaOffset) {
                R.m[i].live = 0; u->status = NV_OK; return;
            }
        u->status = NV_ERR_INVALID_ARGUMENT; return;
    }
    default:
        break;
    }
}

static struct nvga_rm RM;
static struct nvga_vamap V;

static void reset(void)
{
    memset(&R, 0, sizeof R);
    memset(&RM, 0, sizeof RM);
    ((nvidia_modeset_rm_ops_t *) (void *) RM.rm_ops)->op = rm_op;
    RM.h_client = KCLIENT; RM.h_device = KDEVICE; RM.next_handle = 0x100;
    nvga_vamap_open(&V);
}

static void test_map_unmap(void)
{
    reset();
    const uint64_t va = NVGA_VA_BASE + 0x200000;
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, va, 0x40000) == NV_OK);
    CHECK(live_windows() == 1 && R.w[0].base == NVGA_VA_BASE && R.w[0].size == NVGA_VA_WINDOW);
    CHECK(R.w[0].p.owner == NVGA_RM_HEAP_OWNER && (R.w[0].p.flags & NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED));
    CHECK(live_maps() == 1 && R.m[0].va == va && R.m[0].bytes == 0x40000 && R.m[0].h_mem == MEM_A);
    /* a second map in the same window reuses it; one in window 31 reserves that one */
    CHECK(nvga_vamap_map(&RM, &V, MEM_B, va + 0x40000, 0x1000) == NV_OK && live_windows() == 1);
    const uint64_t last = NVGA_VA_BASE + 31 * NVGA_VA_WINDOW + NVGA_VA_WINDOW - 0x2000;
    CHECK(nvga_vamap_map(&RM, &V, MEM_B, last, 0x2000) == NV_OK && live_windows() == 2);
    CHECK(R.w[1].base == NVGA_VA_BASE + 31 * NVGA_VA_WINDOW);
    CHECK(V.st.maps == 3 && V.st.windows == 2 && V.st.bytes == 0x43000);
    nvga_vamap_unmap(&RM, &V, MEM_A, va);
    CHECK(live_maps() == 2 && V.st.unmaps == 1);
    nvga_vamap_unmap(&RM, &V, MEM_A, va);           /* twice: the RM refuses, counted, nothing else */
    CHECK(live_maps() == 2 && V.st.unmap_failed == 1);
    nvga_vamap_close(&RM, &V);
    CHECK(live_windows() == 0 && live_maps() == 0 && !V.open);
    unsigned u = R.unmaps;
    nvga_vamap_unmap(&RM, &V, MEM_B, last);         /* after close: no RM call */
    CHECK(R.unmaps == u);
    CHECK(nvga_vamap_map(&RM, &V, MEM_B, va, 0x1000) == NV_ERR_INVALID_STATE);
}

static void test_refusals(void)
{
    reset();
    /* outside the windows, unaligned, across two windows, empty, no memory */
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, 0x100000, 0x1000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE - 0x1000, 0x1000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + NVGA_VA_WINDOWS * NVGA_VA_WINDOW, 0x1000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + 0x800, 0x1000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE, 0x1800) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + NVGA_VA_WINDOW - 0x1000, 0x2000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE, 0) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_vamap_map(&RM, &V, 0, NVGA_VA_BASE, 0x1000) == NV_ERR_INVALID_ARGUMENT);
    CHECK(V.st.refused == 8 && R.allocs == 0 && R.maps == 0);

    /* the RM refuses the window: kept, not asked again */
    R.fail_alloc = NV_ERR_NO_MEMORY;
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE, 0x1000) == NV_ERR_NO_MEMORY);
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + 0x1000, 0x1000) == NV_ERR_NO_MEMORY);
    CHECK(R.allocs == 1 && V.st.window_failed == 1 && live_windows() == 0);
    R.fail_alloc = 0;
    /* the RM puts the window elsewhere: freed, refused */
    R.alloc_shift = 0x10000;
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + NVGA_VA_WINDOW, 0x1000) == NV_ERR_INVALID_ADDRESS);
    CHECK(live_windows() == 0 && R.frees == 1);
    R.alloc_shift = 0;

    /* the RM refuses the map */
    R.fail_map = NV_ERR_NO_MEMORY;
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + 2 * NVGA_VA_WINDOW, 0x1000) == NV_ERR_NO_MEMORY);
    CHECK(V.st.map_failed == 1 && live_maps() == 0 && live_windows() == 1);
    R.fail_map = 0;
    /* the RM maps it at another address: undone, refused, not counted as one of the family's unmaps */
    R.map_shift = 0x1000;
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + 2 * NVGA_VA_WINDOW, 0x1000) == NV_ERR_INVALID_ADDRESS);
    CHECK(live_maps() == 0 && V.st.unmaps == 0 && V.st.map_failed == 2 && V.st.maps == 0);
    R.map_shift = 0;
    /* two maps over the same addresses: the RM refuses the second */
    CHECK(nvga_vamap_map(&RM, &V, MEM_A, NVGA_VA_BASE + 2 * NVGA_VA_WINDOW, 0x2000) == NV_OK);
    CHECK(nvga_vamap_map(&RM, &V, MEM_B, NVGA_VA_BASE + 2 * NVGA_VA_WINDOW + 0x1000, 0x1000) == NV_ERR_STATE_IN_USE);
    nvga_vamap_close(&RM, &V);
    CHECK(live_windows() == 0 && live_maps() == 0);
}

int main(void)
{
    test_map_unmap();
    test_refusals();
    printf("nvga vamap: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
