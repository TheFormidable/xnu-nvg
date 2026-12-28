/* SPDX-License-Identifier: GPL-3.0-only
 * NVGAccelerator P5 (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §12): the family's GPU page tables for NVGA's own video memory.
 *
 * IOAccelMemoryMap::commit_pte (IOAcceleratorFamily2 487.4.4, 25G342: 0x14bb77d0) asks the vendor to put an
 * IOAccelMemory at the map's GPU virtual address (getGPUVirtualAddress, slot 37: map +0x98), which the family took from
 * the task's address ranges (IOAccelTask::allocate 0x14b9e2a2: range map +0x78, length slot 45, alignment map +0x80).
 * NVGA's ranges are the 32 windows [NVGA_VA_BASE + i 2^40, +2^40) (nvga_gate.cpp new_task); this file puts the memory
 * there for real, in NVGA's own RM VA space (the client's default one, hVASpace 0, as the copy engine's):
 *
 *  - a window is reserved once, on its first map: NV50_MEMORY_VIRTUAL at its fixed address
 *    (NVOS32_ALLOC_FLAGS_VIRTUAL | FIXED_ADDRESS_ALLOCATE), so that nothing else of the RM lands in it;
 *  - a map is NV04_MAP_MEMORY_DMA of the memory into that window with NVOS46_FLAGS_DMA_OFFSET_FIXED at the family's
 *    address (an absolute address: dma.c dmaAllocMap, "Fixed offset indicates an absolute virtual address"), with 4 KiB
 *    pages, so that the RM never widens the mapping to a bigger page that would reach a neighbour's range
 *    (virt_mem_allocator_gm107.c aligns the address down to the page size);
 *  - the address the RM answers is checked: anything but the family's address is undone and refused.
 *
 * Only memory NVGA's RM client owns can be mapped (the planes' video memory). System memory is refused by the caller
 * (nvga_event.cpp) and counted: its RM object (NV01_MEMORY_LIST_SYSTEM over the IOAccelMemory's pages) is the
 * documented next step. Everything else is refused with the reason in the stats; nothing pretends to be mapped.
 */
#include "nvga_rm_int.h"

#include "class/cl50a0.h"

static uint32_t window_of(uint64_t va, uint64_t bytes, uint32_t *w)
{
    if (!bytes || (va & 0xfffu) || (bytes & 0xfffu) || va < NVGA_VA_BASE)
        return NV_ERR_INVALID_ARGUMENT;
    const uint64_t i = (va - NVGA_VA_BASE) / NVGA_VA_WINDOW;
    if (i >= NVGA_VA_WINDOWS)
        return NV_ERR_INVALID_ARGUMENT;
    const uint64_t end = NVGA_VA_BASE + (i + 1) * NVGA_VA_WINDOW;
    if (bytes > end - va)                            /* a map never crosses its window */
        return NV_ERR_INVALID_ARGUMENT;
    *w = (uint32_t) i;
    return NV_OK;
}

static uint32_t reserve(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t w)
{
    if (v->h_window[w])
        return NV_OK;
    if (v->window_status[w])                         /* the RM refused it already: not asked again and again */
        return v->window_status[w];
    NV_MEMORY_ALLOCATION_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.owner = NVGA_RM_HEAP_OWNER;
    p.type = NVOS32_TYPE_DMA;
    p.flags = NVOS32_ALLOC_FLAGS_VIRTUAL | NVOS32_ALLOC_FLAGS_FIXED_ADDRESS_ALLOCATE |
              NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED;
    p.size = NVGA_VA_WINDOW;
    p.offset = NVGA_VA_BASE + (uint64_t) w * NVGA_VA_WINDOW;
    p.hVASpace = 0;                                  /* the client's default VA space, as the copy engine's */
    uint32_t h, st, tries = 0;
    do {
        h = nvga_new_handle(rm);
        st = nvga_rm_alloc(rm, rm->h_device, h, NV50_MEMORY_VIRTUAL, &p);
    } while (nvga_handle_taken(st, &tries));
    if (st == NV_OK && p.offset != NVGA_VA_BASE + (uint64_t) w * NVGA_VA_WINDOW) {
        nvga_lg(rm, "vamap: window reserved elsewhere", p.offset, w);
        nvga_rm_free(rm, rm->h_device, h);
        st = NV_ERR_INVALID_ADDRESS;
    }
    if (st != NV_OK) {
        v->window_status[w] = st;
        v->st.window_failed++;
        nvga_lg(rm, "vamap: window not reserved", w, st);
        return st;
    }
    v->h_window[w] = h;
    v->st.windows++;
    return NV_OK;
}

