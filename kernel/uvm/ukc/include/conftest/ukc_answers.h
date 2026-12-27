/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * ukc: NVIDIA's conftest answers for nvidia-uvm (and nv_uvm_interface.c) on XNU. NVIDIA's Kbuild generates these by
 * compiling probes against the target kernel; ukc writes them by hand, from what ukc implements:
 *  - API shapes are those of Linux 6.8, the kernel U0 measured nvidia-uvm against (kernel/inventory/
 *    ogkm-620.70.06-uvm-conftest-linux68.txt), because ukc implements the 6.8 signatures;
 *  - features XNU lacks are answered as absent (no define, or 0 for NV_IS_EXPORT_SYMBOL_*), as a Linux kernel
 *    without them would answer.
 * A name that is neither defined here nor listed as absent is an unknown answer: the gate compiles with -Werror=undef.
 */
#ifndef UKC_CONFTEST_ANSWERS_H
#define UKC_CONFTEST_ANSWERS_H

/* headers ukc provides */
#define NV_GENERATED_AUTOCONF_H_PRESENT
#define NV_GENERATED_COMPILE_H_PRESENT
#define NV_GENERATED_UTSRELEASE_H_PRESENT
#define NV_LINUX_STDARG_H_PRESENT
#define NV_LINUX_DMA_DIRECT_H_PRESENT
#define NV_LINUX_DMA_MAP_OPS_H_PRESENT
#define NV_LINUX_OF_GPIO_H_PRESENT        /* nv-linux.h then skips its gpio_device helper */
#define NV_ASM_SET_MEMORY_H_PRESENT
#define NV_ASM_PGTABLE_TYPES_H_PRESENT
/* absent headers: NV_ASM_SYSTEM_H_PRESENT NV_CXL_* NV_LINUX_INTERCONNECT_H_PRESENT NV_LINUX_SYSFB_H_PRESENT
 * NV_LINUX_DMA_RESV_H_PRESENT NV_LINUX_IOMMU_DMA_H_PRESENT NV_LINUX_CC_PLATFORM_H_PRESENT NV_XEN_IOEMU_H_PRESENT
 * NV_LINUX_SLUB_DEF_H_PRESENT NV_LINUX_NVHOST_* NV_LINUX_PLATFORM_TEGRA_* NV_SOC_TEGRA_* */

/* API shapes (Linux 6.8) that ukc implements */
#define NV_VM_FAULT_T_IS_PRESENT
#define NV_MM_HAS_MMAP_LOCK
#define NV_PIN_USER_PAGES_PRESENT
#define NV_PIN_USER_PAGES_REMOTE_PRESENT
#define NV_FOLL_LONGTERM_PRESENT
#define NV_HANDLE_MM_FAULT_HAS_PT_REGS_ARG
#define NV_VM_FLAGS_SET_PRESENT
#define NV_LIST_IS_FIRST_PRESENT
#define NV_SG_DMA_PAGE_ITER_PRESENT
#define NV_FOR_EACH_SGTABLE_DMA_PAGE_PRESENT
#define NV_SG_ALLOC_TABLE_FROM_PAGES_SEGMENT_PRESENT
#define NV_IOREMAP_CACHE_PRESENT
#define NV_IOREMAP_WC_PRESENT
#define NV_PROC_OPS_PRESENT
#define NV_PDE_DATA_LOWER_CASE_PRESENT
#define NV_KTIME_GET_RAW_TS64_PRESENT
#define NV_FOLIO_TEST_SWAPCACHE_PRESENT
#define NV_STRUCT_PAGE_HAS_ZONE_DEVICE_DATA
#define NV_IOMMU_IS_DMA_DOMAIN_PRESENT
#define NV_VMF_INSERT_PFN_PROT_PRESENT
#define NV_MODULE_IMPORT_NS_TAKES_CONSTANT
#define NV_HAS_ENUM_PIDTYPE_TGID
#define NV_IS_EXPORT_SYMBOL_PRESENT_timer_delete_sync 1
/* nv-linux.h requires one of these on x86: set_memory_uc is declared (ukc/absent.h) but not implemented, so any use
 * shows up in the gate's undefined list instead of silently doing nothing */
#define NV_SET_MEMORY_UC_PRESENT

/* absent on XNU: 0 for the numeric ones, no define for the others */
#define NV_IS_EXPORT_SYMBOL_PRESENT_int_active_memcg 0
#define NV_IS_EXPORT_SYMBOL_PRESENT_migrate_vma_setup 0
#define NV_IS_EXPORT_SYMBOL_PRESENT_make_device_exclusive 0
#define NV_IS_EXPORT_SYMBOL_PRESENT_swiotlb_dma_ops 0
#define NV_IS_EXPORT_SYMBOL_PRESENT_swiotlb_map_sg_attrs 0
#define NV_IS_EXPORT_SYMBOL_PRESENT___iowrite64_lo_hi 0
#define NV_IS_EXPORT_SYMBOL_PRESENT___platform_driver_register 0
#define NV_IS_EXPORT_SYMBOL_PRESENT_wait_for_device_probe 0
#define NV_IS_EXPORT_SYMBOL_GPL_dma_iova_try_alloc 0
#define NV_IS_EXPORT_SYMBOL_GPL_set_memory_decrypted 0
#define NV_IS_EXPORT_SYMBOL_GPL_set_memory_encrypted 0
#define NV_IS_EXPORT_SYMBOL_GPL___vma_start_write 0
/* absent: NV_MMU_INTERVAL_NOTIFIER NV_MMU_NOTIFIER_OPS_HAS_ARCH_INVALIDATE_SECONDARY_TLBS NV_MIGRATE_VMA_FLAGS_PRESENT
 * NV_MIGRATE_DEVICE_RANGE_PRESENT NV_MEMORY_DEVICE_COHERENT_PRESENT NV_GET_DEV_PAGEMAP_HAS_PGMAP_ARG
 * NV_MEMPOLICY_HAS_* NV_MPOL_PREFERRED_MANY_PRESENT NV_MM_PASID_DROP_PRESENT NV_IOASID_GET_PRESENT
 * NV_DMA_BUF_* NV_DEVM_ICC_GET_PRESENT NV_SET_PAGES_UC_PRESENT NV_CC_PLATFORM_PRESENT */

#endif
