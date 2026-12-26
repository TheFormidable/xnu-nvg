/*
 * NVGFramebuffer: where the KAPI table and the scanout's physical address come from.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGDisplay is the sole provider: the official NVIDIA KAPI from the selected OGKM release over NVGRM,
 * plus our reference-counted BAR1 mapping contract. The provider nub is
 * NVGDisplayDevice, a child of XnuNvgRM.
 */
#ifndef NVGFB_PROVIDER_H
#define NVGFB_PROVIDER_H

#ifdef __cplusplus
extern "C" {
#endif
#include "nvkms-kapi.h"

#define NVGFB_PROVIDER_CLASS        "NVGDisplayDevice"
#define NVGFB_DISPLAY_ABI           1u
/*
 * NVGDisplay's entry points come through the nub, not through the linker (agreed with NVGDisplay, 2026-12-04).
 * OpenCore injects only into the boot kernel collection, and IOGraphicsFamily lives only in the system one, so
 * NVGFramebuffer must sit in the auxiliary collection (/Library/Extensions). That collection is built on the normal
 * boot, where NVGDisplay (injected from the USB stick) does not exist: a link dependency on it would break the build
 * of the whole auxiliary collection. NVGDisplayDevice answers callPlatformFunction("nvgDisplayPointers", false,
 * &ptrs, 0, 0, 0) with kIOReturnSuccess only when ptrs.abi == NVGFB_DISPLAY_ABI.
 *
 *  - get_functions_table: nvKmsKapiGetFunctionsTable, the official entry point (nvidia-modeset-linux.c on Linux).
 *  - mem_bar1 (kernel/display/xnu/include/nvgd_display.h, PR #27): BAR1 physical start and length of a vidmem
 *    allocation made through KAPI. It maps the memory as nvidia-drm does (mapMemory USER through NVKMS's RM client,
 *    which returns the BAR1 bus address) and holds the GC6 block KAPI requires while the mapping lives; calls on the
 *    same memory share one refcounted mapping (16 live at most). NV_FALSE for sysmem, non-contiguous memory on a
 *    coherent GPU, an RM refusal or a full table. Every NV_TRUE needs one mem_bar1_put, the last one before
 *    freeMemory. Thread context only, never from a KAPI callback.
 */
#define NVGFB_DISPLAY_PTRS_FN       "nvgDisplayPointers"
struct nvgfb_display_ptrs {
    unsigned int abi;
    NvBool (*get_functions_table)(struct NvKmsKapiFunctionsTable *table);
    NvBool (*mem_bar1)(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory, NvU64 *phys, NvU64 *len);
    void   (*mem_bar1_put)(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory);
};

/* A separate function, so that the pointers' ABI does not change (agreed with the NVGA flips thread, 2026-12-05):
 * NVGDisplayDevice answers callPlatformFunction("nvgDisplayMemRM", false, &a, 0, 0, 0) with kIOReturnSuccess and
 * a.h_client = NVKMS's RM client of device, a.h_memory = memory's handle in it; kIOReturnBadArgument for NULLs.
 * An NVGDisplay without it answers kIOReturnUnsupported (IOService's default). */
/* K1 boot 15 (an accepted flip never reported done; the selected OGKM KAPI has no getFlipPendingStatus implementation): NVGDisplayDevice
 * answers callPlatformFunction("nvgDisplayFlipNotifier", false, &n, 0, 0, 0) with n.fn = its reader of KAPI's
 * per-layer completion notifiers, int fn(void *ctx, NvKmsKapiDevice *, head, layer, op, NvU64 *ts) as
 * nvgfb_notif_fn (nvgfb_core.h). Unsupported from an NVGDisplay without it: flips then rely on FLIP_OCCURRED. */
#define NVGFB_DISPLAY_FLIP_NOTIFIER_FN  "nvgDisplayFlipNotifier"
#define NVGFB_DISPLAY_FLIP_NOTIFIER_ABI 1u
struct nvgfb_display_flip_notifier {
    unsigned int abi;
    void        *fn;
};
#define NVGFB_DISPLAY_MEMRM_FN      "nvgDisplayMemRM"
struct nvgfb_display_mem_rm {
    struct NvKmsKapiDevice *device;
    struct NvKmsKapiMemory *memory;
    NvU32 h_client, h_memory;
};

#ifdef __cplusplus
}
#endif
#endif
