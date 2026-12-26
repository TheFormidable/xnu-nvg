/* SPDX-License-Identifier: GPL-3.0-only
 *
 * RMT v1 allowlist: the Linux RM ioctls the in-process guest ABI accepts today (native/guest_entry.c,
 * nvg_guest_ioctl_abi), each with its exact argument size. Pure data; tests/test_rmt_table.c checks every row against the
 * ABI headers (rm_*.h) so the table cannot drift from what vfd really does.
 *
 * RM_CONTROL (0x2a) is one row here, but the controls it carries need their own allowlist by command. That list comes
 * from NVG_CONTROL traces of real runs (linux_ioctl_trace.c) and is not fixed yet: see metal/docs/04 §3.1. Controls whose
 * parameters embed user pointers (first one seen: NV0000 0x101 GET_BUILD_VERSION, from cuInit in group F's window P1)
 * need a typed entry that copies the pointed buffers with bounded sizes; they are never forwarded as raw pointers. */
#include "../include/rmt_abi.h"

#define R(req, size, kind, name) { UINT64_C(req), (uint32_t)((UINT64_C(req)) & 0xffu), size, kind, name }

const struct rmt_ioctl rmt_ioctls[] = {
    R(0xc0104629, 16,  RMT_IOCTL_RM, "RM_FREE (NVOS00)"),
    R(0xc020462a, 32,  RMT_IOCTL_RM, "RM_CONTROL (NVOS54)"),
    R(0xc020462b, 32,  RMT_IOCTL_RM, "RM_ALLOC (NVOS21)"),
    R(0xc030462b, 48,  RMT_IOCTL_RM, "RM_ALLOC (NVOS64)"),
    R(0xc0384627, 56,  RMT_IOCTL_RM, "ALLOC_MEMORY (NVOS02, fd)"),
    R(0xc01c4634, 28,  RMT_IOCTL_RM, "DUP_OBJECT (NVOS55)"),
    R(0xc0184635, 24,  RMT_IOCTL_RM, "SHARE (NVOS57)"),
    R(0xc0b8464a, 184, RMT_IOCTL_RM, "VID_HEAP_CONTROL (NVOS32, incl. ALLOC_OS_DESCRIPTOR)"),
    R(0xc038464e, 56,  RMT_IOCTL_RM, "MAP_MEMORY (NVOS33, fd)"),
    R(0xc020464f, 32,  RMT_IOCTL_RM, "UNMAP_MEMORY (NVOS34)"),
    R(0xc0384654, 56,  RMT_IOCTL_RM, "ALLOC_CONTEXT_DMA (NVOS39)"),
    R(0xc0404657, 64,  RMT_IOCTL_RM, "MAP_MEMORY_DMA (NVOS46)"),
    R(0xc0304658, 48,  RMT_IOCTL_RM, "UNMAP_MEMORY_DMA (NVOS47)"),
    R(0xc028465e, 40,  RMT_IOCTL_RM, "UPDATE_DEVICE_MAPPING_INFO (NVOS56)"),
    R(0xc00446c9, 4,   RMT_IOCTL_OS, "REGISTER_FD"),
    R(0xc01046ce, 16,  RMT_IOCTL_OS, "ALLOC_OS_EVENT"),
    R(0xc01046cf, 16,  RMT_IOCTL_OS, "FREE_OS_EVENT"),
    R(0xc04846d2, 72,  RMT_IOCTL_OS, "CHECK_VERSION_STR"),
    R(0xc08046d4, 128, RMT_IOCTL_OS, "ATTACH_GPUS_TO_FD"),
    R(0xc23046d7, 560, RMT_IOCTL_OS, "NUMA_INFO"),
    R(0xc00046c8, 72,  RMT_IOCTL_OS | RMT_IOCTL_VARIABLE, "CARD_INFO (n x 72)"),
};
const size_t rmt_ioctl_count = sizeof rmt_ioctls / sizeof rmt_ioctls[0];

#define RMT_CARD_MAX 128u  /* guest_entry.c accepts at most NVG_CARD_MAX entries; checked in the host test */

const struct rmt_ioctl *rmt_ioctl_find(uint64_t request)
{
    for (size_t i = 0; i < rmt_ioctl_count; i++) {
        const struct rmt_ioctl *e = &rmt_ioctls[i];
        if (e->kind & RMT_IOCTL_VARIABLE) {
            if ((request & ~UINT64_C(0x3fff0000)) == e->request) return e;
        } else if (request == e->request) {
            return e;
        }
    }
    return NULL;
}

int rmt_ioctl_allowed(uint64_t request)
{
    const struct rmt_ioctl *e = rmt_ioctl_find(request);
    if (!e) return 0;
    if (RMT_IOC_TYPE(request) != RMT_IOC_RM_TYPE || RMT_IOC_DIR(request) != 3u) return 0;
    uint32_t size = RMT_IOC_SIZE(request);
    if (e->kind & RMT_IOCTL_VARIABLE) return size && size % e->size == 0 && size / e->size <= RMT_CARD_MAX;
    return size == e->size;
}

const struct rmt_ioctl *rmt_escape_entry(uint32_t escape, size_t size) {
    for (size_t i = 0; i < rmt_ioctl_count; i++) {
        const struct rmt_ioctl *e = &rmt_ioctls[i];
        if (e->escape != escape) continue;
        if (e->kind & RMT_IOCTL_VARIABLE) {
            if (size && size % e->size == 0 && size / e->size <= 128) return e;
        } else if (size == e->size) {
            return e;
        }
    }
    return NULL;
}

