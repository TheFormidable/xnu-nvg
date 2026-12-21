/*
 * XNU layer for NVIDIA's RM (K0e), D-K17: the narrow C interface between the two sides.
 *
 * The NVIDIA side (kernel/xnu/src, kernel/xnu/gen) includes only NVIDIA headers and this file. The XNU side
 * (kernel/xnu/kpi/nvxnu_kpi_xnu.c) includes only Kernel.framework and this file. kernel/xnu/host/nvxnu_kpi_host.c
 * implements the same interface with pthreads for the D-K14 conformance harness, which checks return codes only.
 *
 * Only fixed C types cross this line: no NVIDIA typedef, no XNU typedef. Locks and events are opaque pointers.
 */
#ifndef NVXNU_KPI_H
#define NVXNU_KPI_H

/* --- calling context (D-K12, refined in K0e-capa-xnu.md) --------------------------------------------------- */
int  nvxnu_kpi_at_interrupt(void);          /* primary interrupt context */
int  nvxnu_kpi_interrupts_enabled(void);
int  nvxnu_kpi_set_interrupts(int enable);  /* returns the previous state, 0 or 1 */
int  nvxnu_kpi_thread_in_isr(void);         /* the calling thread is inside rm_isr/rm_isr_bh (D-K13) */
void nvxnu_kpi_isr_enter(void);
void nvxnu_kpi_isr_exit(void);
int   nvxnu_kpi_isr_slot(void);  /* D-K38: 0..7 while the calling thread is inside rm_isr, -1 otherwise */
/* A thread-context section the RM must see as atomic, as Linux runs it in softirq (timer callbacks). */
int  nvxnu_kpi_thread_in_atomic(void);
void nvxnu_kpi_atomic_enter(void);
void nvxnu_kpi_atomic_exit(void);

/* --- kernel heap: thread context only, may block --------------------------------------------------------- */
void *nvxnu_kpi_alloc(unsigned long long size);  /* NULL when out of memory; not zeroed */
void  nvxnu_kpi_free(void *p, unsigned long long size);

/* --- spin locks: never block; holding one disables preemption. Callers that need it disable interrupts. ---- */
void *nvxnu_kpi_spin_alloc(void);
void  nvxnu_kpi_spin_free(void *lock);
void  nvxnu_kpi_spin_lock(void *lock);
int   nvxnu_kpi_spin_try(void *lock);           /* 1 when taken */
void  nvxnu_kpi_spin_unlock(void *lock);
/* Atomically drops the spin lock and sleeps on event, then retakes it before returning. Thread context with
 * interrupts enabled only. Returns 0 when woken, 1 when interrupted (only when interruptible). */
int   nvxnu_kpi_spin_sleep(void *lock, const void *event, int interruptible);
void  nvxnu_kpi_wakeup(const void *event, int one);
/* As nvxnu_kpi_spin_sleep with a relative timeout: 0 woken, 1 interrupted, 2 timed out. */
int   nvxnu_kpi_spin_sleep_timeout(void *lock, const void *event, int interruptible, unsigned long long timeout_ns);

/* --- one-shot timers: the callback runs on a kernel thread ------------------------------------------------- */
void *nvxnu_kpi_timer_alloc(void (*fn)(void *arg), void *arg);
void  nvxnu_kpi_timer_arm(void *timer, unsigned long long delay_ns);  /* re-arming replaces a pending shot */
void  nvxnu_kpi_timer_cancel_wait(void *timer);  /* cancels and waits for a running callback; not from it */
void  nvxnu_kpi_timer_free(void *timer);         /* after cancel_wait */

/* --- reader/writer locks: sleepable ----------------------------------------------------------------------- */
void *nvxnu_kpi_rw_alloc(void);
void  nvxnu_kpi_rw_free(void *lock);
void  nvxnu_kpi_rw_lock_shared(void *lock);
void  nvxnu_kpi_rw_lock_exclusive(void *lock);
int   nvxnu_kpi_rw_try_shared(void *lock);       /* 1 when taken */
int   nvxnu_kpi_rw_try_exclusive(void *lock);
void  nvxnu_kpi_rw_unlock_shared(void *lock);
void  nvxnu_kpi_rw_unlock_exclusive(void *lock);

