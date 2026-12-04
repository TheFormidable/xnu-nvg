/*
 * NVGFramebuffer: kernel interface for NVGAccelerator (F3). Agreed with the NVGAccelerator thread, 2026-12-04.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Link: OSBundleLibraries com.theformidable.xnu-nvg.NVGFramebuffer. All calls take the framebuffer's work loop
 * gate; none may be called from interrupt context or with a lock the framebuffer could need.
 *
 * Ownership: NVGFramebuffer owns the single NvKmsKapiDevice per GPU (grabOwnership + mode sets). NVGAccelerator
 * allocates scanout-capable memory on that device (table->allocateMemory) and passes the NvKmsKapiMemory here.
 * When the device goes away (framebuffer stop, GPU lost) the invalidate callback runs first; after it returns,
 * the device and every surface made from it are gone.
 */
#ifndef NVGFB_EXPORT_H
#define NVGFB_EXPORT_H

#include <stdint.h>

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

/* Before freeing mem: drops cached surfaces. Returns NVGFB_ERR_SURFACE_BUSY while it is on screen or pending. */
int nvgfb_forget(struct NvKmsKapiMemory *mem);

#ifdef __cplusplus
}
#endif
#endif
