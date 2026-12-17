/*
 * XNU layer for NVIDIA's RM (K0e): the OS state behind each nv_state_t (one per GPU, plus the control device) and
 * behind each nv_file_private_t (one per RMT connection). Linux keeps the same things in nv_linux_state_t and
 * nv_linux_file_private_t; these are this layer's own structures, with only what the XNU layer needs.
 */
#ifndef NVXNU_STATE_H
#define NVXNU_STATE_H

#include "nv.h"
#include "nvxnu_internal.h"

#define NVXNU_MINOR_CONTROL 255u  /* Linux's NV_MINOR_DEVICE_NUMBER_CONTROL_DEVICE */

/* Linux keeps this in nv-linux.h; it is the OS's own: the GPU's DMA window and its device. */
struct nv_dma_device {
    struct {
        NvU64 start;
        NvU64 limit;
    } addressable_range;
    void *os_device;
};

typedef struct nvxnu_gpu {
    nv_state_t nv;              /* first: nv_state_t * and nvxnu_gpu_t * convert both ways */
    void      *os_device;       /* the XNU side's device (IOPCIDevice), opaque here */
    NvU32      minor;           /* 0..254 for GPUs, NVXNU_MINOR_CONTROL for the control device */
    NvBool     init_on_probe;   /* the RM was initialised when the device was matched (NVreg_GpuInitOnProbe) */

    void      *mmap_lock;       /* semaphore of 1, as nvl->mmap_lock */
    NvBool     safe_to_mmap;
    NvBool     all_mappings_revoked;

    void      *rc_timer;        /* kpi timer: rm_run_rc_callback once a second while enabled */
    struct nvxnu_gpu *next;     /* device list (nv_get_adapter_state), GPUs only */
    nv_dma_device_t dma_dev;    /* nv.dma_dev points here */

    /* K0f, the device's life (nvxnu_device.c) */
    void      *ldata_lock;      /* semaphore of 1, as nvl->ldata_lock: open, close and remove */
    NvU64      usage_count;     /* opens, under ldata_lock */
    NvBool     locks_ready;     /* rm_init_event_locks succeeded */
    void      *irq;             /* kpi interrupt, from start to stop */
    struct os_work_queue *bh_q; /* the unlocked bottom half's queue (nvl->bottom_half_q) */
    nvxnu_work_t bh_item;
    NvU64      irq_total, irq_unhandled;  /* counters for K1 */
    NvBool     gsp_fw_given;    /* D-K27: nv_get_firmware handed the RM a GSP image during the current start */
} nvxnu_gpu_t;

typedef struct nvxnu_event_node {
    struct nvxnu_event_node *next;
    nv_event_t               event;
} nvxnu_event_node_t;

typedef struct nvxnu_file {
    nv_file_private_t   nvfp;   /* first: same conversion as above */
    NvS32               id;     /* the RMT connection index user space names it by ("fd" for the RM) */
    nvxnu_gpu_t        *gpu;
    NvS32               refs;   /* the connection itself + nv_get_file_private lookups */
    unsigned int        pid;    /* the process that opened it (nv_is_gpu_accessible) */
    struct nvxnu_file  *next;   /* connection table */

    void               *fp_lock;    /* kpi spin lock, taken with interrupts disabled (nv_post_event may be atomic) */
    nvxnu_event_node_t *event_head, *event_tail;
    NvBool              dataless_event_pending;
    NvBool              waits_cancelled;  /* the connection is closing: event waits return "interrupted" */

    void               *file_va_lock;  /* rwlock, as nvlfp->fileVaLock, guarding file_mapping_list */
    nv_alloc_mapping_list_node_t *file_mapping_list;

    NvU32              *attached_gpus;  /* NV_ESC_ATTACH_GPUS_TO_FD on a control connection (K0f) */
    NvU32               num_attached_gpus;

    /* NVGAccelerator's ownership queries (nvg_rm_ptrs.h): the task that opened the connection, and the RM clients
     * (NV01_ROOT handles) allocated through it and not freed. Under the connection table's lock. */
    void               *owner_task;
    NvU32               nclients;
    NvBool              clients_overflow;
    NvU32               clients[1024];   /* NVG_RM_MAX_TRACKED_CLIENTS */
} nvxnu_file_t;

static inline nvxnu_gpu_t *nvxnu_gpu_of(nv_state_t *nv) { return (nvxnu_gpu_t *)nv; }
static inline nvxnu_file_t *nvxnu_file_of(nv_file_private_t *f) { return (nvxnu_file_t *)f; }

/* Used by the kext's device and user-client glue (later slices). Thread context.
 * nvxnu_gpu_init of a GPU (minor < NVXNU_MINOR_CONTROL) gives it its own work queue;
 * the control device is the layer's own (nv_get_ctl_state), set up with minor NVXNU_MINOR_CONTROL. */
NV_STATUS nvxnu_gpu_init(nvxnu_gpu_t *gpu, void *os_device, NvU32 minor);
void      nvxnu_gpu_fini(nvxnu_gpu_t *gpu);  /* also takes it off the device list */
/* As Linux, a GPU joins the device list only once its probe has finished, and leaves it first on removal. */
void      nvxnu_gpu_publish(nvxnu_gpu_t *gpu);
void      nvxnu_gpu_unpublish(nvxnu_gpu_t *gpu);
nvxnu_gpu_t *nvxnu_ctl_gpu(void);  /* the control device's state, for its nvxnu_gpu_init at kext start */
nvxnu_file_t *nvxnu_file_open(nvxnu_gpu_t *gpu, NvS32 id);
void      nvxnu_file_close(nvxnu_file_t *file);  /* drops the connection's reference */
/* Ownership (nvg_rm_ptrs.h). Thread or interrupt context; never block. 0 or a negative NVXNU_E* value. */
void      nvxnu_file_set_owner(nvxnu_file_t *file, void *task);
void      nvxnu_file_client_add(nvxnu_file_t *file, NvU32 hClient);
void      nvxnu_file_client_remove(nvxnu_file_t *file, NvU32 hClient);
NvU32     nvxnu_file_clients(nvxnu_file_t *file, NvU32 *out, NvU32 max);  /* a copy; the count copied */
void      nvxnu_file_cancel_waits(nvxnu_file_t *file);  /* wakes every event wait, now and later; thread context */
int       nvxnu_file_client_owner(NvU32 hClient, NvS32 *id, void **task, unsigned int *pid);
int       nvxnu_file_conn_owner(NvS32 id, void **task, unsigned int *pid);
/* K0f: the published GPUs, for the control device's escapes. Thread context. */
nvxnu_gpu_t *nvxnu_gpu_by_id(NvU32 gpu_id);           /* NULL when no listed GPU has it */
int       nvxnu_gpus_card_info(nv_ioctl_card_info_t *ci, NvU32 n);  /* entries filled, -1 when n is too small */
/* NVGDisplay (nvxnu_modeset.c): fn on every listed GPU under the list lock (fn must not block); the count, 0 when
 * more than n. */
NvU32     nvxnu_gpus_each(void (*fn)(nvxnu_gpu_t *g, void *ctx, NvU32 i), void *ctx, NvU32 n);
/* The RMT event wait (selector 6): 0 an event is queued, 1 interrupted, 2 timed out. */
int       nvxnu_file_wait_event(nvxnu_file_t *file, NvU64 timeout_ns);

/* NVGDisplay hooks (nvxnu_modeset.c); no-ops until NVGDisplay registers its callbacks. */
void nvxnu_modeset_probe(nvxnu_gpu_t *g);
void nvxnu_modeset_remove(NvU32 gpu_id);

#endif
