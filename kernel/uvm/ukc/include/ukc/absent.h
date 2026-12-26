/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: Linux features XNU does not have, declared so NVIDIA's headers and inline helpers parse. ukc's conftest and
 * autoconf answer as a Linux kernel built without them (no CONFIG_HMM_MIRROR, CONFIG_NUMA, CONFIG_MMU_NOTIFIER,
 * CONFIG_PROC_FS, CONFIG_DMA_SHARED_BUFFER, CONFIG_IOMMU_SVA, CONFIG_ZONE_DEVICE, CONFIG_MEMCG), so nvidia-uvm takes
 * its own unsupported path. The functions that remain return what such a kernel returns (src/ukc_absent.c). */
#ifndef UKC_ABSENT_H
#define UKC_ABSENT_H

/* interrupts: NVGRM owns the GPU interrupt; nvidia-uvm only needs the types */
typedef enum irqreturn { IRQ_NONE = 0, IRQ_HANDLED = 1, IRQ_WAKE_THREAD = 2 } irqreturn_t;
#define IRQF_SHARED   0x00000080
#define IRQF_ONESHOT  0x00002000
typedef irqreturn_t (*irq_handler_t)(int irq, void *dev_id);

/* notifier chains */
struct notifier_block { int (*notifier_call)(struct notifier_block *, unsigned long, void *); struct notifier_block *next; int priority; };
#define NOTIFY_DONE 0x0000
#define NOTIFY_OK   0x0001

/* mmu notifier, HMM, migrate, ZONE_DEVICE: not on XNU */
struct mmu_notifier;
struct mmu_notifier_range;
struct mmu_interval_notifier;
struct mmu_notifier_ops;
struct hmm_range;
struct migrate_vma;
struct dev_pagemap_ops;
struct dev_pagemap { int type; const struct dev_pagemap_ops *ops; void *owner; };
enum memory_type { MEMORY_DEVICE_PRIVATE = 1, MEMORY_DEVICE_COHERENT, MEMORY_DEVICE_FS_DAX, MEMORY_DEVICE_GENERIC, MEMORY_DEVICE_PCI_P2PDMA };

/* IOMMU */
struct iommu_domain { unsigned int type; };
struct iommu_sva;
#define IOMMU_DOMAIN_IDENTITY 0x2
#define IOMMU_DOMAIN_DMA      0x5
static inline struct iommu_domain *iommu_get_domain_for_dev(struct device *d) { (void)d; return NULL; }
static inline bool iommu_is_dma_domain(struct iommu_domain *d) { (void)d; return false; }

/* dma-buf: not on XNU (CONFIG_DMA_SHARED_BUFFER off) */
struct dma_buf;
struct dma_buf_attachment;
struct dma_resv;

/* memory cgroups: off */
struct mem_cgroup;
struct mempolicy;

/* x86 page attributes: declared only. XNU sets cache attributes per mapping (nvxnu_kpi_map_*); if nvidia-uvm ever
 * calls one of these, the U1 gate lists it as undefined instead of ukc pretending it changed the attribute. */
int set_memory_uc(unsigned long addr, int numpages);
int set_memory_wb(unsigned long addr, int numpages);
int set_pages_uc(struct page *page, int numpages);
int set_pages_wb(struct page *page, int numpages);
void flush_tlb_all(void);

#endif
