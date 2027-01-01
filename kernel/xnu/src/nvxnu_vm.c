/*
 * XNU layer for NVIDIA's RM (K0e): system memory for the GPU, kernel mappings, DMA mappings and user pages.
 * Linux: kernel-open/nvidia/nv.c, nv-vm.c, nv-dma.c, nv-usermap.c, nv-mmap.c, os-mlock.c, os-interface.c
 * (behaviour observed, not copied).
 *
 * The RM names an allocation by an opaque pointer (Linux's nv_alloc_t). Here it is nvxnu_alloc_t: one entry per 4 KiB
 * page with its CPU physical address and, when the layer mapped it, its kernel address. Memory the layer allocates
 * comes from the XNU side in chunks (nvxnu_kpi_mem_alloc: wired, below the GPU's DMA mask, mapped with the cache
 * mode the RM asked for). The page arrays handed to the RM hold CPU physical addresses and nv_requires_dma_remap is
 * true, so the RM asks nv_dma_map_alloc for bus addresses, which go through the platform's mapper when there is one.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvg_rm_ptrs.h"
#include "nvxnu_glue.h"
#include "nvxnu_state.h"

NvBool NV_API_CALL rm_disable_iomap_wc(void);

#define PG     4096ull
#define PG_SH  12
#ifndef NUMA_NO_NODE
#define NUMA_NO_NODE (-1)
#endif

typedef struct {
    NvU64  phys;
    NvU8  *virt;   /* kernel address of this page, NULL when the layer did not map it */
} nvxnu_pte_t;

typedef struct nvxnu_alloc {
    volatile NvS64 usage_count;
    volatile NvS64 kmaps;   /* live nv_alloc_kernel_mapping results */
    volatile NvU32 deferred; /* freed by the RM while kmaps > 0: destroyed with the last of those mappings */
    volatile NvU32 claimed;  /* the one deferred destroy */
    NvU32   num_pages;
    NvU32   order;          /* pages of 4 KiB per chunk = 1 << order */
    NvU32   cache_type;
    NvU32   pid;
    NvBool  contig, zeroed, user, physical, guest, unencrypted;
    NvU32   nchunks;
    void  **chunks;         /* XNU memory handles, for memory the layer allocated */
    void   *user_lock;      /* nvxnu_user_lock_t, for registered user pages */
    void   *held;           /* that lock, when the last kernel mapping has to let it go */
    void   *import_priv;
    NvBool  counted;        /* in sys_bytes */
    NvU32   owner;          /* 1 + slot of sys_owner that counts these pages, 0 = not counted */
    nvxnu_pte_t pages[];
} nvxnu_alloc_t;

/* What os_lock_user_pages hands the RM (Linux: the struct page array), and nv_register_user_pages takes back. */
typedef struct {
    void  *wired;
    NvU64  page_count;
    volatile NvU32 holders;   /* 2 while a kernel mapping outlives the RM's hold: the unlock and that mapping; else 0 */
} nvxnu_user_lock_t;

typedef struct {
    void  *kpi;
} nvxnu_dma_map_t;

/* xnvg-sysmem (RAM audit, 23-dic): wired system memory the RM holds through nv_alloc_pages, in all and per process.
 * Diagnostic only: two processes racing for a free slot can at worst share it. A process past the table is only in the
 * totals. */
#define SYS_OWNERS 64
static volatile NvU64 sys_bytes, sys_peak;
static struct { volatile NvU32 key; volatile NvU64 bytes; } sys_owner[SYS_OWNERS];  /* key = pid + 1 */

static void sys_count(nvxnu_alloc_t *at)
{
    NvU64 b = at->num_pages * PG, total = __atomic_add_fetch(&sys_bytes, b, __ATOMIC_RELAXED);
    NvU32 key = at->pid + 1, i, slot = SYS_OWNERS;

    if (total > __atomic_load_n(&sys_peak, __ATOMIC_RELAXED))
        __atomic_store_n(&sys_peak, total, __ATOMIC_RELAXED);
    for (i = 0; i < SYS_OWNERS; i++) {
        if (__atomic_load_n(&sys_owner[i].key, __ATOMIC_RELAXED) == key) { slot = i; break; }
        if (slot == SYS_OWNERS && __atomic_load_n(&sys_owner[i].bytes, __ATOMIC_RELAXED) == 0)
            slot = i;
    }
    if (slot == SYS_OWNERS)
        return;
    __atomic_store_n(&sys_owner[slot].key, key, __ATOMIC_RELAXED);
    __atomic_add_fetch(&sys_owner[slot].bytes, b, __ATOMIC_RELAXED);
    at->owner = slot + 1;
}

static void sys_uncount(nvxnu_alloc_t *at)
{
    __atomic_sub_fetch(&sys_bytes, at->num_pages * PG, __ATOMIC_RELAXED);
    if (at->owner != 0)
        __atomic_sub_fetch(&sys_owner[at->owner - 1].bytes, at->num_pages * PG, __ATOMIC_RELAXED);
}

void nvxnu_vm_usage(unsigned long long *bytes, unsigned long long *peak)
{
    *bytes = __atomic_load_n(&sys_bytes, __ATOMIC_RELAXED);
    *peak = __atomic_load_n(&sys_peak, __ATOMIC_RELAXED);
}

int nvxnu_vm_owner(unsigned int i, unsigned int *pid, unsigned long long *bytes)
{
    if (i >= SYS_OWNERS)
        return 0;
    *pid = __atomic_load_n(&sys_owner[i].key, __ATOMIC_RELAXED) - 1;
    *bytes = __atomic_load_n(&sys_owner[i].bytes, __ATOMIC_RELAXED);
    return 1;
}

