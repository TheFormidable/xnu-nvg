/*
 * XNU layer for NVIDIA's RM (K0e): kernel memory, and the memory/string helpers of os-interface.h.
 *
 * Behaviour follows Linux's kernel-open/nvidia/os-interface.c (K0b §1 and §3), written from its observable
 * behaviour, not copied:
 *  - os_alloc_mem in thread context comes from the kernel heap and may block;
 *  - in atomic context (D-K12) XNU has no non-blocking heap, so it comes from a pool reserved at load time, and
 *    returns NV_ERR_NO_MEMORY when the pool is exhausted or the block is too big, never blocks (K0b §3);
 *  - os_free_mem knows where each block came from through a hidden header, as Linux hides the size;
 *  - a heap block freed in atomic context is queued and returned to the heap from the next thread-context call;
 *  - a class of the pool that runs low (a quarter of its first arena left) gets another arena from the next
 *    thread-context call, up to NVXNU_POOL_ARENAS, so a burst of interrupts (GSP, UVM) finds blocks as Linux's
 *    GFP_ATOMIC finds them in a slab that grows; the arenas go back at unload.
 */
#include "os-interface.h"
#include "nvxnu_internal.h"

#define NVXNU_MAGIC 0x4e56584du /* "NVXM" */

enum { ORIGIN_HEAP = 1, ORIGIN_POOL = 2 };

typedef struct nvxnu_hdr {
    NvU64 size;   /* bytes taken from the heap, or the pool class size, header included */
    NvU32 origin; /* ORIGIN_HEAP, or ORIGIN_POOL + class index */
    NvU32 magic;
} nvxnu_hdr;      /* 16 bytes: payloads stay 16-byte aligned */

typedef struct nvxnu_free_node { struct nvxnu_free_node *next; } nvxnu_free_node;

/* Atomic-context pool: four size classes, header included. 32 + 64 + 128 + 128 KiB reserved at load. */
#define NVXNU_POOL_CLASSES 4
static const NvU32 pool_block[NVXNU_POOL_CLASSES] = { 128, 512, 2048, 8192 };
static const NvU32 pool_count[NVXNU_POOL_CLASSES] = { 256, 128, 64, 16 };

#define NVXNU_POOL_ARENAS 8   /* per class: the one reserved at load and up to 7 grown (a class at most 8x its first size) */

static struct {
    void            *lock;                      /* kpi spin lock, taken with interrupts disabled */
    void            *arena[NVXNU_POOL_CLASSES][NVXNU_POOL_ARENAS];
    NvU32            narena[NVXNU_POOL_CLASSES];
    NvU32            nfree[NVXNU_POOL_CLASSES]; /* blocks on free[i] (under the lock; read without it as a hint) */
    nvxnu_free_node *free[NVXNU_POOL_CLASSES];  /* payload addresses, header in front */
    nvxnu_free_node *deferred;                  /* heap blocks freed in atomic context */
    struct nvxnu_counters c;
    int              ready;
} pool;

static NvU64 lock_pool(void)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    nvxnu_kpi_spin_lock(pool.lock);
    return (NvU64)prev;
}

static void unlock_pool(NvU64 prev)
{
    nvxnu_kpi_spin_unlock(pool.lock);
    nvxnu_kpi_set_interrupts((int)prev);
}

static void drain_deferred(void)
{
    nvxnu_free_node *list;
    NvU64 s;

    if (!pool.ready || pool.deferred == NULL)
        return;
    s = lock_pool();
    list = pool.deferred;
    pool.deferred = NULL;
    unlock_pool(s);
    while (list != NULL) {
        nvxnu_free_node *next = list->next;
        nvxnu_hdr *h = (nvxnu_hdr *)list - 1;
        h->magic = 0;
        nvxnu_kpi_free(h, h->size);
        list = next;
    }
}

/* the blocks of one arena of class i onto its free list (under the lock once the pool is ready) */
static void carve(NvU32 i, NvU8 *a)
{
    NvU32 j;

    for (j = 0; j < pool_count[i]; j++) {
        nvxnu_hdr *h = (nvxnu_hdr *)(a + (NvU64)j * pool_block[i]);
        nvxnu_free_node *n = (nvxnu_free_node *)(h + 1);
        h->size = pool_block[i];
        h->origin = ORIGIN_POOL + i;
        h->magic = 0;
        n->next = pool.free[i];
        pool.free[i] = n;
    }
    pool.nfree[i] += pool_count[i];
    pool.arena[i][pool.narena[i]++] = a;
}

/* Thread context: a class with a quarter of an arena or less free gets one more (it may block here, never in atomic). */
static void grow_low(void)
{
    NvU32 i;
    NvU64 s;

    for (i = 0; i < NVXNU_POOL_CLASSES; i++) {
        NvU8 *a;
        if (__atomic_load_n(&pool.nfree[i], __ATOMIC_RELAXED) > pool_count[i] / 4 ||
            __atomic_load_n(&pool.narena[i], __ATOMIC_RELAXED) >= NVXNU_POOL_ARENAS)
            continue;
        a = nvxnu_kpi_alloc((unsigned long long)pool_block[i] * pool_count[i]);
        if (a == NULL)
            return;
        s = lock_pool();
        if (pool.narena[i] < NVXNU_POOL_ARENAS && pool.nfree[i] <= pool_count[i] / 4) {
            carve(i, a);
            pool.c.pool_grows++;
            a = NULL;
        }
        unlock_pool(s);
        if (a != NULL)  /* another thread grew it meanwhile */
            nvxnu_kpi_free(a, (unsigned long long)pool_block[i] * pool_count[i]);
    }
}

