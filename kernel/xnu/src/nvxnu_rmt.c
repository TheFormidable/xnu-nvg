/*
 * XNU layer for NVIDIA's RM (K0f, third slice): the RMT connections, which stand where Linux has an open file of
 * /dev/nvidiactl or /dev/nvidiaN. Linux: kernel-open/nvidia/nv.c (nvidia_open, nvidia_ctl_open, nvidia_close_callback,
 * nvidia_ctl_close, nvidia_ioctl, nv_validate_ioctl_data, nvidia_read_card_info, nvidia_dev_get/put); behaviour
 * observed, not copied.
 *
 * The XNU side's user client copies the argument in and out; here the argument is already a kernel buffer of the
 * escape's exact size. What differs from Linux, on purpose:
 * - No NV_ESC_IOCTL_XFER_CMD: the transport carries the real escape and size (RMT R3), so a nested user pointer is
 *   never followed.
 * - Opens are synchronous, so NV_ESC_WAIT_OPEN_COMPLETE always reports success.
 * - No NUMA, dma-buf or system power lock: macOS has no memory hotplug onlining for the GPU, no dma-buf, and the
 *   layer has no suspend path yet.
 * - When the RM flags a GPU for removal on the last close, Linux removes the PCI device; here it is logged (K1 decides
 *   whether to terminate the IOService).
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-ioctl.h"
#include "nv-ioctl-numbers.h"
#include "nv-ioctl-numa.h"
#include "nv_escape.h"
#include "nvos.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "nvUnixVersion.h"
#include "kernel-open/common/inc/nv-modeset-interface.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "nvg_rm_ptrs.h"

static void  *ids_lock;           /* semaphore: the connection index allocator */
static NvS32  next_id = 1;
static NvU64  numa_memblock_size; /* NV_ESC_SYS_PARAMS, set once (nv_ctl_device.numa_memblock_size) */

/* --- open and close ------------------------------------------------------------------------------------------- */

/* A connection index unused by any open connection, as the fd Linux would hand out. */
static NvS32 take_id(void)
{
    NvS32 id;
    void *op;

    if (ids_lock == NULL && (ids_lock = os_alloc_semaphore(1)) == NULL)
        return -1;
    (void)os_acquire_semaphore(ids_lock);
    for (;;) {
        nv_file_private_t *f;

        id = next_id;
        next_id = (next_id == 0x7fffffff) ? 1 : next_id + 1;
        f = nv_get_file_private(id, &op);
        if (f == NULL)
            break;
        nv_put_file_private(op);
    }
    (void)os_release_semaphore(ids_lock);
    return id;
}

void *nvxnu_rmt_open(void *device, int *err)
{
    nvxnu_gpu_t *g = device != NULL ? device : nvxnu_ctl_gpu();
    nvxnu_file_t *f;
    NvS32 id;
    int rc;

    *err = 0;
    if (g->ldata_lock == NULL) {  /* the module is not running */
        *err = -NVXNU_ENODEV;
        return NULL;
    }
    if (device == NULL) {  /* nvidia_ctl_open */
        (void)os_acquire_semaphore(g->ldata_lock);
        if (g->usage_count == 0)
            g->nv.flags |= (NV_FLAG_INITIALIZED | NV_FLAG_CONTROL);
        g->usage_count++;
        (void)os_release_semaphore(g->ldata_lock);
    } else if ((rc = nvxnu_device_open(device)) != 0) {
        *err = rc;
        return NULL;
    }
    id = take_id();
    f = id > 0 ? nvxnu_file_open(g, id) : NULL;
    if (f == NULL) {
        *err = -NVXNU_ENOMEM;
        if (device == NULL) {
            (void)os_acquire_semaphore(g->ldata_lock);
            if (--g->usage_count == 0)
                g->nv.flags &= ~NV_FLAG_INITIALIZED;
            (void)os_release_semaphore(g->ldata_lock);
        } else {
            nvxnu_device_close(device);
        }
        return NULL;
    }
    return f;
}

int nvxnu_rmt_index(void *conn)
{
    return ((nvxnu_file_t *)conn)->id;
}