static int cache_of(NvU32 cache_type)
{
    switch (cache_type) {
    case NV_MEMORY_CACHED:        return NVXNU_CACHE_WB;
    case NV_MEMORY_UNCACHED:      return NVXNU_CACHE_UC;
    case NV_MEMORY_WRITECOMBINED: return NVXNU_CACHE_WC;
    default:                      return -1;
    }
}

static nvxnu_alloc_t *alloc_create(NvU64 num_pages)
{
    nvxnu_alloc_t *at;
    NvU64 bytes;

    if (num_pages > 0xffffffffull) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Invalid page table allocation - requested size overflows.\n");
        return NULL;
    }
    bytes = sizeof(*at) + num_pages * sizeof(nvxnu_pte_t);
    if (os_alloc_mem((void **)&at, bytes) != NV_OK)
        return NULL;
    __builtin_memset(at, 0, bytes);
    at->num_pages = (NvU32)num_pages;
    at->pid = os_get_current_process();
    return at;
}

static void alloc_destroy(nvxnu_alloc_t *at)
{
    NvU32 i;

    if (at->counted)
        sys_uncount(at);
    for (i = 0; i < at->nchunks; i++)
        if (at->chunks[i] != NULL)
            nvxnu_kpi_mem_free(at->chunks[i]);
    if (at->chunks != NULL)
        os_free_mem(at->chunks);
    os_free_mem(at);
}

static NvU64 dma_mask_of(nv_state_t *nv)
{
    /* Linux limits system pages to the 32-bit zone only when the device cannot address more; a wider device is
     * served from anywhere, and the DMA mapping checks the range. */
    if (nv != NULL && nv->dma_dev != NULL && nv->dma_dev->addressable_range.limit <= 0xffffffffull)
        return nv->dma_dev->addressable_range.limit;
    return ~0ull;
}

static NvU64 pow2_at_least(NvU64 v)
{
    NvU64 p = PG;
    while (p < v && p < (4ull << 20))
        p <<= 1;
    return p;
}

/* --- allocation -------------------------------------------------------------------------------------------- */

NV_STATUS NV_API_CALL nv_alloc_pages(nv_state_t *nv, NvU32 page_count, NvU64 page_size, NvBool contiguous,
                                     NvU32 cache_type, NvBool zeroed, NvBool unencrypted, NvS32 node_id,
                                     NvU64 *pte_array, void **priv_data)
{
    nvxnu_alloc_t *at;
    NvU64 chunk_pages, chunk_bytes, mask = dma_mask_of(nv);
    NvU32 i, c;
    int cache = cache_of(cache_type);

    nv_printf(NV_DBG_INFO, "NVRM: VM: nv_alloc_pages: %d pages, nodeid %d\n", page_count, node_id);
    if (cache < 0)
        return NV_ERR_INVALID_ARGUMENT;
    /* One NUMA node on macOS: node 0 has the memory, as on a single-node Linux machine. */
    if (node_id != NUMA_NO_NODE && node_id != 0)
        return NV_ERR_INVALID_ARGUMENT;
    if (!contiguous && page_size == 0)
        return NV_ERR_INVALID_ARGUMENT;
    /* Asked for a larger page than this layer said there is (nvidia-uvm's push buffer, the RM's shadow fault buffer: 2 MiB
     * without asking): what Linux answers when it has none. Both then ask again for the size the RM chooses. */
    if (!contiguous && page_size > os_max_page_size)
        return NV_ERR_NO_MEMORY;
    if (!nvxnu_may_sleep()) {
        /* Linux tries GFP_ATOMIC; wired memory cannot be made without blocking here, so it fails as such a try. */
        NVXNU_STUB_HIT("nv_alloc_pages (atomic)");
        return NV_ERR_NO_MEMORY;
    }

    at = alloc_create(page_count);
    if (at == NULL)
        return NV_ERR_NO_MEMORY;
    at->cache_type = cache_type;
    at->contig = contiguous;
    at->zeroed = zeroed;
    at->unencrypted = unencrypted;  /* no memory encryption on macOS: every page is unencrypted */

    if (contiguous) {
        chunk_pages = page_count;
        at->order = 0;
        while ((1ull << at->order) < chunk_pages)
            at->order++;
    } else {
        at->order = 0;
        while ((PG << at->order) < page_size)
            at->order++;
        /* 4 KiB pages come as one discontiguous run; larger pages each as their own contiguous chunk. */
        chunk_pages = (at->order == 0) ? page_count : (1ull << at->order);
    }
    at->nchunks = (NvU32)((page_count + chunk_pages - 1) / chunk_pages);
    if (page_count == 0)
        at->nchunks = 0;
    if (at->nchunks != 0 &&
        os_alloc_mem((void **)&at->chunks, at->nchunks * (NvU64)sizeof(void *)) != NV_OK) {
        alloc_destroy(at);
        return NV_ERR_NO_MEMORY;
    }
    if (at->nchunks != 0)
        __builtin_memset(at->chunks, 0, at->nchunks * sizeof(void *));

    for (c = 0; c < at->nchunks; c++) {
        NvU64 first = (NvU64)c * chunk_pages;
        NvU64 n = (page_count - first < chunk_pages) ? page_count - first : chunk_pages;
        int contig_chunk = contiguous || at->order != 0;
        void *kva = NULL;

        chunk_bytes = n * PG;
        /* Always zeroed by the XNU side before the cache mode applies, as Linux's __GFP_ZERO before
         * set_memory_uc/wc (so `zeroed` holds): a memset here would go through the uncached or write-combined
         * mapping (D-K40). */
        at->chunks[c] = nvxnu_kpi_mem_alloc(chunk_bytes,
                                            contiguous ? pow2_at_least(chunk_bytes) : (contig_chunk ? (PG << at->order) : PG),
                                            contig_chunk, mask, cache, &kva);
        if (at->chunks[c] == NULL) {
            /* errors level (K1 24H241, 2026-12-10): every later vkAllocateMemory failed without a word from the
             * kernel; a refused chunk here (page tables, sysmem) would be one silent cause. Rate-limited. */
            static volatile NvU32 refused;
            NvU32 nref = __atomic_add_fetch(&refused, 1, __ATOMIC_RELAXED);
            if (nref <= 32 || (nref % 256) == 0)
                nv_printf(NV_DBG_ERRORS, "NVRM-xnu: nv_alloc_pages refused #%u: chunk %llu of %u, %llu bytes, %s, %llu pages\n",
                          nref, (unsigned long long)c, at->nchunks, (unsigned long long)chunk_bytes,
                          contiguous ? "contiguous" : (contig_chunk ? "large page" : "4 KiB pages"), (unsigned long long)page_count);
            alloc_destroy(at);
            return NV_ERR_NO_MEMORY;
        }
        /* One physical lookup per contiguous run, not per page (D-K40). */
        for (i = 0; i < n; ) {
            NvU64 phys = 0, run = 0;
            if (nvxnu_kpi_mem_phys_run(at->chunks[c], (NvU64)i * PG, &phys, &run) != 0 || run < PG || (phys & (PG - 1))) {
                alloc_destroy(at);
                return NV_ERR_OPERATING_SYSTEM;
            }
            for (; run >= PG && i < n; run -= PG, phys += PG, i++) {
                at->pages[first + i].phys = phys;
                at->pages[first + i].virt = (NvU8 *)kva + (NvU64)i * PG;
            }
        }
    }

    for (i = 0; i < (contiguous ? (page_count ? 1u : 0u) : page_count); i++)
        pte_array[i] = at->pages[i].phys;  /* CPU physical: nv_requires_dma_remap is true */

    at->counted = NV_TRUE;
    sys_count(at);
    __atomic_store_n(&at->usage_count, 1, __ATOMIC_SEQ_CST);
    *priv_data = at;
    return NV_OK;
}