/* --- time ------------------------------------------------------------------------------------------------- */
unsigned long long nvxnu_kpi_uptime_ns(void);          /* monotonic, does not stop counting while awake */
unsigned long long nvxnu_kpi_uptime_resolution_ns(void);
void nvxnu_kpi_wall_time(unsigned long long *sec, unsigned int *usec);
void nvxnu_kpi_spin_delay_us(unsigned int us);         /* busy wait, valid with interrupts disabled */
void nvxnu_kpi_sleep_ms(unsigned int ms);              /* thread context only */

/* --- CPU -------------------------------------------------------------------------------------------------- */
unsigned int nvxnu_kpi_cpu_count(void);
unsigned int nvxnu_kpi_cpu_number(void);
int  nvxnu_kpi_flush_cache_all(void);                  /* 0 done; -1 no way to do it on every CPU */
unsigned long long nvxnu_kpi_tsc_frequency_hz(void);   /* 0 when unknown */

/* --- logging and debugging -------------------------------------------------------------------------------- */
int  nvxnu_kpi_vsnprintf(char *buf, unsigned long size, const char *fmt, __builtin_va_list ap);
void nvxnu_kpi_log(const char *text);                  /* one complete message, any context */
void nvxnu_kpi_backtrace(const char *why);
void nvxnu_kpi_panic(const char *why) __attribute__((noreturn));

/* --- process and security --------------------------------------------------------------------------------- */
int  nvxnu_kpi_is_superuser(void);
unsigned int nvxnu_kpi_current_pid(void);
int  nvxnu_kpi_random(void *buf, unsigned int size);   /* 0 done, -1 not ready */
unsigned int nvxnu_kpi_euid(void);
/* the machine's RAM in bytes (hw.memsize), 0 if unknown */
unsigned long long nvxnu_kpi_ram_bytes(void);
#define NVXNU_PROC_EXITING 0x1u
#define NVXNU_PROC_KERNEL  0x2u
unsigned int nvxnu_kpi_process_flags(void);
void  nvxnu_kpi_process_name(char *buf, unsigned int len);   /* always NUL-terminated when len > 0 */
void *nvxnu_kpi_proc_ref(void);                              /* the calling process, referenced */
void  nvxnu_kpi_proc_rele(void *proc);
unsigned int nvxnu_kpi_proc_pid(void *proc);

/* --- user memory: the calling thread's address space -------------------------------------------------------- */
int  nvxnu_kpi_copyin(const void *user_src, void *kernel_dst, unsigned long long n);   /* 0 done, -1 fault */
int  nvxnu_kpi_copyout(const void *kernel_src, void *user_dst, unsigned long long n);  /* 0 done, -1 fault */
unsigned long long nvxnu_kpi_max_user_va(void);

/* --- memory for the GPU and mappings: thread context, may block ------------------------------------------------
 * cache: NVXNU_CACHE_WB (write-back), NVXNU_CACHE_UC (uncached), NVXNU_CACHE_WC (write-combined). */
#define NVXNU_CACHE_WB 0
#define NVXNU_CACHE_UC 1
#define NVXNU_CACHE_WC 2
/* Wired memory below phys_mask, mapped in the kernel with that cache mode: the handle, and *kva. contiguous: one
 * physically contiguous run aligned to align. The memory reads as zero: it is zeroed before the cache mode applies
 * (Linux: __GFP_ZERO, then set_memory_uc/wc), so callers never zero it through an uncached or write-combined
 * mapping (D-K40). NULL on failure. */
void *nvxnu_kpi_mem_alloc(unsigned long long size, unsigned long long align, int contiguous,
                          unsigned long long phys_mask, int cache, void **kva);
void  nvxnu_kpi_mem_free(void *mem);
int   nvxnu_kpi_mem_phys(void *mem, unsigned long long offset, unsigned long long *phys);  /* CPU physical; 0 ok */
/* The same, and in *run how many bytes from offset are physically contiguous within the memory: ask once per run,
 * not per page (D-K40). 0 ok. */
int   nvxnu_kpi_mem_phys_run(void *mem, unsigned long long offset, unsigned long long *phys, unsigned long long *run);
/* Physical pages (RAM or device) mapped virtually contiguous in the kernel: the address, and *map to unmap. */
void *nvxnu_kpi_map_pages(const unsigned long long *phys, unsigned int count, int cache, void **map);
void *nvxnu_kpi_map_ram_pages(const unsigned long long *phys, unsigned int count, int cache, void **map);   /* RAM: PTEs entered before return */
/* RAM pages mapped into the calling task at exactly addr, read/write, which must be free there (nvidia-uvm's mmap of a
 * semaphore pool: Linux's vm_insert_page per page under the guest's MAP_FIXED). The handle goes to nvxnu_kpi_unmap. */