/* nvidia_dev_put for each attached GPU id */
static void put_attached(nvxnu_file_t *f)
{
    NvU32 i;

    for (i = 0; i < f->num_attached_gpus; i++) {
        nvxnu_gpu_t *a;

        if (f->attached_gpus[i] == 0 || (a = nvxnu_gpu_by_id(f->attached_gpus[i])) == NULL)
            continue;
        nvxnu_device_close(a);
        (void)rm_set_external_kernel_client_count(NULL, &a->nv, NV_FALSE);
    }
    if (f->attached_gpus != NULL)
        os_free_mem(f->attached_gpus);
    f->attached_gpus = NULL;
    f->num_attached_gpus = 0;
}

/* --- NVGAccelerator: ownership and the close hook (include/nvg_rm_ptrs.h) ------------------------------------- */

static void *hook_lock;   /* semaphore: a hook call in flight holds it, so clearing the hook waits for it */
static void (*hook_fn)(void *ctx, const struct nvg_rm_conn_closed *ev);
static void *hook_ctx;

static int hook_lock_ready(void)
{
    if (hook_lock == NULL)
        hook_lock = os_alloc_semaphore(1);
    return hook_lock != NULL;
}

static void close_hook_call(nvxnu_file_t *f)
{
    NvU32 *clients = NULL;   /* 4 KiB: on the heap, not the kernel stack */
    struct nvg_rm_conn_closed ev;
    void *task;
    unsigned int pid;

    if (hook_lock == NULL || hook_fn == NULL)
        return;
    (void)os_acquire_semaphore(hook_lock);
    if (hook_fn != NULL && nvxnu_file_conn_owner(f->id, &task, &pid) == 0) {
        ev.conn = f->id;
        ev.pid = pid;
        ev.task = task;
        if (os_alloc_mem((void **)&clients, NVG_RM_MAX_TRACKED_CLIENTS * sizeof(NvU32)) != NV_OK)
            clients = NULL;
        ev.nclients = clients ? nvxnu_file_clients(f, clients, NVG_RM_MAX_TRACKED_CLIENTS) : 0;
        ev.clients = clients;
        hook_fn(hook_ctx, &ev);
        if (clients)
            os_free_mem(clients);
    }
    (void)os_release_semaphore(hook_lock);
}

static int set_close_hook(void (*fn)(void *ctx, const struct nvg_rm_conn_closed *ev), void *ctx)
{
    int rc = 0;

    if (!hook_lock_ready())
        return -NVXNU_ENOMEM;
    (void)os_acquire_semaphore(hook_lock);  /* waits for a call in flight */
    if (fn != NULL && hook_fn != NULL)
        rc = -NVXNU_EBUSY;
    else {
        hook_fn = fn;
        hook_ctx = fn != NULL ? ctx : NULL;
    }
    (void)os_release_semaphore(hook_lock);
    return rc;
}

static int client_owner(unsigned int hClient, int *conn, void **task, unsigned int *pid)
{
    NvS32 id;
    int rc = nvxnu_file_client_owner(hClient, &id, task, pid);

    if (rc == 0)
        *conn = id;
    return rc;
}

static int conn_owner(int conn, void **task, unsigned int *pid)
{
    return nvxnu_file_conn_owner(conn, task, pid);
}

static unsigned int get_rm_ops(void *rm_ops)
{
    return nvidia_get_rm_ops(rm_ops);
}

void nvxnu_rmt_set_owner(void *conn, void *task)
{
    if (conn != NULL)
        nvxnu_file_set_owner(conn, task);
}

int nvxnu_rmt_ptrs_fill(struct nvg_rm_ptrs *p)
{
    struct nvg_rm_ptrs mine;
    NvU32 n, i;

    if (p->abi != NVG_RM_PTRS_ABI)
        return -NVXNU_EINVAL;
    if (p->size < __builtin_offsetof(struct nvg_rm_ptrs, pm_enter))  /* ABI 1's first table */
        return -NVXNU_ERANGE;
    if (!hook_lock_ready())
        return -NVXNU_ENOMEM;
    os_mem_set(&mine, 0, sizeof(mine));
    mine.abi = NVG_RM_PTRS_ABI;
    mine.size = sizeof(mine);
    mine.version = NV_VERSION_STRING;
    mine.get_rm_ops = get_rm_ops;
    mine.client_owner = client_owner;
    mine.conn_owner = conn_owner;
    mine.set_close_hook = set_close_hook;
    mine.pm_enter = nvxnu_pm_enter_for;
    mine.pm_leave = nvxnu_pm_leave;
    mine.pm_epoch = nvxnu_pm_epoch;
    n = p->size < sizeof(mine) ? p->size : sizeof(mine);
    mine.size = n;
    for (i = 0; i < n; i++)  /* the caller's table may be larger (a later ABI): its tail is left as it was */
        ((NvU8 *)p)[i] = ((const NvU8 *)&mine)[i];
    return 0;
}