NV_STATUS NV_API_CALL nv_free_pages(nv_state_t *nv, NvU32 page_count, NvBool contiguous, NvU32 cache_type,
                                    void *priv_data)
{
    nvxnu_alloc_t *at = priv_data;

    (void)nv; (void)page_count; (void)contiguous; (void)cache_type;
    /* Still mapped somewhere: report success and free on the last reference, as Linux. */
    if (__atomic_sub_fetch(&at->usage_count, 1, __ATOMIC_SEQ_CST) > 0)
        return NV_OK;
    /* A kernel mapping into the layer's own chunk VA is still out (cuc9 panic, 2026-12-12: nvidia-uvm wrote its
     * pushbuffer through a VA that was gone). On Linux a vmap outlives the pages and such a late write lands silently;
     * here the VA dies with the chunk. Keep the pages until the last of those mappings is released, and say so. */
    if (__atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) > 0) {
        static volatile NvU32 said;
        __atomic_store_n(&at->deferred, 1, __ATOMIC_SEQ_CST);
        if (__atomic_add_fetch(&said, 1, __ATOMIC_RELAXED) <= 64)
            nv_printf(NV_DBG_ERRORS, "NVRM-xnu: pages freed with %lld live kernel mapping(s): %u pages, %s, order %u, cache %u; kept until unmapped\n",
                      (long long)at->kmaps, at->num_pages, at->contig ? "contiguous" : "discontiguous", at->order, at->cache_type);
        if (__atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) > 0 || __atomic_exchange_n(&at->claimed, 1, __ATOMIC_SEQ_CST))
            return NV_OK;
    }
    alloc_destroy(at);
    return NV_OK;
}

void *nvxnu_alloc_memory(void *alloc, NvU64 first, NvU64 count, NvU64 *offset, int *cache)
{
    nvxnu_alloc_t *at = alloc;

    if (at == NULL || count == 0 || first + count > at->num_pages || first + count < first)
        return NULL;
    if (at->nchunks != 1 || at->chunks == NULL || at->chunks[0] == NULL)
        return NULL;
    *offset = first * PG;
    *cache = cache_of(at->cache_type);
    return at->chunks[0];
}

NV_STATUS nvxnu_alloc_ranges(void *alloc, NvU64 first, NvU64 count, struct nvxnu_map_range *out, NvU32 *n, int *cache)
{
    nvxnu_alloc_t *at = alloc;
    NvU32 used = 0;
    NvU64 i;

    if (at == NULL || count == 0 || first + count > at->num_pages || first + count < first)
        return NV_ERR_INVALID_LIMIT;
    for (i = first; i < first + count; i++) {
        NvU64 phys = at->pages[i].phys;

        if (used != 0 && out[used - 1].phys + out[used - 1].size == phys) {
            out[used - 1].size += PG;
            continue;
        }
        if (used == *n)
            return NV_ERR_INVALID_LIMIT;
        out[used].phys = phys;
        out[used].size = PG;
        used++;
    }
    *n = used;
    *cache = cache_of(at->cache_type);
    return NV_OK;
}