/* Undo with the DMA object that actually created the mapping, not a window
 * guessed from a returned address that already violated the fixed-address contract. */
static uint32_t unmap_window(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t w, uint32_t memory, uint64_t va)
{
    nvidia_kernel_rmapi_ops_t u;
    nvga_zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY_DMA;
    u.params.unmapMemoryDma.hClient = rm->h_client;
    u.params.unmapMemoryDma.hDevice = rm->h_device;
    u.params.unmapMemoryDma.hDma = v->h_window[w];
    u.params.unmapMemoryDma.hMemory = memory;
    u.params.unmapMemoryDma.dmaOffset = va;
    nvga_call(rm, &u);
    return u.params.unmapMemoryDma.status;
}

uint32_t nvga_vamap_map(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t h_memory, uint64_t va, uint64_t bytes)
{
    uint32_t w = 0;
    uint32_t st = window_of(va, bytes, &w);
    if (st != NV_OK || !h_memory) {
        v->st.refused++;
        return st != NV_OK ? st : NV_ERR_INVALID_ARGUMENT;
    }
    if (!v->open) {
        v->st.refused++;
        return NV_ERR_INVALID_STATE;
    }
    if ((st = reserve(rm, v, w)) != NV_OK)
        return st;
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY_DMA;
    o.params.mapMemoryDma.hClient = rm->h_client;
    o.params.mapMemoryDma.hDevice = rm->h_device;
    o.params.mapMemoryDma.hDma = v->h_window[w];
    o.params.mapMemoryDma.hMemory = h_memory;
    o.params.mapMemoryDma.offset = 0;
    o.params.mapMemoryDma.length = bytes;
    o.params.mapMemoryDma.flags = DRF_DEF(OS46, _FLAGS, _ACCESS, _READ_WRITE) | DRF_DEF(OS46, _FLAGS, _PAGE_SIZE, _4KB) |
                                  DRF_DEF(OS46, _FLAGS, _DMA_OFFSET_FIXED, _TRUE);
    o.params.mapMemoryDma.dmaOffset = va;
    nvga_call(rm, &o);
    st = o.params.mapMemoryDma.status;
    if (st == NV_OK && o.params.mapMemoryDma.dmaOffset != va) {
        nvga_lg(rm, "vamap: mapped elsewhere, undone", o.params.mapMemoryDma.dmaOffset, va);
        uint32_t undo = unmap_window(rm, v, w, h_memory, o.params.mapMemoryDma.dmaOffset);
        if (undo != NV_OK) {
            v->st.unmap_failed++;
            nvga_lg(rm, "vamap: fixed-address rollback failed", o.params.mapMemoryDma.dmaOffset, undo);
        }
        st = NV_ERR_INVALID_ADDRESS;
    }
    if (st != NV_OK) {
        v->st.map_failed++;
        nvga_lg(rm, "vamap: map failed", va, st);
        return st;
    }
    v->st.maps++;
    v->st.bytes += bytes;
    return NV_OK;
}

uint32_t nvga_vamap_unmap(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t h_memory, uint64_t va)
{
    uint32_t w = 0;
    if (!v->open) return NV_OK; /* windows' free took their mappings along */
    if (!h_memory || window_of(va, 0x1000, &w) != NV_OK || !v->h_window[w])
        return NV_ERR_INVALID_ARGUMENT;
    const uint32_t status = unmap_window(rm, v, w, h_memory, va);
    if (status != NV_OK) {
        v->st.unmap_failed++;                        /* the memory went first: its free took the mapping along */
        nvga_lg(rm, "vamap: unmap failed", va, status);
        return status;
    }
    v->st.unmaps++;
    return NV_OK;
}

void nvga_vamap_open(struct nvga_vamap *v)
{
    nvga_zero(v, sizeof *v);
    v->open = 1;
}

void nvga_vamap_close(struct nvga_rm *rm, struct nvga_vamap *v)
{
    for (uint32_t w = 0; w < NVGA_VA_WINDOWS; w++)
        if (v->h_window[w]) {
            nvga_rm_free(rm, rm->h_device, v->h_window[w]);   /* its mappings go with it */
            v->h_window[w] = 0;
        }
    v->open = 0;
}