void nvxnu_rmt_close(void *conn)
{
    nvxnu_file_t *f = conn;
    nvxnu_gpu_t *g;
    nv_state_t *nv;

    if (f == NULL)
        return;
    close_hook_call(f);  /* before the RM cleans up the connection's clients */
    g = f->gpu;
    nv = &g->nv;
    if (g == nvxnu_ctl_gpu()) {  /* nvidia_ctl_close */
        (void)os_acquire_semaphore(g->ldata_lock);
        if (--g->usage_count == 0)
            nv->flags &= ~NV_FLAG_INITIALIZED;
        (void)os_release_semaphore(g->ldata_lock);
        nvxnu_isr_fence_enter();   /* frees every object of the connection's clients */
        rm_cleanup_file_private(NULL, nv, &f->nvfp);
        nvxnu_isr_fence_exit();
        put_attached(f);
    } else {  /* nvidia_close_callback */
        NvBool remove;

        nvxnu_isr_fence_enter();
        rm_cleanup_file_private(NULL, nv, &f->nvfp);
        nvxnu_isr_fence_exit();
        nvxnu_device_close(g);
        remove = !NV_IS_DEVICE_INACCESSIBLE(nv) && g->usage_count == 0 && rm_get_device_remove_flag(NULL, nv->gpu_id);
        if (remove)
            NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "RM asked to remove the GPU after its last close; left in place\n");
    }
    nvxnu_file_close(f);  /* frees it once no lookup or event post holds it */
}

/* --- escapes ------------------------------------------------------------------------------------------------------ */

/* nv_validate_ioctl_data: the RM's own table first, then the OS escapes with their exact (or element) sizes. */
static NV_STATUS validate(NvU32 cmd, NvU32 size)
{
    static const struct { NvU32 cmd; NvU32 size; NvBool array; } os_escapes[] = {
        { NV_ESC_CHECK_VERSION_STR,   sizeof(nv_ioctl_rm_api_version_t),       NV_FALSE },
        { NV_ESC_IOCTL_XFER_CMD,      sizeof(nv_ioctl_xfer_t),                 NV_FALSE },
        { NV_ESC_ATTACH_GPUS_TO_FD,   sizeof(NvU32),                           NV_TRUE  },
        { NV_ESC_CARD_INFO,           sizeof(nv_ioctl_card_info_t),            NV_TRUE  },
        { NV_ESC_QUERY_DEVICE_INTR,   sizeof(nv_ioctl_query_device_intr_t),    NV_FALSE },
        { NV_ESC_SYS_PARAMS,          sizeof(nv_ioctl_sys_params_t),           NV_FALSE },
        { NV_ESC_EXPORT_TO_DMABUF_FD, sizeof(nv_ioctl_export_to_dma_buf_fd_t), NV_FALSE },
        { NV_ESC_WAIT_OPEN_COMPLETE,  sizeof(nv_ioctl_wait_open_complete_t),   NV_FALSE },
        { NV_ESC_NUMA_INFO,           sizeof(nv_ioctl_numa_info_t),            NV_FALSE },
        { NV_ESC_SET_NUMA_STATUS,     sizeof(nv_ioctl_set_numa_status_t),      NV_FALSE },
    };
    NV_STATUS st = rm_validate_ioctls(NULL, cmd, size);
    NvU32 i;

    if (st != NV_ERR_INVALID_COMMAND)
        return st;
    for (i = 0; i < sizeof(os_escapes) / sizeof(os_escapes[0]); i++) {
        if ((os_escapes[i].cmd & 0xff) == cmd) {
            NvBool ok = os_escapes[i].array ? (size != 0 && size % os_escapes[i].size == 0)
                                            : (size == os_escapes[i].size);
            if (ok)
                return NV_OK;
            nv_printf(NV_DBG_ERRORS, "NVRM: invalid %u structure size, expected %u, got %u!\n", cmd,
                      os_escapes[i].size, size);
            return NV_ERR_INVALID_ARGUMENT;
        }
    }
    nv_printf(NV_DBG_ERRORS, "NVRM:unknown NVRM ioctl command: 0x%x\n", cmd);
    return NV_ERR_INVALID_ARGUMENT;
}

