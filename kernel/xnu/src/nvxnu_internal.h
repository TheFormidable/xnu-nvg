/* XNU layer for NVIDIA's RM (K0e): what the NVIDIA-side files share. Includes NVIDIA headers, never XNU ones. */
#ifndef NVXNU_INTERNAL_H
#define NVXNU_INTERNAL_H

#include "nvxnu_kpi.h"
#include "nvxnu_stub.h"

/* Linux's NV_MAY_SLEEP(). D-K12 as refined in K0e: os_acquire_spinlock disables interrupts, so "a spin lock is
 * held" is already "interrupts disabled"; what XNU cannot tell us is "inside rm_isr on the workloop" (D-K13) and
 * "inside a timer callback", which Linux runs in softirq. The layer marks both on the thread. */
static inline int nvxnu_may_sleep(void)
{
    return !nvxnu_kpi_at_interrupt() && nvxnu_kpi_interrupts_enabled() && !nvxnu_kpi_thread_in_isr() &&
           !nvxnu_kpi_thread_in_atomic();
}

/* Linux's nv_in_hardirq(): where the RM's ISR delay limits apply (D-K13 runs rm_isr on the workloop). */
static inline int nvxnu_in_isr(void)
{
    return nvxnu_kpi_at_interrupt() || nvxnu_kpi_thread_in_isr();
}

/* Layer lifetime: called by the kext start/stop, thread context. nvxnu_layer_init returns 0 or -1. */
int  nvxnu_layer_init(void);
void nvxnu_layer_fini(void);
int  nvxnu_log_init(void);

/* Counters the kext exposes for K1 measurements (D-K13: does the RM allocate in atomic context in practice?). */
struct nvxnu_counters {
    unsigned long long heap_allocs, heap_frees, heap_fail;
    unsigned long long atomic_allocs, atomic_fail, atomic_too_big, deferred_frees;
    unsigned long long pool_in_use_bytes, pool_high_water_bytes;
    unsigned long long pool_grows;   /* arenas added from thread context when a class ran low (as GFP_ATOMIC draws on a heap that grows) */
};
void nvxnu_get_counters(struct nvxnu_counters *out);

/* Formatting and logging shared by the logging, fabric and stub files. */
int  nvxnu_vlogf(const char *prefix, const char *fmt, __builtin_va_list ap);
void nvxnu_logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Implemented in nvxnu_mem.c; used by the fabric helpers, which on Linux use kmalloc/kfree directly. */
void *nvxnu_malloc(unsigned long long size);
void  nvxnu_free(void *p);

/* Work queues (nvxnu_workq.c). The global queue lives from nvxnu_layer_init to nvxnu_layer_fini; a GPU makes its
 * own with nvxnu_workq_create. Thread context. */
struct os_work_queue;
typedef struct nvxnu_work {
    struct nvxnu_work *next;
    void             (*fn)(void *data);  /* NULL: an os_queue_work_item item */
    void              *data;
    int                pending;          /* queued and not yet taken off by the queue's thread */
} nvxnu_work_t;
struct os_work_queue *nvxnu_workq_create(void);
void nvxnu_workq_destroy(struct os_work_queue *q);
int  nvxnu_workq_init(void);
void nvxnu_workq_fini(void);
int  nvxnu_workq_schedule(struct os_work_queue *q, nvxnu_work_t *w);  /* 1 queued, 0 pending or stopping */

/* The RM capability tree's root (nvxnu_caps.c), made at layer start like Linux's at module load. */
int  nvxnu_caps_init(void);
void nvxnu_caps_fini(void);

/* The pages of an nv_alloc_pages allocation as physical ranges (consecutive pages merged), for a process mapping:
 * pages [first, first + count) of alloc. *n is the room in out on entry and the ranges written on return. Also gives
 * the allocation's cache mode (NVXNU_CACHE_*). NV_ERR_INVALID_LIMIT when the pages are out of range or out is too
 * small. nvxnu_vm.c. */
struct nvxnu_map_range;
NV_STATUS nvxnu_alloc_ranges(void *alloc, NvU64 first, NvU64 count, struct nvxnu_map_range *out, NvU32 *n, int *cache);
/* The one memory object (nvxnu_kpi_mem_alloc) that holds pages [first, first + count) of an nv_alloc_pages allocation,
 * with the byte offset of page first in it and the allocation's cache mode: when the allocation is a single piece
 * (physically contiguous, or one discontiguous run of 4 KiB pages). NULL when the pages are out of range or the
 * allocation has several pieces (pages larger than 4 KiB) or none. nvxnu_vm.c. */
void *nvxnu_alloc_memory(void *alloc, NvU64 first, NvU64 count, NvU64 *offset, int *cache);

/* Firmware profile generated from the exact pinned NVIDIA runfile used for this build. */
#ifndef NVXNU_FW_VERSION
#define NVXNU_FW_VERSION "620.85.02"
#endif
#ifndef NVXNU_FW_DIR
#define NVXNU_FW_DIR "/Library/Application Support/xnu-nvg/firmware/" NVXNU_FW_VERSION "/"
#endif
struct nvxnu_fw_file { const char *name; unsigned int size; const char *sha1; };
const struct nvxnu_fw_file *nvxnu_fw_lookup(const char *name);  /* NULL: not in NVIDIA's package */
int nvxnu_fw_matches(const struct nvxnu_fw_file *f, const void *data, unsigned int size);

/* Shared busy/sleep delay with Linux's nv_sleep_ms semantics. */
/* D-K31: Resizable BAR capability of one BAR (sizes: bit k = 2^k MiB). NV_FALSE when the card has none for it. */
unsigned char nvxnu_pci_rebar(void *h, unsigned int bar, unsigned int *sizes, unsigned int *current_log2_mb);
/* D-K32: resize BAR1 and place it at base (xnvgbar1) with the GPU's other prefetchable BARs, moving the upstream
 * bridge's prefetchable window. 1 placed (pi updated), 0 nothing to do, -1 refused (nothing written), -2 did not take
 * (old values written back). cpu_phys_bits 0: not checked. */
struct nvxnu_pci_info;
int nvxnu_pci_place_bar1(void *dev, void *bridge, struct nvxnu_pci_info *pi, unsigned long long base,
                         unsigned int cpu_phys_bits);
/* No xnvgbar1: a base for BAR1 out of the host bridge's _CRS (crs, len bytes; nvxnu_bar1_auto.h), or 0 when there is
 * no window, no free slot or nothing larger to give BAR1. Writes nothing. */
unsigned long long nvxnu_pci_bar1_auto_base(void *dev, const struct nvxnu_pci_info *pi, const unsigned char *crs,
                                            unsigned int len, unsigned int cpu_phys_bits);
unsigned long long nvxnu_pci_bar1_translate(void *h, unsigned long long phys);  /* D-K32: console after a move */
int nvxnu_pci_bar1_console_follow(void *h);
int nvxnu_pci_bar1_after_wake(void *h);  /* after system sleep: the placement back where it differs */
int nvxnu_pci_bar1_undo(void *h);  /* D-K42: the firmware's BAR layout back, bus mastering off (shutdown) */  /* D-K34: the platform's console follows the moved BAR1 */
int nvxnu_sleep_ms(unsigned int ms);  /* 0 ok, -1 over the ISR limit */

#endif
