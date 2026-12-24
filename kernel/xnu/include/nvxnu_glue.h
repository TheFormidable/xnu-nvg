/*
 * XNU layer for NVIDIA's RM (K0f): what the NVIDIA side gives the kext's XNU side (D-K17, the other direction of
 * nvxnu_kpi.h). Plain C types only, so the IOKit glue includes it without any NVIDIA header. Thread context.
 *
 * The order follows Linux's module and PCI driver (kernel-open/nvidia/nv.c, nv-pci.c; behaviour observed, not
 * copied): the module starts before any device is probed and stops after every device is removed; a device is
 * started (rm_init_adapter) at probe when init-on-probe applies, else on its first open, and stopped on its last
 * close or at removal.
 */
#ifndef NVXNU_GLUE_H
#define NVXNU_GLUE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Linux's errno values for the open and escape paths, which the user client turns into its own codes. */
#define NVXNU_EPERM   1
#define NVXNU_ENOENT  2
#define NVXNU_E2BIG   7
#define NVXNU_EIO     5
#define NVXNU_ENXIO   6
#define NVXNU_ENOMEM  12
#define NVXNU_EACCES  13
#define NVXNU_EFAULT  14
#define NVXNU_EAGAIN  11
#define NVXNU_ERANGE  34
#define NVXNU_EBUSY   16
#define NVXNU_ENODEV  19
#define NVXNU_EINVAL  22

int   nvxnu_module_start(void);  /* 0 ok, -1 failed (nothing left running) */
void  nvxnu_module_stop(void);   /* after every nvxnu_device_remove */

/* The kext matched os_device (its IOPCIDevice). A device handle, or NULL when the probe declines or fails. */
void *nvxnu_device_probe(void *os_device);
void  nvxnu_device_remove(void *device);  /* waits for its last close */
/* D-K42, at power-off or restart (XnuNvgRM::systemWillShutdown): as nv_pci_shutdown, the interrupt off and bus
 * mastering cleared, and, as the reference driver's NVRM, the firmware's BAR layout back. The RM keeps its state: nothing waits
 * for clients, which are still open when the system goes down. Never undone; the device is not used afterwards. */
void  nvxnu_device_shutdown(void *os_device, void *device);

/* System sleep (XnuNvgRM::setPowerState): RM standby with every VRAM allocation kept, and the wake. 0, or a
 * negative NVXNU_E* value (the GPU is then lost until a restart). RMT escapes wait from suspend to resume. */
int   nvxnu_device_suspend(void *device);
int   nvxnu_device_resume(void *device);
void  nvxnu_pm_enter(void);  /* around each RMT escape */
int   nvxnu_pm_enter_for(unsigned int ms);  /* NVGAccelerator: bounded; 1 inside, 0 still asleep */
unsigned int nvxnu_pm_epoch(void);          /* suspends so far */
/* around an RM call that adds or removes objects (alloc, free, a connection's cleanup): the ISR's unlocked display
 * path does not run meanwhile (K1 15-dic panic: kdispNotifyEvent walked a share being freed) */
void  nvxnu_isr_fence_enter(void);
void  nvxnu_isr_fence_exit(void);
void  nvxnu_pm_leave(void);

/* An RMT connection opens and closes its device; the control device is NULL. 0 or a negative NVXNU_E* value. */
int   nvxnu_device_open(void *device);
void  nvxnu_device_close(void *device);

/* RMT connections (K0f, third slice), what an open file of /dev/nvidiactl or /dev/nvidiaN is on Linux. A NULL
 * device is the control device. open returns the connection, or NULL with *err a negative NVXNU_E* value. */
#define NVXNU_RMT_MAX_ARG 16384  /* NV_ABSOLUTE_MAX_IOCTL_SIZE */
void *nvxnu_rmt_open(void *device, int *err);
void  nvxnu_rmt_close(void *conn);
int   nvxnu_rmt_index(void *conn);  /* R4: the index the RM knows the connection by (Linux's fd) */
/* R3: one escape on a kernel copy of its argument, exactly size bytes (at most NVXNU_RMT_MAX_ARG). The caller copies
 * the argument back to the process whatever the result. 0 or a negative NVXNU_E* value. */
