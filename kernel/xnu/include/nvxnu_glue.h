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

/* Linux's errno values for the open path, which the user client turns into its own codes. */
#define NVXNU_EPERM   1
#define NVXNU_EIO     5
#define NVXNU_ENXIO   6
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

#ifdef __cplusplus
}
#endif

#endif
