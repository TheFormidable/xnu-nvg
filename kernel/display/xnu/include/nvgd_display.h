/*
 * NVGDisplay: what the display layer offers NVGFramebuffer beyond the official KAPI (nvKmsKapiGetFunctionsTable,
 * declared by NVIDIA's nvkms-kapi.h). These take NVIDIA's KAPI types, so NVGFramebuffer includes nvkms-kapi.h
 * first, as nvidia-drm does on Linux.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NVGD_DISPLAY_H
#define NVGD_DISPLAY_H

#include "nvkms-kapi.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * BAR1 physical start and length of a vidmem allocation made through this device's KAPI (allocateMemory or
 * importMemory), for an aperture that a client outside the kernel reads and writes (WindowServer). It is what
 * nvidia-drm's __nv_drm_gem_nvkms_map does on Linux: mapMemory(NVKMS_KAPI_MAPPING_TYPE_USER) by NVKMS's own RM
 * client, which the RM (os.c osMapPciMemoryAreaUser, unchanged) answers with the bus address of the BAR1 window;
 * and, while the mapping lives, the GC6 blocker that KAPI asks USER mappings to hold (nvkms-kapi.c MapMemory).
 *
 * NV_FALSE, with nothing held, when an argument is NULL, the memory is not vidmem, the GPU has coherent memory and
 * the allocation is not physically contiguous (nvidia-drm refuses the same), the RM refuses the mapping (no BAR1
 * room, for example) or the table of live mappings (16) is full.
 *
 * Calls for the same memory share one mapping and count references: every NV_TRUE is matched by one
 * nvg_display_mem_bar1_put, and the last put comes before freeMemory of that memory. Thread context (it calls the
 * RM), never from a KAPI callback.
 */
NvBool nvg_display_mem_bar1(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory,
                            NvU64 *phys, NvU64 *len);
void   nvg_display_mem_bar1_put(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory);

/*
 * The RM handles behind KAPI memory: NVKMS's RM client for device and the memory's handle in that client, for a
 * kernel client that duplicates the allocation into its own RM client (NV04_DUP_OBJECT: NVGAccelerator presents
 * surfaces it renders into memory NVKMS allocated). Reads the two handles; no RM call, nothing held. The duplicate
 * must be freed before freeMemory. NV_FALSE when an argument is NULL or a handle is 0.
 */
/*
 * KAPI's completion notifier of the primary (or any) layer of head: the display writes it when a flip latches,
 * independently of the awaken interrupt that becomes FLIP_OCCURRED. the selected KAPI keeps two slots per layer and
 * resets them only at device allocation, and getFlipPendingStatus is not in its table, so NVGFramebuffer asks here.
 * op 0 (arm): reset the slot the next commit on (head, layer) will use; call before that commit. op 1 (query): 1 if
 * the slot of the last commit says finished (*ts its timestamp when valid, else 0), 0 if not. -1 for bad arguments
 * or no notifier surface. Reads device state only; the caller serialises it with its own commits.
 */
int nvg_display_flip_notifier(void *ctx, struct NvKmsKapiDevice *device, NvU32 head, NvU32 layer, int op, NvU64 *ts);

NvBool nvg_display_mem_rm(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory,
                          NvU32 *hClient, NvU32 *hMemory);

#ifdef __cplusplus
}
#endif

#endif