int   nvxnu_rmt_ioctl(void *conn, unsigned int escape, void *arg, unsigned int size);
/* R7: 0 an event is queued, 1 interrupted, 2 timed out. */
int   nvxnu_rmt_event_wait(void *conn, unsigned long long timeout_ns);
/* Close: every event wait on the connection returns 1 (interrupted) now and from then on. */
void  nvxnu_rmt_cancel_waits(void *conn);

/* R5 (K0f, fourth slice): what the connection's latest NV_ESC_RM_MAP_MEMORY asked to map, as Linux's mmap of that
 * file takes it: physical ranges (BAR memory on a GPU connection, the allocation's pages on a control one), their
 * cache mode (nvxnu_kpi.h's NVXNU_CACHE_*), and whether the mapping is read-only. length is the page-rounded size
 * the process maps. The map holds what it maps until nvxnu_rmt_map_put. NULL with *err a negative NVXNU_E* value. */
struct nvxnu_map_range {
    unsigned long long phys;
    unsigned long long size;
};
struct nvxnu_map {
    int                     cache;
    int                     read_only;
    unsigned int            count;
    struct nvxnu_map_range *ranges;
    void                   *hold;   /* the layer's own */
    /* System memory the layer allocated in one piece (nvxnu_kpi_mem_alloc): that memory itself, mapped at mem_offset,
     * instead of count ranges of physical pages (K1 boot 12: a physical mapping is filled a page at a time, ~0.72 ms
     * per MiB, and could not take more than 16 MiB of scattered pages). NULL: map the ranges. */
    void                   *mem;
    unsigned long long      mem_offset;
};
struct nvxnu_map *nvxnu_rmt_map_get(void *conn, unsigned long long length, int *err);
/* When the task mapping of map->mem fails: the same length of the allocation as ranges of physical pages instead
 * (map->mem becomes NULL). 0, or -NVXNU_* with map unchanged. */
int   nvxnu_rmt_map_ranges(struct nvxnu_map *map, unsigned long long length);
void  nvxnu_rmt_map_put(struct nvxnu_map *map);

/* NVGAccelerator's table (include/nvg_rm_ptrs.h, A3 items 0, 1 and 3): the IOKit glue fills it from these. The RMT
 * user client names the task that opened each connection; the layer tracks the RM clients each connection
 * allocates. */
struct nvg_rm_ptrs;
void  nvxnu_rmt_set_owner(void *conn, void *task);
int   nvxnu_rmt_ptrs_fill(struct nvg_rm_ptrs *p);  /* 0, -NVXNU_EINVAL (other abi), -NVXNU_ERANGE (too small) */

/* K-UVM §10: the layer's own copy of every message nvxnu_kpi_log prints (RM, ukc, nvidia-uvm), for the service's
 * xnvg-log property. put: any context, called by nvxnu_kpi_log. copy: the oldest-first text, NUL-terminated (the
 * newest size - 1 bytes when it does not fit); returns its length. */
#define NVXNU_LOG_RING 65536u
void  nvxnu_log_ring_put(const char *text);
unsigned int nvxnu_log_ring_copy(char *buf, unsigned int size);
/* Xids the RM printed (count, last number and its uptime) and log lines kept from IOLog by the pacing */
void nvxnu_log_xid(unsigned long long *total, unsigned int *last, unsigned long long *last_ns, unsigned long long *dropped);
/* wired system memory the RM holds (nv_alloc_pages): total and peak; owner i < 64: its pid and bytes, 0 = past the table */
void nvxnu_vm_usage(unsigned long long *bytes, unsigned long long *peak);
int nvxnu_vm_owner(unsigned int i, unsigned int *pid, unsigned long long *bytes);

#ifdef __cplusplus
}
#endif

#endif