void NV_API_CALL nv_inc_alloc_refcount(void *pAllocPrivate)
{
    __atomic_add_fetch(&((nvxnu_alloc_t *)pAllocPrivate)->usage_count, 1, __ATOMIC_SEQ_CST);
}

void NV_API_CALL nv_dec_alloc_refcount(nv_state_t *nv, void *pAllocPrivate)
{
    (void)nv;
    __atomic_sub_fetch(&((nvxnu_alloc_t *)pAllocPrivate)->usage_count, 1, __ATOMIC_SEQ_CST);
}

/* Pages the RM already has (a vGPU guest's): only their addresses; they are mapped when asked. */
NV_STATUS NV_API_CALL nv_alias_pages(nv_state_t *nv, NvU32 page_cnt, NvU64 page_size, NvU32 contiguous,
                                     NvU32 cache_type, NvU64 guest_id, NvU64 *pte_array, NvBool carveout,
                                     void **priv_data)
{
    nvxnu_alloc_t *at = alloc_create(page_cnt);
    NvU32 i;

    (void)nv; (void)guest_id; (void)carveout;
    if (at == NULL)
        return NV_ERR_NO_MEMORY;
    at->cache_type = cache_type;
    at->contig = contiguous ? NV_TRUE : NV_FALSE;
    at->guest = NV_TRUE;
    at->order = 0;
    if (!contiguous)
        while ((PG << at->order) < page_size)
            at->order++;
    for (i = 0; i < at->num_pages; i++)
        at->pages[i].phys = (contiguous && i > 0) ? pte_array[0] + ((NvU64)i << PG_SH) : pte_array[i];
    __atomic_store_n(&at->usage_count, 1, __ATOMIC_SEQ_CST);
    *priv_data = at;
    return NV_OK;
}

NV_STATUS NV_API_CALL nv_register_phys_pages(nv_state_t *nv, NvU64 *phys_addr, NvU64 page_count, NvU32 cache_type,
                                             void **priv_data)
{
    nvxnu_alloc_t *at = alloc_create(page_count);
    NvU64 i;

    (void)nv;
    if (at == NULL)
        return NV_ERR_NO_MEMORY;
    at->cache_type = cache_type;
    at->physical = NV_TRUE;
    for (i = 0; i < page_count; i++)
        at->pages[i].phys = phys_addr[i];
    *priv_data = at;
    return NV_OK;
}

/* The RM drops a record whose pages a kernel mapping still reaches (not seen; the RM unmaps first): the record goes,
 * with whatever it holds, when the last of those mappings does, as nv_free_pages defers. 1: deferred. */
static int defer_if_mapped(nvxnu_alloc_t *at, const char *what)
{
    if (__atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) <= 0)
        return 0;
    __atomic_store_n(&at->deferred, 1, __ATOMIC_SEQ_CST);
    nv_printf(NV_DBG_ERRORS, "NVRM-xnu: %s released with %lld live kernel mapping(s): %u pages, kept until unmapped\n", what,
              (long long)at->kmaps, at->num_pages);
    return __atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) > 0 || __atomic_exchange_n(&at->claimed, 1, __ATOMIC_SEQ_CST);
}

void NV_API_CALL nv_unregister_phys_pages(nv_state_t *nv, void *priv_data)
{
    (void)nv;
    if (!defer_if_mapped(priv_data, "physical pages"))
        alloc_destroy(priv_data);
}

NV_STATUS NV_API_CALL nv_get_num_phys_pages(void *pAllocPrivate, NvU32 *pNumPages)
{
    if (pNumPages == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    *pNumPages = ((nvxnu_alloc_t *)pAllocPrivate)->num_pages;
    return NV_OK;
}

/* Linux fills an array of struct page pointers, which macOS does not have; no RM path on this platform uses it. */
NV_STATUS NV_API_CALL nv_get_phys_pages(void *pAllocPrivate, void *pPages, NvU32 *pNumPages)
{
    (void)pAllocPrivate;
    if (pNumPages == NULL || pPages == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    NVXNU_STUB_HIT("nv_get_phys_pages");
    return NV_ERR_NOT_SUPPORTED;
}

/* --- user pages -------------------------------------------------------------------------------------------- */

/* R6 (AUDITORIA-REFERENCIA, as the reference's hard pin ceiling): a pin is a kernel wire no per-user limit covers, so an
 * ordinary process could wire nearly all RAM and stall the machine. Pins of processes other than root and WindowServer
 * (uid 88) may not take the total of user pages pinned through the RM past three quarters of RAM; far above what any app
 * pins. Root and WindowServer are not limited. Everything else stays the RM's decision. */
static volatile NvU64 nvxnu_pinned_pages;

int nvxnu_pin_admit(NvU64 live_after, NvU64 ram_bytes, unsigned int euid)
{
    NvU64 ram_pages = ram_bytes >> PG_SH;
    if (euid == 0 || euid == 88 || ram_pages == 0)
        return 1;
    return live_after <= ram_pages - ram_pages / 4;
}

NV_STATUS NV_API_CALL os_lock_user_pages(void *address, NvU64 page_count, void **page_array, NvU32 flags)
{
    nvxnu_user_lock_t *l;
    int write = (flags & 1u) != 0;  /* NV_LOCK_USER_PAGES_FLAGS_WRITE, bit 0 */

    if (!nvxnu_may_sleep()) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_lock_user_pages(): invalid context!\n");
        return NV_ERR_NOT_SUPPORTED;
    }
    if (page_count == 0 || page_count > (~0ull >> PG_SH))
        return NV_ERR_INVALID_ADDRESS;
    if (os_alloc_mem((void **)&l, sizeof(*l)) != NV_OK) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate page table!\n");
        return NV_ERR_NO_MEMORY;
    }
    l->page_count = page_count;
    l->holders = 0;
    {
        NvU64 after = __atomic_add_fetch(&nvxnu_pinned_pages, page_count, __ATOMIC_RELAXED);
        if (!nvxnu_pin_admit(after, nvxnu_kpi_ram_bytes(), nvxnu_kpi_euid())) {
            __atomic_sub_fetch(&nvxnu_pinned_pages, page_count, __ATOMIC_RELAXED);
            nv_printf(NV_DBG_ERRORS, "NVRM-xnu: os_lock_user_pages: %llu pages would take user pins past 3/4 of RAM (uid %u)\n",
                      (unsigned long long)page_count, nvxnu_kpi_euid());
            os_free_mem(l);
            return NV_ERR_NO_MEMORY;
        }
    }
    l->wired = nvxnu_kpi_user_wire((NvU64)(NvUPtr)address, page_count << PG_SH, write);
    if (l->wired == NULL) {
        static volatile NvU32 refused;
        NvU32 nref = __atomic_add_fetch(&refused, 1, __ATOMIC_RELAXED);
        if (nref <= 32 || (nref % 256) == 0)
            nv_printf(NV_DBG_ERRORS, "NVRM-xnu: os_lock_user_pages refused #%u: %llu pages at 0x%llx (%s)\n", nref,
                      (unsigned long long)page_count, (unsigned long long)(NvUPtr)address, write ? "write" : "read");
        __atomic_sub_fetch(&nvxnu_pinned_pages, page_count, __ATOMIC_RELAXED);
        os_free_mem(l);
        return NV_ERR_INVALID_ADDRESS;  /* as Linux when fewer pages than asked could be pinned */
    }
    *page_array = l;
    return NV_OK;
}