/* nvidia-uvm's managed memory: single pages come and go in a range the process keeps reserved (inaccessible).
 * user_space_get: the calling task's address space, kept for those later calls from any thread; put drops it.
 * user_page_map: one RAM page at addr in that space, in place of what is there, read-only or read/write; a handle, or
 * NULL with addr unchanged. user_page_unmap: addr is an inaccessible reservation again, in one step (never a hole, never
 * a moment of access), and the handle is dropped. */
void *nvxnu_kpi_user_space_get(void);
void  nvxnu_kpi_user_space_put(void *space);
void *nvxnu_kpi_user_page_map(void *space, unsigned long long addr, unsigned long long phys, int writable);
void  nvxnu_kpi_user_page_unmap(void *space, unsigned long long addr, void *page);
void *nvxnu_kpi_map_user_pages_fixed(unsigned long long addr, const unsigned long long *phys, unsigned int count,
                                     int cache, void **map);
void *nvxnu_kpi_map_range(unsigned long long phys, unsigned long long size, int cache, void **map);
void  nvxnu_kpi_unmap(void *map);
/* K0f, R5: physical ranges (pairs of physical address and size, page-aligned) mapped into a task's address space
 * with that cache mode, read-only when asked: the handle, and *uaddr. NULL on failure. Unmap removes the mapping. */
void *nvxnu_kpi_map_user(void *task, const unsigned long long *phys_size_pairs, unsigned int count, int cache,
                         int read_only, unsigned long long *uaddr);
/* K1: bytes [offset, offset + length) of memory from nvxnu_kpi_mem_alloc mapped into a task through that memory's
 * own VM object, prefaulted from its wired pages, with that cache mode (the allocation's) and read-only when asked:
 * the handle for nvxnu_kpi_unmap_user, and *uaddr. NULL on failure. */
void *nvxnu_kpi_map_user_mem(void *task, void *mem, unsigned long long offset, unsigned long long length, int cache,
                             int read_only, unsigned long long *uaddr);
void  nvxnu_kpi_unmap_user(void *umap);
/* The calling task's pages, wired until unwired: a handle, NULL if any page is not mapped (or not writable). */
void *nvxnu_kpi_user_wire(unsigned long long uaddr, unsigned long long size, int write);
int   nvxnu_kpi_user_page_phys(void *wired, unsigned long long index, unsigned long long *phys);  /* 0 ok */
void  nvxnu_kpi_user_unwire(void *wired);
/* Device DMA through the platform's mapper when there is one (IODMACommand): per-page bus addresses (one when
 * contiguous) for physical pages. A handle, NULL on failure. */
void *nvxnu_kpi_dma_map(void *os_device, const unsigned long long *phys, unsigned long long count, int contiguous,
                        int read_only, unsigned long long *bus);
void  nvxnu_kpi_dma_unmap(void *dma);

/* --- PCI: a device handle is the XNU side's IOPCIDevice, retained until nvxnu_kpi_pci_release_all ---------- */
void *nvxnu_kpi_pci_find(unsigned int domain, unsigned int bus, unsigned int slot, unsigned int function,
                         unsigned short *vendor, unsigned short *device);   /* thread context; NULL if absent */
int   nvxnu_kpi_pci_cfg_read(void *dev, unsigned int offset, unsigned int size, unsigned int *value); /* 0 ok */
int   nvxnu_kpi_pci_cfg_write(void *dev, unsigned int offset, unsigned int size, unsigned int value);
void  nvxnu_kpi_pci_release_all(void);

/* K0f, the device the kext matched. A BAR slot as Linux's pci_resource: phys 0 and size 0 when unassigned, and for
 * the upper half of a 64-bit BAR. */