/* nvidia_dev_get for each id; on a failure the ones already taken are put back. */
static int attach_gpus(nvxnu_file_t *f, const NvU32 *ids, NvU32 n)
{
    nvxnu_gpu_t *ctl = f->gpu;
    NvU32 i;

    (void)os_acquire_semaphore(ctl->ldata_lock);
    if (f->num_attached_gpus != 0) {
        (void)os_release_semaphore(ctl->ldata_lock);
        return -NVXNU_EINVAL;
    }
    if (os_alloc_mem((void **)&f->attached_gpus, n * sizeof(NvU32)) != NV_OK) {
        f->attached_gpus = NULL;
        (void)os_release_semaphore(ctl->ldata_lock);
        return -NVXNU_ENOMEM;
    }
    os_mem_copy(f->attached_gpus, ids, n * sizeof(NvU32));
    f->num_attached_gpus = n;
    (void)os_release_semaphore(ctl->ldata_lock);

    for (i = 0; i < n; i++) {
        nvxnu_gpu_t *a;
        int rc;

        if (ids[i] == 0)
            continue;
        a = nvxnu_gpu_by_id(ids[i]);
        rc = (a != NULL) ? nvxnu_device_open(a) : -NVXNU_ENODEV;
        if (rc == 0)
            (void)rm_set_external_kernel_client_count(NULL, &a->nv, NV_TRUE);
        if (rc != 0) {
            f->num_attached_gpus = i;  /* put back only the ones taken */
            put_attached(f);
            return -NVXNU_EINVAL;
        }
    }
    return 0;
}

/* The RM clients a connection allocates, for NVGAccelerator's ownership queries: a root allocation that succeeded
 * names the new client in hObjectNew (escape.c), and freeing a client is freeing hRoot itself. */
static void track_clients(nvxnu_file_t *f, NvU32 cmd, void *arg, NvU32 size)
{
    if (cmd == NV_ESC_RM_ALLOC && (size == sizeof(NVOS21_PARAMETERS) || size == sizeof(NVOS64_PARAMETERS))) {
        NVOS21_PARAMETERS *p = arg;   /* NVOS64_PARAMETERS starts the same way; status differs in place */
        NvV32 status = size == sizeof(NVOS64_PARAMETERS) ? ((NVOS64_PARAMETERS *)arg)->status : p->status;

        if (status == NV_OK && p->hObjectNew != 0 &&
            (p->hClass == NV01_ROOT || p->hClass == NV01_ROOT_NON_PRIV || p->hClass == NV01_ROOT_CLIENT))
            nvxnu_file_client_add(f, p->hObjectNew);
    } else if (cmd == NV_ESC_RM_FREE && size == sizeof(NVOS00_PARAMETERS)) {
        NVOS00_PARAMETERS *p = arg;

        if (p->status == NV_OK && p->hObjectOld == p->hRoot)
            nvxnu_file_client_remove(f, p->hRoot);
    }
}

/* K1 24H241 (2026-12-10): after login every vkAllocateMemory in WindowServer failed with OUT_OF_DEVICE_MEMORY and
 * nothing in the kernel said which RM call refused it. The RM calls that make or map memory say so when they fail:
 * the first 64, then one in 256 (a client that retries in a loop must not flood the log). */