/* The pages are unwired by whoever lets go last: the RM's unlock, or the kernel mapping that outlived it. */
static void user_lock_put(nvxnu_user_lock_t *l)
{
    if (__atomic_load_n(&l->holders, __ATOMIC_SEQ_CST) != 0 && __atomic_sub_fetch(&l->holders, 1, __ATOMIC_SEQ_CST) != 0)
        return;
    nvxnu_kpi_user_unwire(l->wired);
    __atomic_sub_fetch(&nvxnu_pinned_pages, l->page_count, __ATOMIC_RELAXED);
    os_free_mem(l);
}

NV_STATUS NV_API_CALL os_unlock_user_pages(NvU64 page_count, void *page_array, NvU32 flags)
{
    (void)page_count; (void)flags;  /* the XNU side marks written pages dirty when it unwires them */
    user_lock_put(page_array);
    return NV_OK;
}

/* Linux resolves user mappings of device memory (VM_IO/VM_PFNMAP) to their physical pages. A kext has no KPI that
 * walks another mapping's device pages; mappings this driver makes itself are RMT's (K1), so none is known yet. */
NV_STATUS NV_API_CALL os_lookup_user_io_memory(void *address, NvU64 page_count, NvU64 **pte_array)
{
    (void)pte_array;
    if (!nvxnu_may_sleep()) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_lookup_user_io_memory(): invalid context!\n");
        return NV_ERR_NOT_SUPPORTED;
    }
    NVXNU_STUB_HIT("os_lookup_user_io_memory");
    nv_printf(NV_DBG_ERRORS, "Cannot map memory with base addr 0x%llx and size of 0x%llx pages\n",
              (NvU64)(NvUPtr)address, page_count);
    return NV_ERR_INVALID_ADDRESS;
}

NV_STATUS NV_API_CALL nv_register_user_pages(nv_state_t *nv, NvU64 page_count, NvU64 *phys_addr, void *import_priv,
                                             void **priv_data, NvBool unencrypted)
{
    nvxnu_user_lock_t *l = *priv_data;
    nvxnu_alloc_t *at;
    NvU64 i;

    (void)nv;
    at = alloc_create(page_count);
    if (at == NULL)
        return NV_ERR_NO_MEMORY;
    at->cache_type = NV_MEMORY_CACHED;  /* see nv_alloc_kernel_mapping: user RAM stays write-back */
    at->user = NV_TRUE;
    at->unencrypted = unencrypted;
    for (i = 0; i < page_count; i++) {
        if (nvxnu_kpi_user_page_phys(l->wired, i, &at->pages[i].phys) != 0) {
            alloc_destroy(at);
            return NV_ERR_INVALID_ADDRESS;
        }
        phys_addr[i] = at->pages[i].phys;
    }
    at->user_lock = l;
    at->import_priv = import_priv;
    *priv_data = at;
    return NV_OK;
}

void NV_API_CALL nv_unregister_user_pages(nv_state_t *nv, NvU64 page_count, void **import_priv, void **priv_data)
{
    nvxnu_alloc_t *at = *priv_data;

    (void)nv; (void)page_count;
    *priv_data = at->user_lock;  /* handed back for os_unlock_user_pages */
    if (import_priv != NULL)
        *import_priv = at->import_priv;
    if (__atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) > 0) {
        nvxnu_user_lock_t *l = at->user_lock;
        at->held = l;
        __atomic_store_n(&l->holders, 2, __ATOMIC_SEQ_CST);   /* before the record can be released by an unmap */
        if (defer_if_mapped(at, "user pages"))
            return;
        __atomic_store_n(&l->holders, 0, __ATOMIC_SEQ_CST);   /* the mapping went meanwhile */
    }
    alloc_destroy(at);
}

/* --- kernel clients' page lists (PA4) ------------------------------------------------------------------- */

