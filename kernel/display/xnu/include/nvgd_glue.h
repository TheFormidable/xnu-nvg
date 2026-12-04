/*
 * NVGDisplay (D1): what the NVIDIA side of the display layer offers the XNU side, with fixed C types only (the same
 * rule as kernel/xnu/include/nvxnu_glue.h, D-K19). The IOKit classes in kernel/display/xnu/kpi include this file and
 * Kernel.framework, never an NVIDIA header.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef NVGD_GLUE_H
#define NVGD_GLUE_H

#ifdef __cplusplus
extern "C" {
#endif

/* nvkms_init / nvkms_exit of nvidia-modeset-linux.c without the character device, procfs and the config file
 * (D-D6). Thread context. 0, or a negative errno-style value with nothing left running. */
int  nvgd_module_start(void);
void nvgd_module_stop(void);   /* after every NVGDisplayDevice has stopped */

/* The gpu_id NVGRM's enumerate_gpus reports for the GPU whose os_device_ptr (the IOPCIDevice) is os_device:
 * 1 and *gpu_id when listed, 0 when not. Thread context. */
int  nvgd_gpu_id_for_os_device(void *os_device, unsigned int *gpu_id);

/* The NVKMS/KAPI version this layer was built from ("620.70.06"), for the nub's nvg-kapi-version property. */
const char *nvgd_kapi_version(void);

/* Counters for K1/D2 diagnostics. */
struct nvgd_stats {
    unsigned long long timers_queued;      /* items run on the NVKMS worker for timers */
    unsigned long long ref_timers_dropped; /* ref-ptr timers refused: pool empty or a delay was asked (D-D5) */
    unsigned long long rm_calls;           /* nvkms_call_rm */
    unsigned int       ref_pool_free;      /* free entries of the ref-ptr timer pool now */
    unsigned int       bar1_live;          /* BAR1 mappings held for NVGFramebuffer (nvg_display_mem_bar1) */
};
void nvgd_get_stats(struct nvgd_stats *s);

#ifdef __cplusplus
}
#endif

#endif