static void log_refusal(const nvxnu_file_t *f, NvU32 cmd, const void *arg, NvU32 size)
{
    static volatile NvU32 seen;
    NvU32 st = NV_OK, a = 0, b = 0;
    NvU64 x = 0, y = 0;
    const char *what = NULL;

    switch (cmd) {
    case NV_ESC_RM_ALLOC:
        if (size == sizeof(NVOS21_PARAMETERS) || size == sizeof(NVOS64_PARAMETERS)) {
            const NVOS21_PARAMETERS *p = arg;
            st = size == sizeof(NVOS64_PARAMETERS) ? ((const NVOS64_PARAMETERS *)arg)->status : p->status;
            a = p->hClass; b = p->hObjectParent; what = "RM_ALLOC class/parent";
        }
        break;
    case NV_ESC_RM_ALLOC_MEMORY:
        if (size == sizeof(nv_ioctl_nvos02_parameters_with_fd)) {
            const NVOS02_PARAMETERS *p = &((const nv_ioctl_nvos02_parameters_with_fd *)arg)->params;
            st = p->status; a = p->hClass; b = p->flags; x = p->limit; what = "RM_ALLOC_MEMORY class/flags/limit";
        }
        break;
    case NV_ESC_RM_VID_HEAP_CONTROL:
        if (size == sizeof(NVOS32_PARAMETERS)) {
            const NVOS32_PARAMETERS *p = arg;
            st = p->status; a = p->function; x = p->total; y = p->free; what = "RM_VID_HEAP_CONTROL function/total/free";
        }
        break;
    case NV_ESC_RM_MAP_MEMORY:
        if (size == sizeof(nv_ioctl_nvos33_parameters_with_fd)) {
            const NVOS33_PARAMETERS *p = &((const nv_ioctl_nvos33_parameters_with_fd *)arg)->params;
            st = p->status; a = p->hMemory; b = p->flags; x = p->offset; y = p->length; what = "RM_MAP_MEMORY memory/flags/offset/length";
        }
        break;
    case NV_ESC_RM_MAP_MEMORY_DMA:
        if (size == sizeof(NVOS46_PARAMETERS)) {
            const NVOS46_PARAMETERS *p = arg;
            st = p->status; a = p->hMemory; b = p->flags; x = p->offset; y = p->length; what = "RM_MAP_MEMORY_DMA memory/flags/offset/length";
        }
        break;
    default:
        break;
    }
    if (what == NULL || st == NV_OK)
        return;
    NvU32 n = __atomic_add_fetch(&seen, 1, __ATOMIC_RELAXED);
    if (n > 64 && (n % 256) != 0)
        return;
    nv_printf(NV_DBG_ERRORS, "NVRM-xnu: rmt refused #%u (pid %d): %s 0x%x 0x%x 0x%llx 0x%llx: status 0x%x\n", n,
              (int)f->pid, what, a, b, (unsigned long long)x, (unsigned long long)y, st);
}

/* An escape that fails before RM writes a status (validation, or rm_ioctl itself refusing it) reaches the caller only as
 * EINVAL, which the ICD turns into -2 like any refusal: said here too, with the same budget as log_refusal. */
static void log_ioctl_failure(const nvxnu_file_t *f, NvU32 cmd, NvU32 size, const char *why)
{
    static volatile NvU32 seen;
    NvU32 n = __atomic_add_fetch(&seen, 1, __ATOMIC_RELAXED);
    if (n > 64 && (n % 256) != 0)
        return;
    nv_printf(NV_DBG_ERRORS, "NVRM-xnu: rmt ioctl failed #%u (pid %d): escape 0x%x, %u bytes: %s\n", n,
              f != NULL ? (int)f->pid : -1, cmd, size, why);
}