/* Linux imports a DRM driver's sg_table here. On macOS the only kernel client that hands one over is NVGAccelerator: its
 * struct sg_table is struct nvg_sgt (nvg_rm_ptrs.h), the wired pages of an IOSurface the copy engine reads directly, as
 * the reference driver lets the copy engine read a surface's own pages instead of copying them through the CPU. The RM
 * only accepts this descriptor type from kernel clients (osmemdesc.c), so no process reaches it. */
static const struct nvg_sgt *sgt_of(const struct sg_table *sgt)
{
    const struct nvg_sgt *t = (const struct nvg_sgt *)(const void *)sgt;
    if (t == NULL || t->magic != NVG_SGT_MAGIC || t->reserved != 0 || t->page_count == 0 || t->page_count > 0xffffffffull || t->phys == NULL)
        return NULL;
    return t;
}

NV_STATUS NV_API_CALL nv_dma_import_sgt(nv_dma_device_t *dma_dev, struct sg_table *sgt, struct drm_gem_object *gem)
{
    (void)dma_dev;
    if (gem != NULL || sgt_of(sgt) == NULL)
        return NV_ERR_NOT_SUPPORTED;
    return NV_OK;
}

void NV_API_CALL nv_dma_release_sgt(struct sg_table *sgt, struct drm_gem_object *gem) { (void)sgt; (void)gem; }

NV_STATUS NV_API_CALL nv_register_sgt(nv_state_t *nv, NvU64 *phys_addr, NvU64 page_count, NvU32 cache_type,
                                      void **priv_data, struct sg_table *import_sgt, void *import_priv,
                                      NvBool is_peer_mmio)
{
    const struct nvg_sgt *t = sgt_of(import_sgt);
    nvxnu_alloc_t *at;
    NvU64 i;

    (void)nv; (void)cache_type;
    if (t == NULL || is_peer_mmio || page_count == 0 || page_count > t->page_count)
        return NV_ERR_INVALID_ARGUMENT;
    for (i = 0; i < page_count; i++)
        if (t->phys[i] == 0 || (t->phys[i] & (PG - 1)) != 0)
            return NV_ERR_INVALID_ADDRESS;
    at = alloc_create(page_count);
    if (at == NULL)
        return NV_ERR_NO_MEMORY;
    /* the caller's RAM, as user pages are: write-back to the CPU (one memory type per page on x86), DMA-mapped from
     * the page addresses, never freed by this layer */
    at->cache_type = NV_MEMORY_CACHED;
    at->user = NV_TRUE;
    at->import_priv = import_priv;
    for (i = 0; i < page_count; i++)
        phys_addr[i] = at->pages[i].phys = t->phys[i];
    *priv_data = at;
    return NV_OK;
}

void NV_API_CALL nv_unregister_sgt(nv_state_t *nv, struct sg_table **import_sgt, void **import_priv, void *priv_data)
{
    nvxnu_alloc_t *at = priv_data;

    (void)nv;
    if (import_sgt) *import_sgt = NULL;      /* nothing to release: the record was the caller's */
    if (import_priv) *import_priv = at ? at->import_priv : NULL;
    if (at && !defer_if_mapped(at, "a page list")) alloc_destroy(at);   /* the pages are the caller's */
}

/* --- kernel mappings --------------------------------------------------------------------------------------- */

void *NV_API_CALL nv_alloc_kernel_mapping(nv_state_t *nv, void *pAllocPrivate, NvU64 pageIndex, NvU32 pageOffset,
                                          NvU64 size, void **pPrivate)
{
    nvxnu_alloc_t *at = pAllocPrivate;
    NvU64 total = size + pageOffset, count = (total + PG - 1) >> PG_SH, i;
    NvU64 *phys;
    void *map = NULL;
    NvU8 *kva;
    int cache;

    (void)nv;
    *pPrivate = NULL;
    if (count == 0)
        count = 1;
    if (pageIndex >= at->num_pages || count > at->num_pages - pageIndex)
        return NULL;

    /* Pages the layer mapped itself, virtually contiguous over the range: use that mapping. */
    if (at->pages[pageIndex].virt != NULL) {
        for (i = 1; i < count; i++)
            if (at->pages[pageIndex + i].virt != at->pages[pageIndex].virt + i * PG)
                break;
        if (i == count) {
            __atomic_add_fetch(&at->kmaps, 1, __ATOMIC_SEQ_CST);
            return at->pages[pageIndex].virt + pageOffset;
        }
    }

    /* Otherwise map the physical pages. User RAM is mapped write-back whatever the RM's cache type: x86 must not see
     * the same RAM page with two memory types, and the process maps it write-back. */
    cache = at->user ? NVXNU_CACHE_WB : cache_of(at->cache_type);
    if (cache < 0)
        return NULL;
    if (os_alloc_mem((void **)&phys, count * sizeof(NvU64)) != NV_OK)
        return NULL;
    for (i = 0; i < count; i++)
        phys[i] = at->pages[pageIndex + i].phys;
    kva = at->physical ? nvxnu_kpi_map_pages(phys, (unsigned int)count, cache, &map)          /* may be MMIO: untouched */
                       : nvxnu_kpi_map_ram_pages(phys, (unsigned int)count, cache, &map);
    os_free_mem(phys);
    if (kva == NULL) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to map pages!\n");
        return NULL;
    }
    __atomic_add_fetch(&at->kmaps, 1, __ATOMIC_SEQ_CST);   /* every mapping holds the pages, this kind too */
    *pPrivate = map;
    return kva + pageOffset;
}