#define NVXNU_BAR_IO        0x1u
#define NVXNU_BAR_64        0x2u
#define NVXNU_BAR_PREFETCH  0x4u
struct nvxnu_pci_bar {
    unsigned long long phys;
    unsigned long long size;
    unsigned int       flags;
};
struct nvxnu_pci_info {
    unsigned int   domain, bus, slot, function;
    unsigned short vendor, device, subsystem_vendor, subsystem_device;
    unsigned int   class_code;      /* 24 bits: base class, subclass, programming interface */
    unsigned int   irq_line;        /* config 0x3c, 0 when none */
    int            has_msi, has_msix;
    struct nvxnu_pci_bar bar[6];
};
int   nvxnu_kpi_pci_info(void *os_device, struct nvxnu_pci_info *info);  /* thread context; 0 ok */
int   nvxnu_kpi_pci_enable(void *os_device);                  /* memory decoding on; 0 ok */
void  nvxnu_kpi_pci_set_master(void *os_device, int on);      /* bus mastering */
/* Publishes the RM's marketing name as the device's "model" (System Information, About This Mac). */
void  nvxnu_kpi_pci_set_model(void *os_device, const char *name);
/* A PCIe function level reset, as Linux's pcie_reset_flr between pci_save_state and pci_restore_state: waits for
 * pending transactions, sets Initiate FLR, waits 100 ms and until configuration space answers again, then restores
 * the saved configuration. 0 done; -1 the function has no FLR capability; -2 it did not come back within 1 s (the
 * configuration is restored anyway). Thread context, no interrupt attached. */
int   nvxnu_kpi_pci_flr(void *os_device);
/* D-K32: the PCI-to-PCI bridge (its IOPCIDevice) the device sits behind, NULL when none; and how many memory ranges
 * of other PCI devices overlap [base, base + size) (0: free). Thread context. */
void *nvxnu_kpi_pci_upstream_bridge(void *os_device);
int   nvxnu_kpi_pci_mem_in_use(void *os_device, unsigned long long base, unsigned long long size);
/* D-K35: after the layer moved a BAR, the device's IODeviceMemory entry for that BAR register (0x10 + 4 i) gets the
 * new range, as IOPCIFamily keeps it for the BARs it assigns. 1 replaced, 0 added (there was none) or left alone
 * (xnvgdevmem=0), -1 failed. */
int   nvxnu_kpi_pci_bar_range_set(void *os_device, unsigned int reg, unsigned long long phys, unsigned long long size);

/* --- interrupts (D-K13): the handler runs on the device's own work loop, a kernel thread, with the source masked
 * until it returns. Attach prefers one MSI vector when want_msi and the device has one, else the line interrupt;
 * NULL when neither exists. Attached disabled; disable waits for a running handler. Thread context. */
void *nvxnu_kpi_irq_attach(void *os_device, int want_msi, void (*handler)(void *arg), void *arg, int *is_msi);
void  nvxnu_kpi_irq_enable(void *irq);
void  nvxnu_kpi_irq_kick(void *irq);    /* the handler once, on its work loop (a set-aside interrupt) */
void  nvxnu_kpi_irq_disable(void *irq);
void  nvxnu_kpi_irq_detach(void *irq);  /* after disable */

/* --- kernel threads ------------------------------------------------------------------------------------------ */
int   nvxnu_kpi_thread_start(void (*fn)(void *arg), void *arg);  /* 0 started; the thread ends when fn returns */
unsigned long long nvxnu_kpi_thread_id(void);

/* --- platform -------------------------------------------------------------------------------------------------- */
int   nvxnu_kpi_is_notebook(void);          /* from the machine model the platform reports */
const char *nvxnu_kpi_os_version_string(void);
/* The boot console's linear framebuffer (EFI GOP), as the platform reports it: 1 and its physical base, size and
 * layout when there is one, else 0. */
int   nvxnu_kpi_boot_console(unsigned long long *phys, unsigned int *width, unsigned int *height,
                             unsigned int *depth, unsigned int *pitch);
/* D-K34/D-K36: when the console's physical base lies in [old_base, old_base + old_size): xnvgcons=1 (default) silences
 * the kernel console (kPEDisableScreen), xnvgcons=2 moves it by new_base - old_base (kPEBaseAddressChange),
 * xnvgcons=0 leaves it. 2 silenced, 1 moved, 0 not there or left, -1 the platform refused. */
int   nvxnu_kpi_console_rebase(unsigned long long old_base, unsigned long long old_size, unsigned long long new_base);
/* D-K41: with xnvgcons=1 (default) and the console's physical base in [base, base + size): quiet 1 silences the kernel
 * console (kPEDisableScreen) before BAR1 moves, quiet 0 gives it back (kPEEnableScreen) when nothing moved. 2 silenced,
 * 1 given back, 0 not there or another xnvgcons, -1 the platform refused. */