static int rmt_ioctl(void *conn, unsigned int cmd, void *arg, unsigned int size)
{
    nvxnu_file_t *f = conn;
    nvxnu_gpu_t *g;
    nv_state_t *nv;
    NvBool ctl;

    if (f == NULL || arg == NULL || size > NV_ABSOLUTE_MAX_IOCTL_SIZE || !nvxnu_may_sleep())
        return -NVXNU_EINVAL;
    if (validate(cmd, size) != NV_OK) {
        log_ioctl_failure(f, cmd, size, "the escape or its size is not accepted");
        return -NVXNU_EINVAL;
    }
    if (cmd == NV_ESC_IOCTL_XFER_CMD) {
        nv_printf(NV_DBG_ERRORS, "NVRM: XFER is not carried by RMT: send the escape and its size\n");
        return -NVXNU_EINVAL;
    }
    if (cmd == NV_ESC_WAIT_OPEN_COMPLETE) {
        nv_ioctl_wait_open_complete_t *p = arg;

        p->rc = 0;
        p->adapterStatus = NV_OK;
        return 0;
    }
    g = f->gpu;
    nv = &g->nv;
    ctl = (nv->flags & NV_FLAG_CONTROL) ? NV_TRUE : NV_FALSE;
    if (NV_IS_DEVICE_INACCESSIBLE(nv)) {
        nv_printf(NV_DBG_INFO, "NVRM: GPU is lost, skipping nvidia_ioctl\n");
        return -NVXNU_EINVAL;
    }

    switch (cmd) {
    case NV_ESC_QUERY_DEVICE_INTR: {
        nv_ioctl_query_device_intr_t *q = arg;

        if (ctl || nv->regs->map == NULL)
            return -NVXNU_EINVAL;
        q->intrStatus = *(nv->regs->map + (NV_RM_DEVICE_INTR_ADDRESS >> 2));
        q->status = NV_OK;
        return 0;
    }
    case NV_ESC_CARD_INFO:
        if (!ctl)
            return -NVXNU_EINVAL;
        return nvxnu_gpus_card_info(arg, size / sizeof(nv_ioctl_card_info_t)) < 0 ? -NVXNU_EINVAL : 0;
    case NV_ESC_ATTACH_GPUS_TO_FD:
        if (!ctl)
            return -NVXNU_EINVAL;
        return attach_gpus(f, arg, size / sizeof(NvU32));
    case NV_ESC_CHECK_VERSION_STR:
        if (!ctl)
            return -NVXNU_EINVAL;
        return rm_perform_version_check(NULL, arg, size) == NV_OK ? 0 : -NVXNU_EINVAL;
    case NV_ESC_SYS_PARAMS: {
        nv_ioctl_sys_params_t *p = arg;

        if (!ctl)
            return -NVXNU_EINVAL;
        if (numa_memblock_size == 0) {
            numa_memblock_size = p->memblock_size;
            return 0;
        }
        return numa_memblock_size == p->memblock_size ? 0 : -NVXNU_EBUSY;
    }
    case NV_ESC_NUMA_INFO: {
        nv_ioctl_numa_info_t *p = arg;

        if (ctl)
            return -NVXNU_EINVAL;
        if (rm_get_gpu_numa_info(NULL, nv, p) != NV_OK)
            return -NVXNU_EBUSY;
        p->status = NV_IOCTL_NUMA_STATUS_DISABLED;
        p->use_auto_online = NV_FALSE;
        p->memblock_size = numa_memblock_size;
        return 0;
    }
    case NV_ESC_SET_NUMA_STATUS: {
        nv_ioctl_set_numa_status_t *p = arg;
        int rc = 0;

        if (!nvxnu_kpi_is_superuser())
            return -NVXNU_EACCES;
        if (ctl)
            return -NVXNU_EINVAL;
        if (p->status == NV_IOCTL_NUMA_STATUS_DISABLED)
            return 0;  /* already the status: nothing changes */
        (void)os_acquire_semaphore(g->ldata_lock);
        if (p->status == NV_IOCTL_NUMA_STATUS_OFFLINE_IN_PROGRESS) {
            if (g->usage_count > 1 || rm_gpu_numa_offline(NULL, nv) != NV_OK) {
                rc = -NVXNU_EBUSY;
            } else {
                rc = -NVXNU_EINVAL;  /* no NUMA node to change */
                (void)rm_gpu_numa_online(NULL, nv);
            }
        } else {
            rc = -NVXNU_EINVAL;
        }
        (void)os_release_semaphore(g->ldata_lock);
        return rc;
    }
    case NV_ESC_EXPORT_TO_DMABUF_FD: {
        nv_ioctl_export_to_dma_buf_fd_t *p = arg;

        if (ctl)
            return -NVXNU_EINVAL;
        p->status = NV_ERR_NOT_SUPPORTED;  /* nv_dma_buf_export without dma-buf */
        return 0;
    }
    default: {
        /* calls that add or drop objects change the server's share map, which the ISR's display path walks
         * (ISR fence, nvxnu_device.c) */
        const NvBool fence = cmd == NV_ESC_RM_ALLOC || cmd == NV_ESC_RM_FREE || cmd == NV_ESC_RM_ALLOC_MEMORY ||
                             cmd == NV_ESC_RM_ALLOC_OBJECT || cmd == NV_ESC_RM_DUP_OBJECT || cmd == NV_ESC_RM_SHARE ||
                             cmd == NV_ESC_RM_VID_HEAP_CONTROL || cmd == NV_ESC_RM_ALLOC_CONTEXT_DMA2 ||
                             cmd == NV_ESC_RM_IMPORT_OBJECT_FROM_FD;
        NV_STATUS st;

        if (fence)
            nvxnu_isr_fence_enter();
        st = rm_ioctl(NULL, nv, &f->nvfp, cmd, arg, size);
        if (fence)
            nvxnu_isr_fence_exit();
        if (st != NV_OK) {
            log_ioctl_failure(f, cmd, size, "rm_ioctl failed");
            return -NVXNU_EINVAL;
        }
        track_clients(f, cmd, arg, size);
        log_refusal(f, cmd, arg, size);
        return 0;
    }
    }
}

