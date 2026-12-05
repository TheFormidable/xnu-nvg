/* SPDX-License-Identifier: Apache-2.0
 *
 * NVGA fase A3: the nvga core's backend on NVGRM (NVIDIA's RM 620.70.06 inside XnuNvgRM), through the nvgRmPointers
 * table (nvg_rm_ptrs.h, D-K24): NVGA's own kernel RM client, device and subdevice on the GPU of its PCI function;
 * video memory for IOSurface planes (NV01_MEMORY_LOCAL_USER, pitch); the RM share policy that lets a process's client
 * DUP that memory (the zero-copy grant, NVRMSurfShareEsc v2 path); ownership checks through NVGRM's connection
 * table; page-on/off through short-lived BAR1 kernel mappings, in chunks (the RTX 5050 here has a 64 MiB BAR1).
 *
 * Semaphore surfaces (A4 groundwork): a writer's entry is read the way nvidia-drm reads it (64-bit, or 32-bit with
 * the max-submitted word); waking on it without polling (REGISTER_WAITER) is A4. Export to a descriptor (A4) is
 * NVKMS KAPI's: an export into one of the process's RMT control connections, found by NVGRM's nv_get_file_private. Not
 * yet: flips (A5), which return NV_ERR_NOT_SUPPORTED and the caps say so. Plain C; no Apple header (the kext supplies the
 * system-memory side through struct nvga_rm_sys).
 */
#ifndef NVGA_RM_H
#define NVGA_RM_H

#include <stdint.h>
#include "nvga_core.h"
#include "nvg_rm_ptrs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_RM_CHUNK (16ull << 20)      /* largest BAR1 window one page-on/off step maps */
#define NVGA_RM_MAX_MEM 1024u            /* video-memory objects NVGA tracks at once      */
#define NVGA_RM_MAX_SEM 256u             /* semaphore-surface entries referenced at once  */

/* What the kext provides: the IOSurface's system-memory side, and its log. */
struct nvga_rm_sys {
    void *ctx;
    /* Copy `bytes` between the plane's system memory (sys_cookie, from offset `off`) and the mapped video memory
     * `va`: to_vram 1 copies system -> video. 0 on success. */
    uint32_t (*copy)(void *ctx, uint64_t sys_cookie, uint64_t off, volatile void *va, uint64_t bytes, int to_vram);
    void (*log)(void *ctx, const char *what, uint64_t a, uint64_t b);
    uint64_t (*now_ns)(void *ctx);
};

struct nvga_rm_mem {
    uint32_t handle;   /* 0: free slot */
    uint64_t bytes;
};

/* One writer's semaphore-surface entry, as NVKMS KAPI imports it (nvKmsKapiImportSemaphoreSurface): the surface
 * duplicated into NVGA's client, its memory referenced (NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY), and the page of the
 * entry mapped into the kernel. */
struct nvga_rm_sem {
    uint32_t h_surface;             /* 0: free slot                                                          */
    uint32_t h_mem, h_max;          /* the semaphore memory, and the max-submitted memory (32-bit semaphores) */
    uint64_t map, max_map;          /* kernel mappings of the entry's page (pLinearAddress as returned)       */
    uint32_t off, max_off;          /* the entry's byte offset inside those mappings                          */
    uint32_t index, refs;           /* the semaphore index, and the holds that share this entry (A5: one
                                     * sem_ref per timeline and index, so NVKMS imports it once)             */
};

struct nvga_rm {
    struct nvg_rm_ptrs ptrs;
    uint64_t rm_ops[16];            /* nvidia_modeset_rm_ops_t, opaque here (static_assert in nvga_rm.c) */
    void *sp;                       /* nvidia_modeset_stack_ptr */
    uint32_t gpu_id, device_instance;
    uint32_t h_client, h_device, h_subdevice;
    uint32_t next_handle;
    int gpu_open;
    struct nvga_rm_sys sys;
    struct nvga_rm_mem mem[NVGA_RM_MAX_MEM];
    uint32_t sem_stride, sem_max_off; /* NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT; stride 0: no support */
    struct nvga_rm_sem sem[NVGA_RM_MAX_SEM];
    uint32_t last_status;           /* last RM status, for the log and the caps of the user client */
};

/* Open NVGA's side of the RM for the GPU at that PCI location: version check of the rm ops, GPU open, client,
 * device, subdevice. 0 or the RM status that stopped it (everything already made is undone). */
uint32_t nvga_rm_open(struct nvga_rm *rm, const struct nvg_rm_ptrs *ptrs, uint32_t domain, uint32_t bus,
                      uint32_t slot, uint32_t function, const struct nvga_rm_sys *sys);
void     nvga_rm_close(struct nvga_rm *rm);
/* Fill the nvga core's backend with this RM (be->ctx = rm). */
void     nvga_rm_backend(struct nvga_rm *rm, struct nvga_backend *be);
/* Take another kernel client's video memory (h_client_src, h_src; `bytes` long) into NVGA's table: NV04_DUP_OBJECT
 * under NVGA's device. *handle then works with every backend entry (share, export_fd, copy, vram_free) as memory NVGA
 * allocated. NV_ERR_INSUFFICIENT_RESOURCES when the table is full; otherwise the RM's status (nothing kept on failure). */
uint32_t nvga_rm_adopt(struct nvga_rm *rm, uint32_t h_client_src, uint32_t h_src, uint64_t bytes, uint32_t *handle);

#ifdef __cplusplus
}
#endif

#endif
