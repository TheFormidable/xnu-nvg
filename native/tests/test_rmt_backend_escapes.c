/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Every RM escape native/nvrm_backend.c sends through selector 1, with the struct it sends, must pass the adapter
 * allowlist (rmt_escape_entry), or the switch of nvrm_backend.c to the adapter would refuse a call that works
 * today. SURF_VRAM/SURF_DIRTY are NVRM's own escapes, not Linux RM ioctls: they belong to RMT R9 (surface_share) and
 * are checked to be absent from the RM allowlist. Any host; no kernel.
 * Output: RMT_BACKEND_ESCAPES PASS calls=N failures=0. */
#include "../../include/rmt_abi.h"
#include "../vfd.h"
#include <stdio.h>

static int calls, failures;
#define ESC(escape, type) do { calls++; if (!rmt_escape_entry((escape), sizeof(type))) { failures++; \
    printf("FAIL %s escape %#x size %zu not on the allowlist\n", #type, (unsigned)(escape), sizeof(type)); } } while (0)

int main(void) {
    ESC(NVG_ESC_REGISTER_FD, struct nvg_rm_register);
    ESC(NVG_ESC_RM_ALLOC, struct nvg_rm_alloc);
    ESC(0x34, struct nvg_dup55);
    ESC(0x35, struct nvg_share57);
    ESC(NVG_ESC_ALLOC_MEMORY_FD, struct nvg_linux_alloc_mem);
    ESC(NVG_ESC_HEAP32, struct nvg_heap32);
    ESC(NVG_ESC_RM_CONTROL, struct nvg_rm_control);
    ESC(NVG_ESC_RM_FREE, struct nvg_rm_free);
    ESC(NVG_ESC_CHECK_VERSION, struct nvg_rm_version);
    ESC(NVG_ESC_CARD_INFO, struct nvg_rm_card);
    ESC(NVG_ESC_MAP, struct nvg_map_request);
    ESC(NVG_ESC_UNMAP, struct nvg_unmap_request);
    ESC(0x5e, struct nvg_linux_update_map);
    ESC(NVG_ESC_DMA_MAP, struct nvg_dma_map);
    ESC(NVG_ESC_DMA_UNMAP, struct nvg_dma_unmap);
    ESC(NVG_ESC_ALLOC_OS_EVENT, struct nvg_os_event);
    ESC(NVG_ESC_FREE_OS_EVENT, struct nvg_os_event);
    /* and what is not on the allowlist stays off: wrong escape, wrong size, too many cards */
    calls += 6;
    if (!rmt_escape_entry(210, 72) || rmt_escape_entry(210, 71) || !rmt_escape_entry(0x29, 16) || rmt_escape_entry(0x99, 16) ||
        !rmt_escape_entry(200, 72) || !rmt_escape_entry(200, 72 * 128) || rmt_escape_entry(200, 72 * 129) ||
        rmt_escape_entry(200, 0) || rmt_escape_entry(200, 100)) { failures++; printf("FAIL allowlist sizes\n"); }
    calls += 2;
    if (rmt_escape_entry(NVG_ESC_SURF_VRAM, sizeof(struct nvg_surf_share)) ||
        rmt_escape_entry(NVG_ESC_SURF_DIRTY, sizeof(struct nvg_surf_share))) {
        failures++; printf("FAIL surface share escapes must not be on the RM allowlist (they are RMT R9)\n");
    }
    printf("RMT_BACKEND_ESCAPES %s calls=%d failures=%d\n", failures ? "FAIL" : "PASS", calls, failures);
    return failures ? 1 : 0;
}