/* R7: 0 an event is queued, 1 interrupted, 2 timed out. */
int nvxnu_rmt_event_wait(void *conn, unsigned long long timeout_ns)
{
    return nvxnu_file_wait_event(conn, timeout_ns);
}

void nvxnu_rmt_cancel_waits(void *conn)
{
    if (conn != NULL)
        nvxnu_file_cancel_waits(conn);
}

/* --- R5: process mappings (nvidia_mmap_helper) ------------------------------------------------------------------- */

#define NVXNU_MAP_MAX_RANGES 0x100000u  /* 4 GiB of scattered 4 KiB pages (Linux maps any size); the list is sized to the mapping, contiguous runs take one range */

static int cache_of_nv(NvU32 caching)
{
    switch (caching) {
    case NV_MEMORY_CACHED:        return NVXNU_CACHE_WB;
    case NV_MEMORY_WRITECOMBINED: return NVXNU_CACHE_WC;
    default:                      return NVXNU_CACHE_UC;
    }
}

struct nvxnu_map *nvxnu_rmt_map_get(void *conn, unsigned long long length, int *err)
{
    nvxnu_file_t *f = conn;
    nv_alloc_mapping_list_node_t **list;
    nv_alloc_mapping_context_t *mc;
    struct nvxnu_map *m = NULL;
    nvxnu_gpu_t *g;
    nv_state_t *nv;
    NvU32 n;
    int rc = -NVXNU_EINVAL;

    *err = 0;
    if (f == NULL || length == 0 || (length & 0xfffull) != 0 || !nvxnu_may_sleep()) {
        *err = -NVXNU_EINVAL;
        return NULL;
    }
    g = f->gpu;
    nv = &g->nv;
    list = nv_acquire_file_va(&f->nvfp, NV_FALSE);
    if (*list == NULL) {  /* the RM did not validate a mapping on this connection */
        nv_printf(NV_DBG_ERRORS, "NVRM: VM: invalid mmap context\n");
        goto done;
    }
    mc = &(*list)->context;
    if (NV_IS_DEVICE_INACCESSIBLE(nv)) {
        NV_DEV_PRINTF(NV_DBG_INFO, nv, "GPU is lost, skipping nvidia_mmap_helper\n");
        goto done;
    }
    if (os_alloc_mem((void **)&m, sizeof(*m)) != NV_OK) {
        m = NULL;
        rc = -NVXNU_ENOMEM;
        goto done;
    }
    os_mem_set(m, 0, sizeof(*m));
    m->read_only = (mc->prot & NV_PROTECT_WRITEABLE) ? 0 : 1;