int   nvxnu_kpi_console_quiet(unsigned long long base, unsigned long long size, int quiet);
/* --- files on disk (K1, D-K20): read whole on a kernel thread of the layer's own, with the kernel's credentials, so
 * the calling process's sandbox plays no part. Thread context, may block. 0 ok, else a positive errno; EFBIG when the
 * file is larger than max. The bytes stay valid until nvxnu_kpi_file_release(handle). -------------------------- */
int   nvxnu_kpi_file_read(const char *path, unsigned long long max, const void **data, unsigned int *size,
                          void **handle);
void  nvxnu_kpi_file_release(void *handle);
/* The same lookup without reading: 0 and the file's size, or the errno vnode_open or vnode_getattr gave. */
int   nvxnu_kpi_file_stat(const char *path, unsigned int *size);
/* 1 during the first minutes after boot (NVXNU_BOOT_WINDOW_S on the XNU side), when the volume that holds the firmware
 * may not be mounted yet; 0 afterwards. */
int   nvxnu_kpi_booting(void);
void  nvxnu_kpi_sha1(const void *data, unsigned int size, unsigned char digest[20]);

/* --- K1 (D-K21): the boot-arg gate and the persistent breadcrumbs ------------------------------------------- */
/* xnvg=<level> in boot-args: 0 or absent, the kext stays inert (no module start, no match); 1, it claims the GPU
 * and probes it, and the GPU is initialised on the first open of a GPU connection, never during boot. */
int   nvxnu_kpi_k1_level(void);
/* NVGRM: the CPU's page attribute table (nvxnu_pat.h). Reads IA32_PAT on this CPU into *found (0 when it cannot be read;
 * the return is 0 then, 1 when it was read). With a table whose entry 6 is not write-combining (and
 * unless the boot-arg nvgpatwc=0 says otherwise: on by default since the K1 of 12-12), entry 6 is put back to WC on every
 * CPU (one change, the other seven entries untouched); *now is the table afterwards and *changed the CPUs that were
 * rewritten. With nvgpatwc=0 nothing is written. */
int   nvxnu_kpi_pat(unsigned long long *found, unsigned long long *now, int *changed);
/* xnvgflr=1 (D-K25): reset the GPU function after a start that failed. Read only when xnvg is 1 or more. */
int   nvxnu_kpi_k1_flr_on_failure(void);
/* D-K32: xnvgbar1=<base> (K1 boots only): where BAR1 is placed after its resize; 0 when not given. */
unsigned long long nvxnu_kpi_k1_bar1_base(void);
/* 1 when BAR1's place is to be found from the host bridge's _CRS: a K1 boot (xnvg>=1) with no xnvgbar1 at all
 * (xnvgbar1=0 turns placement off). */
int   nvxnu_kpi_k1_bar1_auto(void);
/* The _CRS resource template of the ACPI host bridge above os_device, copied to buf (at most cap bytes): its length,
 * or -1 when there is no ACPI node or the method fails. */
int   nvxnu_kpi_host_crs(void *os_device, unsigned char *buf, unsigned int cap);
/* System sleep (XnuNvgRM::setPowerState, RM standby/resume): on for K1 boots unless xnvgpm=0. */
int   nvxnu_kpi_pm_enabled(void);
/* Pageable kernel memory for the RM's temporary file (VRAM saved over sleep); NULL when out of memory. */
void *nvxnu_kpi_pageable_alloc(unsigned long long size);
void  nvxnu_kpi_pageable_free(void *p, unsigned long long size);
/* The CPU's physical address width (CPUID 0x80000008), 0 when unknown. */
unsigned int nvxnu_kpi_cpu_phys_bits(void);
/* One step reached: logged, kept as the service's "xnvg-crumb" property and, with xnvgcrumb=1, written to NVRAM
 * (xnvg-crumb) and synced at once, so the last step before a hang survives the reset. Thread context. */
void  nvxnu_kpi_crumb(const char *stage, long long value);

/* --- configuration ---------------------------------------------------------------------------------------- */
int  nvxnu_kpi_boot_arg(const char *name, char *buf, unsigned int size);  /* 1 when present */
int  nvxnu_kpi_boot_int(const char *name, int dflt);  /* a numeric boot-arg, dflt when absent */
void nvxnu_kpi_os_version(unsigned int *major, unsigned int *minor, unsigned int *build);

#endif
