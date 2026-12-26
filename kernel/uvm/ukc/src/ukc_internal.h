/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc implementation side: the ukc headers (what nvidia-uvm sees) plus the KPI ukc runs on. */
#ifndef UKC_INTERNAL_H
#define UKC_INTERNAL_H

#include <ukc/all.h>
#include "nvxnu_kpi.h"

/* What ukc needs that nvxnu_kpi.h does not offer yet. The host stand-in is kernel/uvm/ukc/host/ukc_kpi_host.c; the
 * XNU side is part of tramo U2 (kernel/docs/K-UVM-nvgrm.md, "ukc_kpi"). */
int  ukc_kpi_signal_pending(int fatal_only);       /* the calling thread's process has a (fatal) signal pending */
void ukc_kpi_on_each_cpu(void (*fn)(void *arg), void *arg);   /* fn on every CPU, interrupts off, returns after all */
void ukc_kpi_yield(void);
/* Storage for preempt_disable nesting of the current execution context, called with interrupts already off: per CPU
 * on XNU (nothing can move the thread then), per thread on the host stand-in. */
struct ukc_preempt_slot { int depth; int saved_irq; };
struct ukc_preempt_slot *ukc_kpi_preempt_slot(void);
/* A boot-arg as text (XNU: PE_parse_boot_arg_str): 1 when present, with its value NUL-terminated in buf ("1" for a
 * bare name), cut to size - 1 bytes; 0 when absent. */
int ukc_kpi_boot_arg(const char *name, char *buf, unsigned int size);

/* parking: a fixed table of KPI spin locks hashed by object address (src/ukc_sync.c) */
void *ukc_park_lock(const void *obj);              /* the bucket's lock, taken */
void  ukc_park_unlock(void *bucket);
/* sleep on event with the bucket held (dropped while asleep, retaken after); 0 woken, 1 interrupted, 2 timed out */
int   ukc_park_sleep(void *bucket, const void *event, int interruptible, u64 timeout_ns);
void  ukc_park_wake(const void *event, int one);   /* with the event's bucket held */
int   ukc_park_init(void);
void  ukc_park_exit(void);

int  ukc_sched_init(void);
void ukc_sched_exit(void);
int  ukc_slab_init(void);
void ukc_slab_exit(void);
int  ukc_page_init(void);
void ukc_page_exit(void);
int  ukc_cpu_init(void);
int  ukc_workqueue_init(void);
int  ukc_time_init(void);
void ukc_time_exit(void);
void ukc_workqueue_exit(void);
void ukc_file_exit(void);
void ukc_mm_exit(void);
struct vm_area_struct *ukc_find_vma(struct mm_struct *mm, unsigned long start, unsigned long end);   /* ukc_file.c */
void ukc_procfs_exit(void);
void ukc_dma_exit(void);

bool ukc_gfp_may_block(gfp_t gfp);
/* src/ukc_page.c, for ukc_dma.c and the tests */
struct page *ukc_alloc_contig(gfp_t gfp, unsigned int order, phys_addr_t phys_mask);
bool ukc_page_is_ours(const struct page *p);
bool ukc_page_range_contig(const struct page *p, size_t offset, size_t len);
long ukc_page_live_chunks(void);
long ukc_dma_live_mappings(void);
int  ukc_initialized(void);

#endif