    if (!(nv->flags & NV_FLAG_CONTROL)) {  /* a GPU connection maps BAR memory */
        NvU32 caching = mc->caching;
        NvU64 i;

        if (length != memareaSize(mc->memArea)) {
            rc = -NVXNU_ENXIO;
            goto fail;
        }
        if (rm_disable_iomap_wc() && caching == NV_MEMORY_WRITECOMBINED)
            caching = NV_MEMORY_UNCACHED;
        m->cache = cache_of_nv(caching);
        n = (NvU32)mc->memArea.numRanges;
        if (n == 0 || mc->memArea.numRanges > NVXNU_MAP_MAX_RANGES ||
            os_alloc_mem((void **)&m->ranges, n * sizeof(m->ranges[0])) != NV_OK) {
            m->ranges = NULL;
            rc = -NVXNU_ENOMEM;
            goto fail;
        }
        for (i = 0; i < n; i++) {
            m->ranges[i].phys = mc->memArea.pRanges[i].start;
            m->ranges[i].size = mc->memArea.pRanges[i].size;
        }
        m->count = n;
        nv_acquire_mmap_lock(nv);
        if (!g->safe_to_mmap) {  /* Linux maps nothing then; the process faults later. Refused here (K1: revoke) */
            nv_release_mmap_lock(nv);
            rc = -NVXNU_EAGAIN;
            goto fail;
        }
        g->all_mappings_revoked = NV_FALSE;
        nv_release_mmap_lock(nv);
    } else {  /* the control device maps an allocation's system pages */
        NvU64 pages = length >> 12;
        NvU32 room = (pages < NVXNU_MAP_MAX_RANGES) ? (NvU32)pages : NVXNU_MAP_MAX_RANGES;

        if (mc->alloc == NULL) {
            goto fail;
        }
        /* An allocation in one piece is mapped through its own memory, whatever its size; otherwise its pages. */
        m->mem = nvxnu_alloc_memory(mc->alloc, mc->page_index, pages, &m->mem_offset, &m->cache);
        if (m->mem == NULL) {
            if (os_alloc_mem((void **)&m->ranges, room * sizeof(m->ranges[0])) != NV_OK) {
                m->ranges = NULL;
                rc = -NVXNU_ENOMEM;
                goto fail;
            }
            n = room;
            if (nvxnu_alloc_ranges(mc->alloc, mc->page_index, pages, m->ranges, &n, &m->cache) != NV_OK) {
                rc = -NVXNU_ERANGE;
                goto fail;
            }
            m->count = n;
        }
        nv_inc_alloc_refcount(mc->alloc);  /* as the VMA holds the allocation until it is unmapped */
        m->hold = mc->alloc;
    }
    nv_release_file_va(&f->nvfp, NV_FALSE);
    return m;

fail:
    if (m->ranges != NULL)
        os_free_mem(m->ranges);
    os_free_mem(m);
    m = NULL;
done:
    nv_release_file_va(&f->nvfp, NV_FALSE);
    *err = rc;
    return NULL;
}

int nvxnu_rmt_map_ranges(struct nvxnu_map *m, unsigned long long length)
{
    NvU64 pages = length >> 12;
    NvU32 room = (pages < NVXNU_MAP_MAX_RANGES) ? (NvU32)pages : NVXNU_MAP_MAX_RANGES, n = room;
    struct nvxnu_map_range *r = NULL;
    int cache = 0;

    if (m == NULL || m->mem == NULL || m->hold == NULL || m->ranges != NULL || pages == 0 || (length & 0xfffull) != 0)
        return -NVXNU_EINVAL;
    if (os_alloc_mem((void **)&r, room * sizeof(r[0])) != NV_OK)
        return -NVXNU_ENOMEM;
    if (nvxnu_alloc_ranges(m->hold, m->mem_offset >> 12, pages, r, &n, &cache) != NV_OK) {
        os_free_mem(r);
        return -NVXNU_ERANGE;
    }
    m->ranges = r;
    m->count = n;
    m->cache = cache;
    m->mem = NULL;
    m->mem_offset = 0;
    return 0;
}

/* The process mapping is gone: the allocation it held may now be freed (nvidia_vma_release). */
void nvxnu_rmt_map_put(struct nvxnu_map *m)
{
    if (m == NULL)
        return;
    if (m->hold != NULL)
        (void)nv_free_pages(NULL, 0, NV_FALSE, 0, m->hold);  /* drops the reference; frees on the last one */
    if (m->ranges != NULL)
        os_free_mem(m->ranges);
    os_free_mem(m);
}

/* System sleep: an escape waits while the GPU is being suspended or is asleep (nvxnu_device.c, nvxnu_pm_enter). */
int nvxnu_rmt_ioctl(void *conn, unsigned int cmd, void *arg, unsigned int size)
{
    int rc;

    nvxnu_pm_enter();
    rc = rmt_ioctl(conn, cmd, arg, size);
    nvxnu_pm_leave();
    return rc;
}
