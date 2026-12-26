/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: the kernel configuration nvidia-uvm sees on XNU. Only what ukc really provides is on; every feature XNU lacks
 * is off, so NVIDIA's code takes the path it takes on a Linux kernel built without it (U0 lists the CONFIG_ options
 * nvidia-uvm and common/inc test). */
#ifndef UKC_GENERATED_AUTOCONF_H
#define UKC_GENERATED_AUTOCONF_H
#define CONFIG_X86 1
#define CONFIG_X86_64 1
#define CONFIG_64BIT 1
#define CONFIG_MMU 1
#define CONFIG_SMP 1
#define CONFIG_PCI 1
/* on, but not mounted anywhere: nvidia-uvm 620.70.06 does not build without CONFIG_PROC_FS (uvm_perf_thrashing.c uses
 * UVM_DEFINE_SINGLE_PROCFS_FILE unconditionally), so ukc keeps a real in-kernel proc tree (src/ukc_procfs.c) that no
 * user process can read yet. */
#define CONFIG_PROC_FS 1
/* off: CONFIG_NUMA CONFIG_HMM_MIRROR CONFIG_DEVICE_PRIVATE CONFIG_ZONE_DEVICE CONFIG_MMU_NOTIFIER
 *      CONFIG_MIGRATE_VMA_HELPER CONFIG_DMA_SHARED_BUFFER CONFIG_IOMMU_SVA CONFIG_IOMMU_SVA_LIB
 *      CONFIG_PCI_P2PDMA CONFIG_PCI_IOV CONFIG_SWIOTLB CONFIG_XEN CONFIG_PARAVIRT CONFIG_ACPI CONFIG_OF CONFIG_PM
 *      CONFIG_HOTPLUG_CPU CONFIG_MEMCG CONFIG_VMAP_STACK CONFIG_KGDB CONFIG_KDB CONFIG_I2C CONFIG_VGA_ARB
 *      CONFIG_PREEMPT_NONE (XNU threads are preemptible) CONFIG_MODVERSIONS CONFIG_DEBUG_SHIRQ CONFIG_PROVE_RCU */
#endif