int nvxnu_layer_init(void)
{
    NvU32 i;

    if (pool.ready)
        return 0;
    if (nvxnu_log_init() != 0)
        return -1;
    pool.lock = nvxnu_kpi_spin_alloc();
    if (pool.lock == NULL)
        return -1;
    for (i = 0; i < NVXNU_POOL_CLASSES; i++) {
        NvU8 *a = nvxnu_kpi_alloc((unsigned long long)pool_block[i] * pool_count[i]);
        if (a == NULL) {
            nvxnu_layer_fini();
            return -1;
        }
        carve(i, a);
    }
    pool.ready = 1;
    if (nvxnu_workq_init() != 0 || nvxnu_caps_init() != 0) {  /* needs the pool: the queue and its items come from os_alloc_mem */
        nvxnu_layer_fini();
        return -1;
    }
    return 0;
}

void nvxnu_layer_fini(void)
{
    NvU32 i;

    nvxnu_caps_fini();
    nvxnu_workq_fini();  /* runs what is still queued */
    drain_deferred();
    pool.ready = 0;
    for (i = 0; i < NVXNU_POOL_CLASSES; i++) {
        NvU32 k;
        for (k = 0; k < pool.narena[i]; k++) {
            nvxnu_kpi_free(pool.arena[i][k], (unsigned long long)pool_block[i] * pool_count[i]);
            pool.arena[i][k] = NULL;
        }
        pool.narena[i] = 0;
        pool.nfree[i] = 0;
        pool.free[i] = NULL;
    }
    if (pool.lock != NULL)
        nvxnu_kpi_spin_free(pool.lock);
    pool.lock = NULL;
}

void nvxnu_get_counters(struct nvxnu_counters *out)
{
    *out = pool.c;
}

static void *pool_alloc(NvU64 total)
{
    NvU32 i;
    NvU64 s;
    void *p = NULL;

    if (!pool.ready || total > pool_block[NVXNU_POOL_CLASSES - 1]) {
        pool.c.atomic_too_big++;
        return NULL;
    }
    s = lock_pool();
    for (i = 0; i < NVXNU_POOL_CLASSES && p == NULL; i++) {
        if (pool_block[i] < total || pool.free[i] == NULL)
            continue;
        p = pool.free[i];
        pool.free[i] = pool.free[i]->next;
        pool.nfree[i]--;
        ((nvxnu_hdr *)p - 1)->magic = NVXNU_MAGIC;
        pool.c.atomic_allocs++;
        pool.c.pool_in_use_bytes += pool_block[i];
        if (pool.c.pool_in_use_bytes > pool.c.pool_high_water_bytes)
            pool.c.pool_high_water_bytes = pool.c.pool_in_use_bytes;
    }
    if (p == NULL)
        pool.c.atomic_fail++;
    unlock_pool(s);
    return p;
}

static void *heap_alloc(NvU64 total)
{
    nvxnu_hdr *h = nvxnu_kpi_alloc(total);

    if (h == NULL) {
        pool.c.heap_fail++;
        return NULL;
    }
    h->size = total;
    h->origin = ORIGIN_HEAP;
    h->magic = NVXNU_MAGIC;
    pool.c.heap_allocs++;
    return h + 1;
}

/* Header + payload, and room for the free-list link when the payload is smaller than a pointer. */
static int block_size(NvU64 size, NvU64 *total)
{
    NvU64 t = size + sizeof(nvxnu_hdr);

    if (t < size)
        return -1;
    if (t < sizeof(nvxnu_hdr) + sizeof(nvxnu_free_node))
        t = sizeof(nvxnu_hdr) + sizeof(nvxnu_free_node);
    *total = t;
    return 0;
}

void *nvxnu_malloc(unsigned long long size)
{
    NvU64 total;

    if (block_size(size, &total) != 0)
        return NULL;
    if (!nvxnu_may_sleep())
        return pool_alloc(total);
    drain_deferred();
    grow_low();
    return heap_alloc(total);
}