void NV_API_CALL nv_free_kernel_mapping(nv_state_t *nv, void *pAllocPrivate, void *address, void *pPrivate)
{
    nvxnu_alloc_t *at = pAllocPrivate;

    (void)nv; (void)address;
    if (pPrivate != NULL)
        nvxnu_kpi_unmap(pPrivate);
    if (at != NULL && __atomic_load_n(&at->kmaps, __ATOMIC_SEQ_CST) > 0 &&
             __atomic_sub_fetch(&at->kmaps, 1, __ATOMIC_SEQ_CST) == 0 && __atomic_load_n(&at->deferred, __ATOMIC_SEQ_CST) &&
             !__atomic_exchange_n(&at->claimed, 1, __ATOMIC_SEQ_CST)) {
        nv_printf(NV_DBG_ERRORS, "NVRM-xnu: deferred pages released with their last kernel mapping: %u pages\n", at->num_pages);
        if (at->held != NULL)
            user_lock_put(at->held);
        alloc_destroy(at);
    }
}

/* --- user mappings: the RM only gets the offset the process will map (Linux's mmap offset, a physical address);
 * the mapping itself is made by the RMT connection (K1). ----------------------------------------------------- */

NV_STATUS NV_API_CALL nv_alloc_user_mapping(nv_state_t *nv, void *pAllocPrivate, NvU64 pageIndex, NvU32 pageOffset,
                                            NvU64 size, NvU32 protect, NvU64 *pUserAddress, void **ppPrivate)
{
    nvxnu_alloc_t *at = pAllocPrivate;

    (void)nv; (void)size; (void)protect; (void)ppPrivate;
    if (at->contig)
        *pUserAddress = at->pages[0].phys + pageIndex * PG + pageOffset;
    else
        *pUserAddress = at->pages[pageIndex].phys + pageOffset;
    return NV_OK;
}

void NV_API_CALL nv_free_user_mapping(nv_state_t *nv, void *pAllocPrivate, NvU64 userAddress, void *pPrivate)
{
    (void)nv; (void)pAllocPrivate; (void)userAddress; (void)pPrivate;
}

/* Linux zaps every user mapping of the GPU. The RMT connection makes no user mappings yet (K1 work), so there is
 * nothing to revoke, which is recorded under the mmap lock as Linux does. */
NV_STATUS NV_API_CALL nv_revoke_gpu_mappings(nv_state_t *nv)
{
    nvxnu_gpu_t *g = nvxnu_gpu_of(nv);

    if (g->minor == NVXNU_MINOR_CONTROL)
        return NV_ERR_NOT_SUPPORTED;
    nv_acquire_mmap_lock(nv);
    g->all_mappings_revoked = NV_TRUE;
    nv_release_mmap_lock(nv);
    return NV_OK;
}

/* x86 caches are coherent with device DMA; Linux does this only on AArch64. */
void NV_API_CALL nv_flush_coherent_cpu_cache_range(nv_state_t *nv, NvU64 cpu_virtual, NvU64 size)
{
    (void)nv; (void)cpu_virtual; (void)size;
}

/* --- DMA ----------------------------------------------------------------------------------------------------- */

NvBool NV_API_CALL nv_requires_dma_remap(nv_state_t *nv)
{
    (void)nv;
    return NV_TRUE;  /* page arrays hold CPU physical addresses; bus addresses come from nv_dma_map_alloc */
}

void NV_API_CALL nv_set_dma_address_size(nv_state_t *nv, NvU32 phys_addr_bits)
{
    nv->dma_dev->addressable_range.limit = (phys_addr_bits >= 64) ? ~0ull : ((1ull << phys_addr_bits) - 1);
}

static NvBool addressable(nv_dma_device_t *d, NvU64 start, NvU64 size)
{
    NvU64 limit = start + size - 1;
    return start >= d->addressable_range.start && limit <= d->addressable_range.limit && limit >= start;
}

/* va_array comes in with CPU physical addresses and goes out with bus addresses; *priv is the allocation coming
 * in (or NULL) and the mapping going out. */
NV_STATUS NV_API_CALL nv_dma_map_alloc(nv_dma_device_t *dma_dev, NvU64 page_count, NvU64 *va_array, NvBool contig,
                                       NvBool bReadOnlyDeviceMap, void **priv)
{
    nvxnu_alloc_t *at = *priv;
    nvxnu_dma_map_t *m;
    NvU64 *phys, n = contig ? 1 : page_count, i;

    if (dma_dev == NULL || page_count == 0)
        return NV_ERR_INVALID_ARGUMENT;
    if (os_alloc_mem((void **)&phys, n * sizeof(NvU64)) != NV_OK)
        return NV_ERR_NO_MEMORY;
    for (i = 0; i < n; i++)
        phys[i] = (at != NULL && at->user) ? at->pages[i].phys : va_array[i];
    if (os_alloc_mem((void **)&m, sizeof(*m)) != NV_OK) {
        os_free_mem(phys);
        return NV_ERR_NO_MEMORY;
    }
    m->kpi = nvxnu_kpi_dma_map(dma_dev->os_device, phys, page_count, contig, bReadOnlyDeviceMap, va_array);
    os_free_mem(phys);
    if (m->kpi == NULL) {
        os_free_mem(m);
        return NV_ERR_OPERATING_SYSTEM;
    }
    for (i = 0; i < n; i++) {
        if (!addressable(dma_dev, va_array[i], contig ? page_count * PG : PG)) {
            nv_printf(NV_DBG_ERRORS, "NVRM: DMA address not in addressable range of device (0x%llx, 0x%llx-0x%llx)\n",
                      va_array[i], dma_dev->addressable_range.start, dma_dev->addressable_range.limit);
            nvxnu_kpi_dma_unmap(m->kpi);
            os_free_mem(m);
            return NV_ERR_INVALID_ADDRESS;
        }
    }
    *priv = m;
    return NV_OK;
}

