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
#define NVXNU_EIO     5
#define NVXNU_ENXIO   6
#define NVXNU_ENOMEM  12
#define NVXNU_EACCES  13
#define NVXNU_EFAULT  14
#define NVXNU_EBUSY   16
#define NVXNU_ENODEV  19
#define NVXNU_EINVAL  22

int   nvxnu_module_start(void);  /* 0 ok, -1 failed (nothing left running) */
void  nvxnu_module_stop(void);   /* after every nvxnu_device_remove */

/* The kext matched os_device (its IOPCIDevice). A device handle, or NULL when the probe declines or fails. */
void *nvxnu_device_probe(void *os_device);
void  nvxnu_device_remove(void *device);  /* waits for its last close */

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

#ifdef __cplusplus
}
#endif

#endif