void nvxnu_free(void *p)
{
    nvxnu_hdr *h;
    NvU64 s;

    if (p == NULL)
        return;
    h = (nvxnu_hdr *)p - 1;
    if (h->magic != NVXNU_MAGIC) {
        /* Not ours, or freed twice: leak it rather than corrupt the heap, and say so. */
        nvxnu_kpi_backtrace("NVRM-xnu: os_free_mem of an unknown or already freed block");
        return;
    }
    if (h->origin == ORIGIN_HEAP) {
        if (nvxnu_may_sleep()) {
            h->magic = 0;
            pool.c.heap_frees++;
            nvxnu_kpi_free(h, h->size);
            drain_deferred();
            return;
        }
        s = lock_pool();
        ((nvxnu_free_node *)p)->next = pool.deferred;
        pool.deferred = (nvxnu_free_node *)p;
        pool.c.heap_frees++;
        pool.c.deferred_frees++;
        unlock_pool(s);
        return;
    }
    if (h->origin >= ORIGIN_POOL && h->origin < ORIGIN_POOL + NVXNU_POOL_CLASSES) {
        NvU32 i = h->origin - ORIGIN_POOL;
        s = lock_pool();
        h->magic = 0;
        ((nvxnu_free_node *)p)->next = pool.free[i];
        pool.free[i] = (nvxnu_free_node *)p;
        pool.nfree[i]++;
        pool.c.pool_in_use_bytes -= pool_block[i];
        unlock_pool(s);
        return;
    }
    nvxnu_kpi_backtrace("NVRM-xnu: os_free_mem of a block with a corrupt header");
}

NV_STATUS NV_API_CALL os_alloc_mem(void **address, NvU64 size)
{
    if (address == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    *address = NULL;
    if (size + sizeof(nvxnu_hdr) < size)
        return NV_ERR_INVALID_ARGUMENT;
    *address = nvxnu_malloc(size);
    return (*address != NULL) ? NV_OK : NV_ERR_NO_MEMORY;
}

void NV_API_CALL os_free_mem(void *address)
{
    nvxnu_free(address);
}

/* --- memory and strings ---------------------------------------------------------------------------------- */
/* __builtin_mem* become calls to memcpy/memset/memcmp, which libkern exports (com.apple.kpi.libkern). */

void *NV_API_CALL os_mem_copy(void *dst, const void *src, NvU32 length)
{
    return __builtin_memcpy(dst, src, length);
}

void *NV_API_CALL os_mem_set(void *dst, NvU8 c, NvU32 length)
{
    return __builtin_memset(dst, (int)c, length);
}

NvS32 NV_API_CALL os_mem_cmp(const NvU8 *buf0, const NvU8 *buf1, NvU32 length)
{
    return __builtin_memcmp(buf0, buf1, length);
}

NvS32 NV_API_CALL os_string_compare(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (NvS32)(unsigned char)*a - (NvS32)(unsigned char)*b;
}

char *NV_API_CALL os_string_copy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++) != '\0')
        ;
    return dst;
}

NvU32 NV_API_CALL os_string_length(const char *str)
{
    const char *s = str;
    while (*s != '\0')
        s++;
    return (NvU32)(s - str);
}

static int digit_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

/* Linux's simple_strtoul: no whitespace or sign; base 0 picks 16 for "0x" followed by a hex digit, 8 for a
 * leading 0, else 10; base 16 skips an optional "0x"; stops at the first character that is not a digit. */
NvU32 NV_API_CALL os_strtoul(const char *str, char **endp, NvU32 base)
{
    unsigned long long v = 0;
    int is_0x = str[0] == '0' && (str[1] == 'x' || str[1] == 'X') && digit_value(str[2]) < 16;

    if (base == 0)
        base = is_0x ? 16 : (str[0] == '0' ? 8 : 10);
    if (base == 16 && is_0x)
        str += 2;
    while (digit_value(*str) < (int)base) {
        v = v * base + (unsigned long long)digit_value(*str);
        str++;
    }
    if (endp != NULL)
        *endp = (char *)str;
    return (NvU32)v;
}

/* --- page constants (Linux: PAGE_SIZE, NV_MAX_PAGE_ORDER) ------------------------------------------------- */
/* x86_64 macOS uses 4 KiB pages. os_max_page_size is the largest page the RM may count on, and it tries the largest
 * first. Linux says 4 MiB: its free lists go by size. XNU has none: for one page of 2 MiB it walks every page of the
 * machine and, when no run is free, collects its caches and walks them all twice more (vm_page_find_contiguous). On macOS
 * 26.7.5 with 32 GB, 3 h after boot, that is 0.37 s for each request and always in vain (k1alloc sys2m); each program
 * that opened CUDA paid for two (nvidia-uvm's push buffer: 2 MiB pages, then the RM's own default). 64 KiB runs are
 * found at once. */
NvU64 os_page_size     = 4096;
NvU64 os_max_page_size = 65536;
NvU64 os_page_mask     = ~(NvU64)(4096 - 1);
NvU8  os_page_shift    = 12;

NvBool NV_API_CALL os_is_administrator(void)
{
    return nvxnu_kpi_is_superuser() ? NV_TRUE : NV_FALSE;
}

NV_STATUS NV_API_CALL os_get_random_bytes(NvU8 *bytes, NvU16 numBytes)
{
    return nvxnu_kpi_random(bytes, numBytes) == 0 ? NV_OK : NV_ERR_NOT_READY;
}

/* Linux reports reclaimable slab and similar kernel memory. XNU has no KPI for it; 0 means "nothing to count on",
 * the conservative answer for the RM's sysmem estimates. To revisit in K1. */
NvU64 NV_API_CALL os_get_reclaimable_memory_usage(void)
{
    return 0;
}