NV_STATUS NV_API_CALL nv_dma_unmap_alloc(nv_dma_device_t *dma_dev, NvU64 page_count, NvU64 *va_array, void **priv)
{
    nvxnu_dma_map_t *m;

    (void)dma_dev; (void)page_count; (void)va_array;
    if (priv == NULL || *priv == NULL)
        return NV_ERR_NOT_SUPPORTED;
    m = *priv;
    nvxnu_kpi_dma_unmap(m->kpi);
    os_free_mem(m);
    *priv = NULL;
    return NV_OK;
}

/* Peer MMIO: Linux without dma_map_resource passes the address through, offset by the DMA window's start. */
NvBool NV_API_CALL nv_dma_is_map_resource_usable(nv_dma_device_t *dma_dev)
{
    (void)dma_dev;
    return NV_FALSE;
}

NV_STATUS NV_API_CALL nv_dma_map_mmio(nv_dma_device_t *dma_dev, NvU64 page_count, NvU64 *va)
{
    (void)page_count;
    if (va == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    *va = *va + dma_dev->addressable_range.start;
    return NV_OK;
}

void NV_API_CALL nv_dma_unmap_mmio(nv_dma_device_t *dma_dev, NvU64 page_count, NvU64 va)
{
    (void)dma_dev; (void)page_count; (void)va;
}

/* Linux syncs for the device only on AArch64; x86 DMA is cache-coherent. */
void NV_API_CALL nv_dma_cache_invalidate(nv_dma_device_t *dma_dev, void *priv)
{
    (void)dma_dev; (void)priv;
}

/* --- mapping physical ranges into the kernel ---------------------------------------------------------------- */

typedef struct nvxnu_kmap {
    struct nvxnu_kmap *next;
    void  *kva;
    void  *map;
} nvxnu_kmap_t;

static nvxnu_kmap_t *kmaps;
static void *kmaps_lock;

void *NV_API_CALL os_map_kernel_space(NvU64 start, NvU64 size_bytes, NvU32 mode)
{
    nvxnu_kmap_t *k;
    void *map = NULL, *kva;
    int cache;

    /* Linux refuses address 0 uncached or write-combined, and hands out its direct map (PAGE_OFFSET) for a cached
     * mapping of it. The RM asks for that on the primary VGA GPU: x86emu (vbioscall.c) maps the BIOS data area
     * {0, 0x5ff} cached, and RmInitAdapter fails without it (K1, first GPU open, 2026-12-04). macOS has no direct
     * map a kext may use, so a cached request for 0 is mapped like any other physical range. */
    if (start == 0 && mode != NV_MEMORY_CACHED) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_map_kernel_space: won't map address 0x%0llx UC!\n", start);
        return NULL;
    }
    if (!nvxnu_may_sleep()) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_map_kernel_space: can't map 0x%0llx, invalid context!\n", start);
        os_dbg_breakpoint();
        return NULL;
    }
    switch (mode) {
    case NV_MEMORY_CACHED:        cache = NVXNU_CACHE_WB; break;
    case NV_MEMORY_WRITECOMBINED: cache = rm_disable_iomap_wc() ? NVXNU_CACHE_UC : NVXNU_CACHE_WC; break;
    case NV_MEMORY_UNCACHED:      cache = NVXNU_CACHE_UC; break;
    default:
        nv_printf(NV_DBG_ERRORS, "NVRM: os_map_kernel_space: unsupported mode!\n");
        return NULL;
    }
    if (kmaps_lock == NULL && (kmaps_lock = nvxnu_kpi_spin_alloc()) == NULL)
        return NULL;
    if (os_alloc_mem((void **)&k, sizeof(*k)) != NV_OK)
        return NULL;
    kva = nvxnu_kpi_map_range(start, size_bytes, cache, &map);
    if (kva == NULL) {
        os_free_mem(k);
        return NULL;
    }
    k->kva = kva;
    k->map = map;
    nvxnu_kpi_spin_lock(kmaps_lock);
    k->next = kmaps;
    kmaps = k;
    nvxnu_kpi_spin_unlock(kmaps_lock);
    return kva;
}

void NV_API_CALL os_unmap_kernel_space(void *addr, NvU64 size_bytes)
{
    nvxnu_kmap_t **pp, *k = NULL;

    (void)size_bytes;
    if (addr == NULL || kmaps_lock == NULL)
        return;
    nvxnu_kpi_spin_lock(kmaps_lock);
    for (pp = &kmaps; *pp != NULL; pp = &(*pp)->next) {
        if ((*pp)->kva == addr) {
            k = *pp;
            *pp = k->next;
            break;
        }
    }
    nvxnu_kpi_spin_unlock(kmaps_lock);
    if (k == NULL) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_unmap_kernel_space: 0x%llx was not mapped by os_map_kernel_space\n",
                  (NvU64)(NvUPtr)addr);
        return;
    }
    nvxnu_kpi_unmap(k->map);
    os_free_mem(k);
}

/* Linux maps a protected (encrypted) device range only with confidential-computing page attributes; without them
 * it returns NULL, as here. */
void *NV_API_CALL os_map_device_paddr_range_protected(NvU64 phys_addr, NvU64 size)
{
    (void)phys_addr; (void)size;
    return NULL;
}
