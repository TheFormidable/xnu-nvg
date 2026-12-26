/* COPY of kernel/nvgfb/include/nvgfb_export.h, branch claude/nvgfb-flip-cancel at 9fbc31f (PR #142), unchanged below this
 * comment. NVGAccelerator does not link against NVGFramebuffer: it asks the IOFramebuffer for the table
 * (NVGFB_EXPORT_PTRS_FN). Keep it byte-identical to the original; once both are in one tree, include the original. */
/*
 * NVGFramebuffer: kernel interface for NVGAccelerator (F3). Agreed with the NVGAccelerator thread, 2026-12-04.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Reach: either link (OSBundleLibraries com.theformidable.xnu-nvg.NVGFramebuffer) and call the functions below, or,
 * with no link dependency, ask the IOFramebuffer itself for the table (struct nvgfb_export_table, at the end; agreed
 * with the NVGA flips thread, 2026-12-05). All calls take the framebuffer's work loop gate; none may be called
 * from interrupt context or with a lock the framebuffer could need.
 *
 * Ownership: NVGFramebuffer owns the single NvKmsKapiDevice per GPU (grabOwnership + mode sets). NVGAccelerator
 * allocates scanout-capable memory on that device (table->allocateMemory) and passes the NvKmsKapiMemory here.
 * When the device goes away (framebuffer stop, GPU lost) the invalidate callback runs first; after it returns,
 * the device and every surface made from it are gone.
 */
#ifndef NVGFB_EXPORT_H
#define NVGFB_EXPORT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "nvkms-kapi.h"

#define NVGFB_EXPORT_ABI 1u

/* NULL until the framebuffer for gpu_id has opened its device. */
struct NvKmsKapiDevice *nvgfb_kapi_device(uint32_t gpu_id);
const struct NvKmsKapiFunctionsTable *nvgfb_kapi_table(void);

/* Called on the framebuffer work loop just before the device is closed. One registration (NVGAccelerator). */
int nvgfb_set_invalidate(void (*invalidate)(void *ctx, uint32_t gpu_id), void *ctx);

/* status: 0 on screen; < 0 abandoned (device closing). vblank_ns: timestamp of the vblank that latched it. */
typedef void (*nvgfb_export_done_fn)(void *ctx, uint32_t head, uint64_t vblank_ns, int status);

/*
 * Flip the primary layer of head to mem. format: enum NvKmsSurfaceMemoryFormat (nvkms-format.h);
 * layout: NvKmsSurfaceMemoryLayoutPitch only in v1. sem may be NULL (no wait); otherwise the display waits in
 * hardware until the semaphore at sem_index of that semaphore surface (importSemaphoreSurface) reaches value.
 * Returns 0 if NVKMS accepted the flip (done() will follow), else a positive enum nvgfb_status and done() is
 * not called. One flip in flight per head: a second one returns NVGFB_ERR_FLIP_BUSY.
 */
int nvgfb_flip(uint32_t head, struct NvKmsKapiMemory *mem, uint32_t width, uint32_t height, uint32_t pitch,
               uint32_t format, uint32_t layout, struct NvKmsKapiSemaphoreSurface *sem, uint64_t sem_index,
               uint64_t value, nvgfb_export_done_fn done, void *ctx);

/*
 * Stop waiting for the producer of the pending flip on head (K1 boot 15: a flip that never reported done). The
 * producer callback is unregistered and the display semaphore released, so the display latches the surface it
 * already has at the next vblank: unfinished pixels at worst, never freed memory. done() follows with status
 * NVGFB_DONE_CANCELLED (-2) when it latches. If nothing witnesses the latch within 120 vblanks, the flip is dropped
 * with done(-1) and its memory stays busy for nvgfb_forget until another flip (a return home) latches. 0 also when
 * nothing is pending; NVGFB_ERR_ARGS for another head. Then flip(head, NULL, ...) to go home.
 */
int nvgfb_cancel(uint32_t head);

/* mem == NULL: stop presenting. The head flips back to the framebuffer's own buffer (what WindowServer draws into)
 * in the current mode, which may differ from the one the external surfaces had; done() as for any flip. */

/* Before freeing mem: drops cached surfaces. Returns NVGFB_ERR_SURFACE_BUSY while it is on screen or pending. */
int nvgfb_forget(struct NvKmsKapiMemory *mem);

/*
 * The RM handles of KAPI memory, for NV04_DUP_OBJECT into the accelerator's own RM client: NVKMS's client and the
 * memory's handle in it. 0 or NVGFB_ERR_ARGS (no device, mem NULL), NVGFB_ERR_UNSUPPORTED (bridge build, or an
 * NVGDisplay without nvgDisplayMemRM). The dup must be freed before freeMemory of mem, after nvgfb_forget.
 */
int nvgfb_memory_rm(struct NvKmsKapiMemory *mem, uint32_t *h_client, uint32_t *h_memory);

/* The head being driven and its mode: what a surface must match for nvgfb_flip. pitch_align: pitch multiple in
 * bytes; primary_formats: bit n set when enum NvKmsSurfaceMemoryFormat n is accepted. NVGFB_ERR_ARGS when dark. */
int nvgfb_head_info(uint32_t *head, uint32_t *width, uint32_t *height, uint32_t *pitch_align, uint64_t *primary_formats);

/*
 * Without linking: fb->callPlatformFunction(OSSymbol NVGFB_EXPORT_PTRS_FN, false, &t, 0, 0, 0) on the framebuffer
 * (the IOFramebuffer behind the display pipe). The caller sets abi = NVGFB_EXPORT_TABLE_ABI and size = sizeof t;
 * NVGFramebuffer fills the rest and returns kIOReturnSuccess, or kIOReturnUnsupported (nothing written) when abi
 * or size differ. Any other IOFramebuffer answers unsupported too. gpu_id is the framebuffer's GPU. The pointers
 * stay valid while NVGFramebuffer is loaded (it is in the auxiliary collection and never unloads).
 */
#define NVGFB_EXPORT_PTRS_FN    "nvgfbExportPointers"
#define NVGFB_EXPORT_TABLE_ABI  2u
struct nvgfb_export_table {
    uint32_t abi, size;
    uint32_t gpu_id;
    struct NvKmsKapiDevice *(*kapi_device)(uint32_t gpu_id);
    const struct NvKmsKapiFunctionsTable *(*kapi_table)(void);
    int (*set_invalidate)(void (*invalidate)(void *ctx, uint32_t gpu_id), void *ctx);
    int (*flip)(uint32_t head, struct NvKmsKapiMemory *mem, uint32_t width, uint32_t height, uint32_t pitch,
                uint32_t format, uint32_t layout, struct NvKmsKapiSemaphoreSurface *sem, uint64_t sem_index,
                uint64_t value, nvgfb_export_done_fn done, void *ctx);
    int (*forget)(struct NvKmsKapiMemory *mem);
    int (*memory_rm)(struct NvKmsKapiMemory *mem, uint32_t *h_client, uint32_t *h_memory);
    int (*head_info)(uint32_t *head, uint32_t *width, uint32_t *height, uint32_t *pitch_align, uint64_t *primary_formats);
    /* Added after abi 2 shipped (K1 boot 15): a caller built without it passes the shorter size and gets the rest. */
    int (*cancel)(uint32_t head);
};
/* The size of the table as abi 2 first shipped (NVGA 0.5.x): still answered, without cancel. */
#define NVGFB_EXPORT_TABLE_SIZE_V2  offsetof(struct nvgfb_export_table, cancel)

#ifdef __cplusplus
}
#endif
#endif
