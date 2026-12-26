/*
 * NVGRM's entry points for kexts that cannot link against XnuNvgRM (NVGAccelerator lives in the auxiliary kernel
 * collection, its libraries are in the System KC, and OpenCore injects XnuNvgRM into the Boot KC only). They ask the
 * XnuNvgRM service for this table, as NVGFramebuffer asks NVGDisplay's nub for nvgDisplayPointers (D-D12):
 *
 *     struct nvg_rm_ptrs p = { .abi = NVG_RM_PTRS_ABI, .size = sizeof(p) };
 *     rm->callPlatformFunction("nvgRmPointers", false, &p, 0, 0, 0);
 *
 * kIOReturnSuccess: p is filled up to min(p.size, NVGRM's size) and p.size says how much NVGRM filled.
 * kIOReturnUnsupported: another abi. kIOReturnBadArgument: size smaller than ABI 1's table. kIOReturnNotReady: the
 * GPU is not probed yet (or is going away). Plain C, no NVIDIA header: nvidia_modeset_rm_ops_t is
 * kernel-open/common/inc/nv-modeset-interface.h from the same selected OGKM tree/version.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NVG_RM_PTRS_H
#define NVG_RM_PTRS_H

/* Plain C types only (no <stdint.h>): the RM side builds freestanding. */

#ifdef __cplusplus
extern "C" {
#endif

#define NVG_RM_PTRS_ABI 1u
#define NVG_RM_PTRS_FUNCTION "nvgRmPointers"

/* A connection's close, as the hook sees it. clients holds the RM clients (NV01_ROOT handles) allocated through the
 * connection and not freed; the array is valid during the call only. */
struct nvg_rm_conn_closed {
    int                 conn;      /* the RMT connection index (the RM's "fd") */
    unsigned int        pid;       /* the process that opened it */
    void               *task;      /* its task_t, as identity only: never dereferenced after the hook returns */
    unsigned int        nclients;
    const unsigned int *clients;
};

struct nvg_rm_ptrs {
    unsigned int  abi;          /* in: NVG_RM_PTRS_ABI; out: NVGRM's */
    unsigned int  size;         /* in: sizeof the caller's table; out: bytes NVGRM filled */
    const char   *version;      /* selected NVIDIA release (NV_VERSION_STRING) */

    /* 1. The RM ops NVKMS gets (nvidia_get_rm_ops): rm_ops points to an nvidia_modeset_rm_ops_t whose
     *    version_string the caller set to its own NV_VERSION_STRING; NV_OK (0) or NV_ERR_GENERIC on a mismatch.
     *    op() is the RM's kernel RMAPI (rm_kernel_rmapi_op): NV01_ALLOC_MEMORY, NV04_ALLOC, NV01_FREE, NV04_CONTROL,
     *    NV04_DUP_OBJECT, NV04_MAP_MEMORY, NV04_UNMAP_MEMORY... on kernel clients, in the caller's thread. */
    unsigned int  (*get_rm_ops)(void *rm_ops);

    /* 3. Ownership. 0, or a negative errno: -ENOENT (2) when no open connection holds it, -E2BIG (7) when the
     *    connection allocated more clients than NVGRM tracks (NVG_RM_MAX_TRACKED_CLIENTS). Thread context. */
    int           (*client_owner)(unsigned int hClient, int *conn, void **task, unsigned int *pid);
    int           (*conn_owner)(int conn, void **task, unsigned int *pid);

    /* 3. One hook, called in the closing thread when an RMT connection closes (its process closed it or died),
     *    before the RM cleans up the connection's clients. The hook must only queue work: no RM call, no wait on
     *    anything a connection close could hold. fn NULL clears it; setting or clearing waits for a call in flight.
     *    0, or -EBUSY (16) when another hook is set. */
    int           (*set_close_hook)(void (*fn)(void *ctx, const struct nvg_rm_conn_closed *ev), void *ctx);

    /* 4. System sleep, appended to ABI 1 (a caller with the shorter table gets the fields above only). The same gate
     *    as the RMT escapes: pm_enter waits at most ms while the GPU is suspended and returns 1 with the caller
     *    inside (call pm_leave), or 0 (still asleep: nothing to leave). Not recursive: keep it around one RM call or
     *    one doorbell. pm_epoch counts suspends, so that a wait that timed out across one may be tried again. */
    int           (*pm_enter)(unsigned int ms);
    void          (*pm_leave)(void);
    unsigned int  (*pm_epoch)(void);
};

#define NVG_RM_MAX_TRACKED_CLIENTS 1024u   /* clients per connection: libnvg_abi allows 64 roots per descriptor; RM sets no number */

/* PA4 (19-dic): the page list a kernel RM client (NVGAccelerator) hands the RM as an OS descriptor:
 * NV01_MEMORY_SYSTEM_OS_DESCRIPTOR with descriptorType NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR, whose sgt is this record
 * (NVGRM's struct sg_table). The RM takes it only from kernel clients (osmemdesc.c). The pages are system RAM the caller
 * keeps wired for the whole life of the RM object; NVGRM copies the addresses at registration, so the record and its
 * array may be freed once the allocation returns. */
#define NVG_SGT_MAGIC 0x5347564eu   /* 'NVGS' */
struct nvg_sgt {
    unsigned int       magic;        /* NVG_SGT_MAGIC */
    unsigned int       reserved;     /* 0 */
    unsigned long long page_count;   /* 4 KiB pages in phys[] */
    const unsigned long long *phys;  /* page_count page-aligned physical addresses, in the order of the bytes */
};

#ifdef __cplusplus
}
#endif

#endif
