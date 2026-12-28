/*
 * NVGDisplay (D1): what the NVIDIA side of the display layer offers the XNU side, with fixed C types only (the same
 * rule as kernel/xnu/include/nvxnu_glue.h, D-K19). The IOKit classes in kernel/display/xnu/kpi include this file and
 * Kernel.framework, never an NVIDIA header.
 *
 * SPDX-License-Identifier: GPL-3.0-only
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

/* The NVKMS/KAPI version this layer was built from (NV_VERSION_STRING), for the nub's nvg-kapi-version property. */
const char *nvgd_kapi_version(void);

/* D-D14: the firmware console back on screen through NVKMS's console restore (nvgd_console.c). Called from the
 * nub's start once its gpu_id is known; the work (open the GPU, grab and release modeset ownership) runs on the
 * console thread. Returns the state now: */
#define NVGD_CONSOLE_OFF      0   /* nvgd_console=0, or the module is not started */
#define NVGD_CONSOLE_PENDING  1   /* queued or running */
#define NVGD_CONSOLE_RESTORED 2   /* ownership released: NVKMS ran its console restore */
#define NVGD_CONSOLE_FAILED   3   /* allocateDevice or grabOwnership failed (logged) */
int nvgd_console_start(unsigned int gpu_id);
int nvgd_console_state(unsigned int gpu_id);

/* D-D15: every line the layer logs is also kept in a 32 KiB ring, for the nub's nvg-log property. init and fini at
 * kext start and stop; copy gives the newest bytes, NUL-terminated, and returns their count. */
void         nvgd_log_init(void);
void         nvgd_log_fini(void);
unsigned int nvgd_log_copy(char *buf, unsigned int size);

/* Counters for K1/D2 diagnostics. */
struct nvgd_stats {
    unsigned long long timers_queued;      /* items run on the NVKMS worker for timers */
    unsigned long long ref_timers_dropped; /* ref-ptr timers refused: pool empty or a delay was asked (D-D5) */
    unsigned long long rm_calls;           /* nvkms_call_rm */
    unsigned int       ref_pool_free;      /* free entries of the ref-ptr timer pool now */
    unsigned int       bar1_live;          /* BAR1 mappings held for NVGFramebuffer (nvg_display_mem_bar1) */
};
void nvgd_get_stats(struct nvgd_stats *s);

/* What NVGDisplayDevice hands NVGFramebuffer through callPlatformFunction("nvgDisplayPointers", false, &p, 0, 0, 0)
 * (D-D12): NVGFramebuffer lives in the auxiliary kernel collection, built in the normal boot where NVGDisplay (only
 * injected from the USB stick) does not exist, so it cannot link against NVGDisplay's symbols. The caller sets abi;
 * only NVGD_DISPLAY_PTRS_ABI is answered. Same layout as NVGFramebuffer's struct nvgd_display_ptrs; the pointers
 * are those functions (nvKmsKapiGetFunctionsTable, nvg_display_mem_bar1, nvg_display_mem_bar1_put), kept as
 * void * here so that the XNU side needs no NVIDIA header. They stay valid while the nub is attached: NVGDisplay
 * cannot unload while an NVGDisplayDevice exists. */
#define NVGD_DISPLAY_PTRS_ABI 1u
struct nvgd_display_ptrs {
    unsigned int abi;
    void        *get_functions_table;
    void        *mem_bar1;
    void        *mem_bar1_put;
};
/* 1 and *p filled when p->abi is NVGD_DISPLAY_PTRS_ABI, 0 otherwise (nothing written). */
int nvgd_display_ptrs_fill(struct nvgd_display_ptrs *p);

/* callPlatformFunction("nvgDisplayMemRM", false, struct nvgd_display_mem_rm *, 0, 0, 0): nvg_display_mem_rm for
 * NVGFramebuffer, which hands the handles to NVGAccelerator. Same layout as NVGFramebuffer's
 * struct nvgfb_display_mem_rm. 1 and the handles filled on success, 0 otherwise. */
struct nvgd_display_mem_rm {
    void        *device;
    void        *memory;
    unsigned int h_client, h_memory;
};
int nvgd_display_mem_rm_fill(struct nvgd_display_mem_rm *a);

/* callPlatformFunction("nvgDisplayFlipNotifier", false, struct nvgd_display_flip_notifier *, 0, 0, 0): the
 * notifier reader nvg_display_flip_notifier for NVGFramebuffer (same layout as its
 * struct nvgfb_display_flip_notifier). 1 and fn filled when abi is 1, 0 otherwise. */
#define NVGD_DISPLAY_FLIP_NOTIFIER_ABI 1u
struct nvgd_display_flip_notifier {
    unsigned int abi;
    void        *fn;
};
int nvgd_display_flip_notifier_fill(struct nvgd_display_flip_notifier *n);

#ifdef __cplusplus
}
#endif

#endif
