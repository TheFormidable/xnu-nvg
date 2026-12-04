/*
 * XNU layer for NVIDIA's RM (K0e): per-GPU and per-connection state, timers, events, mmap locks.
 * Linux: kernel-open/nvidia/nv.c, nv-mmap.c, nv-nano-timer.c (behaviour observed, not copied).
 */
#include "os-interface.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "events/gpu/gpu_event_defs.h"  /* nv_gpu_op_event_t and its log levels */

NV_STATUS NV_API_CALL rm_run_rc_callback(nvidia_stack_t *, nv_state_t *);
NV_STATUS NV_API_CALL rm_run_nano_timer_callback(nvidia_stack_t *, nv_state_t *, void *pTmrEvent);

/* --- timers ------------------------------------------------------------------------------------------------ */
/* Linux runs both callbacks from timer softirqs, where NV_MAY_SLEEP() is false; here they run on a kernel thread
 * marked atomic, so the RM takes the same paths. */

static void rc_timer_fire(void *arg)
{
    nvxnu_gpu_t *gpu = arg;
    nv_state_t *nv = &gpu->nv;
    NV_STATUS st;

    if (!nv->rc_timer_enabled)
        return;
    if (NV_IS_DEVICE_INACCESSIBLE(nv)) {
        nv_printf(NV_DBG_INFO, "NVRM: GPU is lost, skipping device timer callbacks\n");
        return;
    }
    nvxnu_kpi_atomic_enter();
    st = rm_run_rc_callback(NULL, nv);
    nvxnu_kpi_atomic_exit();
    if (st == NV_OK && nv->rc_timer_enabled)
        nvxnu_kpi_timer_arm(gpu->rc_timer, 1000000000ull);  /* Linux: jiffies + HZ */
}

NvS32 NV_API_CALL nv_start_rc_timer(nv_state_t *nv)
{
    nvxnu_gpu_t *gpu = nvxnu_gpu_of(nv);

    if (nv->rc_timer_enabled)
        return -1;
    nv_printf(NV_DBG_INFO, "NVRM: initializing rc timer\n");
    nv->rc_timer_enabled = 1;
    nvxnu_kpi_timer_arm(gpu->rc_timer, 1000000000ull);
    nv_printf(NV_DBG_INFO, "NVRM: rc timer initialized\n");
    return 0;
}

NvS32 NV_API_CALL nv_stop_rc_timer(nv_state_t *nv)
{
    nvxnu_gpu_t *gpu = nvxnu_gpu_of(nv);

    if (!nv->rc_timer_enabled)
        return -1;
    nv_printf(NV_DBG_INFO, "NVRM: stopping rc timer\n");
    nv->rc_timer_enabled = 0;
    nvxnu_kpi_timer_cancel_wait(gpu->rc_timer);
    nv_printf(NV_DBG_INFO, "NVRM: rc timer stopped\n");
    return 0;
}

struct nv_nano_timer {
    void        *timer;
    nvxnu_gpu_t *gpu;
    void        *pTmrEvent;
};

static void nano_timer_fire(void *arg)
{
    nv_nano_timer_t *t = arg;

    nvxnu_kpi_atomic_enter();
    if (rm_run_nano_timer_callback(NULL, &t->gpu->nv, t->pTmrEvent) != NV_OK)
        nv_printf(NV_DBG_ERRORS, "NVRM: Error in service of callback \n");
    nvxnu_kpi_atomic_exit();
}

void NV_API_CALL nv_create_nano_timer(nv_state_t *nv, void *pTmrEvent, nv_nano_timer_t **pnv_nstimer)
{
    nv_nano_timer_t *t;

    *pnv_nstimer = NULL;
    if (os_alloc_mem((void **)&t, sizeof(*t)) != NV_OK) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Not able to create timer object \n");
        return;
    }
    t->gpu = nvxnu_gpu_of(nv);
    t->pTmrEvent = pTmrEvent;
    t->timer = nvxnu_kpi_timer_alloc(nano_timer_fire, t);
    if (t->timer == NULL) {
        os_free_mem(t);
        nv_printf(NV_DBG_ERRORS, "NVRM: Not able to create timer object \n");
        return;
    }
    *pnv_nstimer = t;
}

void NV_API_CALL nv_start_nano_timer(nv_state_t *nv, nv_nano_timer_t *t, NvU64 timens)
{
    (void)nv;
    nvxnu_kpi_timer_arm(t->timer, timens);
}

void NV_API_CALL nv_cancel_nano_timer(nv_state_t *nv, nv_nano_timer_t *t)
{
    (void)nv;
    nvxnu_kpi_timer_cancel_wait(t->timer);
}

void NV_API_CALL nv_destroy_nano_timer(nv_state_t *nv, nv_nano_timer_t *t)
{
    nv_cancel_nano_timer(nv, t);
    nvxnu_kpi_timer_free(t->timer);
    os_free_mem(t);
}

/* --- GPU state ----------------------------------------------------------------------------------------------- */

static nvxnu_gpu_t *gpus;     /* every GPU between nvxnu_gpu_init and nvxnu_gpu_fini */
static void *gpus_lock;       /* kpi spin lock, created with the first GPU (thread context) */
static nvxnu_gpu_t ctl_gpu = { .minor = NVXNU_MINOR_CONTROL };  /* the control device, Linux's nv_ctl_device */

static NvU64 gpus_take(void)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    nvxnu_kpi_spin_lock(gpus_lock);
    return (NvU64)prev;
}

static void gpus_drop(NvU64 prev)
{
    nvxnu_kpi_spin_unlock(gpus_lock);
    nvxnu_kpi_set_interrupts((int)prev);
}

NV_STATUS nvxnu_gpu_init(nvxnu_gpu_t *gpu, void *os_device, NvU32 minor)
{
    gpu->os_device = os_device;
    gpu->minor = minor;
    gpu->dma_dev.addressable_range.start = 0;
    gpu->dma_dev.addressable_range.limit = 0xffffffffull;  /* PCI's default 32-bit mask until the RM sets its width */
    gpu->dma_dev.os_device = os_device;
    gpu->nv.dma_dev = &gpu->dma_dev;
    gpu->safe_to_mmap = NV_TRUE;
    gpu->all_mappings_revoked = NV_TRUE;
    gpu->mmap_lock = os_alloc_semaphore(1);
    gpu->rc_timer = nvxnu_kpi_timer_alloc(rc_timer_fire, gpu);
    if (gpu->mmap_lock == NULL || gpu->rc_timer == NULL) {
        nvxnu_gpu_fini(gpu);
        return NV_ERR_NO_MEMORY;
    }
    if (minor != NVXNU_MINOR_CONTROL) {
        if (gpus_lock == NULL && (gpus_lock = nvxnu_kpi_spin_alloc()) == NULL) {
            nvxnu_gpu_fini(gpu);
            return NV_ERR_NO_MEMORY;
        }
        gpu->nv.queue = nvxnu_workq_create();  /* Linux gives each GPU its own nv_kthread_q */
        if (gpu->nv.queue == NULL) {
            nvxnu_gpu_fini(gpu);
            return NV_ERR_OPERATING_SYSTEM;
        }
    }
    return NV_OK;
}

void nvxnu_gpu_publish(nvxnu_gpu_t *gpu)
{
    NvU64 s;

    if (gpus_lock == NULL || gpu->minor == NVXNU_MINOR_CONTROL)
        return;
    nvxnu_gpu_unpublish(gpu);  /* never twice */
    s = gpus_take();
    gpu->next = gpus;
    gpus = gpu;
    gpus_drop(s);
}

void nvxnu_gpu_unpublish(nvxnu_gpu_t *gpu)
{
    if (gpus_lock != NULL) {
        nvxnu_gpu_t **pp;
        NvU64 s = gpus_take();

        for (pp = &gpus; *pp != NULL; pp = &(*pp)->next) {
            if (*pp == gpu) {
                *pp = gpu->next;
                break;
            }
        }
        gpus_drop(s);
    }
    gpu->next = NULL;
}

void nvxnu_gpu_fini(nvxnu_gpu_t *gpu)
{
    nvxnu_gpu_unpublish(gpu);
    if (gpu->nv.queue != NULL) {
        nvxnu_workq_destroy(gpu->nv.queue);
        gpu->nv.queue = NULL;
    }
    if (gpu->rc_timer != NULL) {
        gpu->nv.rc_timer_enabled = 0;
        nvxnu_kpi_timer_cancel_wait(gpu->rc_timer);
        nvxnu_kpi_timer_free(gpu->rc_timer);
        gpu->rc_timer = NULL;
    }
    if (gpu->mmap_lock != NULL)
        os_free_semaphore(gpu->mmap_lock);
    gpu->mmap_lock = NULL;
}

nv_state_t *NV_API_CALL nv_get_adapter_state(NvU32 domain, NvU8 bus, NvU8 slot)
{
    nvxnu_gpu_t *g;
    NvU64 s;

    if (gpus_lock == NULL)
        return NULL;
    s = gpus_take();
    for (g = gpus; g != NULL; g = g->next)
        if (g->nv.pci_info.domain == domain && g->nv.pci_info.bus == bus && g->nv.pci_info.slot == slot)
            break;
    gpus_drop(s);
    return g != NULL ? &g->nv : NULL;
}

nvxnu_gpu_t *nvxnu_gpu_by_id(NvU32 gpu_id)
{
    nvxnu_gpu_t *g;
    NvU64 s;

    if (gpus_lock == NULL)
        return NULL;
    s = gpus_take();
    for (g = gpus; g != NULL; g = g->next)
        if (g->nv.gpu_id == gpu_id)
            break;
    gpus_drop(s);
    return g;
}

/* NVGDisplay: nvidia_modeset_enumerate_gpus. Every listed GPU, as Linux walks nv_linux_devices (excluded GPUs
 * included); 0 when there are more than n, as Linux does for more than NV_MAX_GPUS. The caller fills each entry. */
NvU32 nvxnu_gpus_each(void (*fn)(nvxnu_gpu_t *g, void *ctx, NvU32 i), void *ctx, NvU32 n)
{
    nvxnu_gpu_t *g;
    NvU32 count = 0;
    NvU64 s;

    if (gpus_lock == NULL)
        return 0;
    s = gpus_take();
    for (g = gpus; g != NULL; g = g->next)
        count++;
    if (count > n) {
        gpus_drop(s);
        return 0;
    }
    count = 0;
    for (g = gpus; g != NULL; g = g->next)
        fn(g, ctx, count++);
    gpus_drop(s);
    return count;
}

/* nvidia_read_card_info: every listed GPU but the excluded ones, newest first as the list holds them. */
int nvxnu_gpus_card_info(nv_ioctl_card_info_t *ci, NvU32 n)
{
    nvxnu_gpu_t *g;
    NvU32 count = 0, i = 0;
    NvU64 s;

    os_mem_set(ci, 0, n * sizeof(ci[0]));
    if (gpus_lock == NULL)
        return 0;
    s = gpus_take();
    for (g = gpus; g != NULL; g = g->next)
        count++;
    if (n < count) {
        gpus_drop(s);
        return -1;
    }
    for (g = gpus; g != NULL && i < n; g = g->next) {
        nv_state_t *nv = &g->nv;

        if (nv->flags & NV_FLAG_EXCLUDE)
            continue;
        ci[i].valid = NV_TRUE;
        ci[i].pci_info.domain = nv->pci_info.domain;
        ci[i].pci_info.bus = nv->pci_info.bus;
        ci[i].pci_info.slot = nv->pci_info.slot;
        ci[i].pci_info.vendor_id = nv->pci_info.vendor_id;
        ci[i].pci_info.device_id = nv->pci_info.device_id;
        ci[i].gpu_id = nv->gpu_id;
        ci[i].interrupt_line = (NvU16)nv->interrupt_line;
        ci[i].reg_address = nv->regs->cpu_address;
        ci[i].reg_size = nv->regs->size;
        ci[i].minor_number = g->minor;
        ci[i].fb_address = nv->fb->cpu_address;
        ci[i].fb_size = nv->fb->size;
        i++;
    }
    gpus_drop(s);
    return (int)i;
}

nv_state_t *NV_API_CALL nv_get_ctl_state(void)
{
    return &ctl_gpu.nv;
}

nvxnu_gpu_t *nvxnu_ctl_gpu(void)
{
    return &ctl_gpu;
}

NvU32 NV_API_CALL nv_get_dev_minor(nv_state_t *nv)
{
    return nvxnu_gpu_of(nv)->minor;
}

NvBool NV_API_CALL os_is_bif_reset_supported(void *pOsGpuInfo)
{
    return nvxnu_gpu_of(pOsGpuInfo)->init_on_probe ? NV_FALSE : NV_TRUE;
}

void NV_API_CALL nv_acquire_mmap_lock(nv_state_t *nv)
{
    (void)os_acquire_semaphore(nvxnu_gpu_of(nv)->mmap_lock);
}

void NV_API_CALL nv_release_mmap_lock(nv_state_t *nv)
{
    (void)os_release_semaphore(nvxnu_gpu_of(nv)->mmap_lock);
}

NvBool NV_API_CALL nv_get_all_mappings_revoked_locked(nv_state_t *nv)
{
    return nvxnu_gpu_of(nv)->all_mappings_revoked;
}

/* Linux also arms a GPU wake-up for the next fault when this goes TRUE -> FALSE; that belongs to runtime power
 * management, which this layer does not do (see nv_allow_runtime_suspend). */
void NV_API_CALL nv_set_safe_to_mmap_locked(nv_state_t *nv, NvBool safe_to_mmap)
{
    nvxnu_gpu_of(nv)->safe_to_mmap = safe_to_mmap;
}

/* Linux without NV_PM_RUNTIME_AVAILABLE does nothing: the dGPU stays powered while the driver is loaded. */
void NV_API_CALL nv_allow_runtime_suspend(nv_state_t *nv)    { (void)nv; }
void NV_API_CALL nv_disallow_runtime_suspend(nv_state_t *nv) { (void)nv; }

/* --- connections (nv_file_private_t) ------------------------------------------------------------------------- */

static nvxnu_file_t *files;  /* every open connection */
static void *files_lock;     /* kpi spin lock; created on first open (thread context) */

static NvU64 files_take(void)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    nvxnu_kpi_spin_lock(files_lock);
    return (NvU64)prev;
}

static void files_drop(NvU64 prev)
{
    nvxnu_kpi_spin_unlock(files_lock);
    nvxnu_kpi_set_interrupts((int)prev);
}

/* nv_free_file_private: a post the RM started on this connection (event_posting_refcount, os.c) must finish first;
 * then the queued events and the connection's mapping records go. */
static void file_free(nvxnu_file_t *f)
{
    nvxnu_event_node_t *e;

    while (nv_event_posting_refcount_read(&f->nvfp) != 0) {
        if (nvxnu_may_sleep())
            nvxnu_kpi_sleep_ms(1);
    }
    e = f->event_head;
    while (e != NULL) {
        nvxnu_event_node_t *n = e->next;
        os_free_mem(e);
        e = n;
    }
    while (f->file_mapping_list != NULL) {
        nv_alloc_mapping_list_node_t *node = f->file_mapping_list;

        f->file_mapping_list = node->pNext;
        if (node->context.memArea.pRanges != NULL)
            os_free_mem(node->context.memArea.pRanges);
        os_free_mem(node);
    }
    if (f->attached_gpus != NULL)
        os_free_mem(f->attached_gpus);
    if (f->file_va_lock != NULL)
        os_free_rwlock(f->file_va_lock);
    if (f->fp_lock != NULL)
        nvxnu_kpi_spin_free(f->fp_lock);
    os_free_mem(f);
}

nvxnu_file_t *nvxnu_file_open(nvxnu_gpu_t *gpu, NvS32 id)
{
    nvxnu_file_t *f;
    NvU64 s;

    if (files_lock == NULL && (files_lock = nvxnu_kpi_spin_alloc()) == NULL)
        return NULL;
    if (os_alloc_mem((void **)&f, sizeof(*f)) != NV_OK)
        return NULL;
    os_mem_set(f, 0, sizeof(*f));
    f->id = id;
    f->gpu = gpu;
    f->refs = 1;
    f->pid = nvxnu_kpi_current_pid();
    f->fp_lock = nvxnu_kpi_spin_alloc();
    f->file_va_lock = os_alloc_rwlock();
    if (f->fp_lock == NULL || f->file_va_lock == NULL) {
        file_free(f);
        return NULL;
    }
    s = files_take();
    f->next = files;
    files = f;
    files_drop(s);
    return f;
}

static void file_unref(nvxnu_file_t *f)
{
    nvxnu_file_t **pp;
    int last;
    NvU64 s = files_take();

    last = (--f->refs == 0);
    if (last) {
        for (pp = &files; *pp != NULL; pp = &(*pp)->next) {
            if (*pp == f) {
                *pp = f->next;
                break;
            }
        }
    }
    files_drop(s);
    if (last)
        file_free(f);
}

void nvxnu_file_close(nvxnu_file_t *file)
{
    file_unref(file);
}

/* --- ownership, for NVGAccelerator (include/nvg_rm_ptrs.h) ------------------------------------------------------ */

void nvxnu_file_set_owner(nvxnu_file_t *file, void *task)
{
    NvU64 s = files_take();

    file->owner_task = task;
    files_drop(s);
}

/* The RM's client handles are unique while allocated, so a handle is on at most one connection. Past the table's
 * size the connection is marked: its owner queries then answer -E2BIG rather than a wrong "not found". */
void nvxnu_file_client_add(nvxnu_file_t *file, NvU32 hClient)
{
    NvU64 s = files_take();

    if (file->nclients < sizeof(file->clients) / sizeof(file->clients[0]))
        file->clients[file->nclients++] = hClient;
    else
        file->clients_overflow = NV_TRUE;
    files_drop(s);
}

void nvxnu_file_client_remove(nvxnu_file_t *file, NvU32 hClient)
{
    NvU32 i;
    NvU64 s = files_take();

    for (i = 0; i < file->nclients; i++) {
        if (file->clients[i] == hClient) {
            file->clients[i] = file->clients[--file->nclients];
            break;
        }
    }
    files_drop(s);
}

NvU32 nvxnu_file_clients(nvxnu_file_t *file, NvU32 *out, NvU32 max)
{
    NvU32 i, n;
    NvU64 s = files_take();

    n = file->nclients < max ? file->nclients : max;
    for (i = 0; i < n; i++)
        out[i] = file->clients[i];
    files_drop(s);
    return n;
}

int nvxnu_file_client_owner(NvU32 hClient, NvS32 *id, void **task, unsigned int *pid)
{
    nvxnu_file_t *f;
    int rc = -NVXNU_ENOENT, overflow = 0;
    NvU64 s;
    NvU32 i;

    if (files_lock == NULL || hClient == 0)
        return -NVXNU_ENOENT;
    s = files_take();
    for (f = files; f != NULL && rc != 0; f = f->next) {
        if (f->clients_overflow)
            overflow = 1;
        for (i = 0; i < f->nclients; i++) {
            if (f->clients[i] == hClient) {
                *id = f->id;
                *task = f->owner_task;
                *pid = f->pid;
                rc = 0;
                break;
            }
        }
    }
    files_drop(s);
    return (rc != 0 && overflow) ? -NVXNU_E2BIG : rc;
}

int nvxnu_file_conn_owner(NvS32 id, void **task, unsigned int *pid)
{
    nvxnu_file_t *f;
    NvU64 s;

    if (files_lock == NULL)
        return -NVXNU_ENOENT;
    s = files_take();
    for (f = files; f != NULL; f = f->next) {
        if (f->id == id) {
            *task = f->owner_task;
            *pid = f->pid;
            break;
        }
    }
    files_drop(s);
    return f != NULL ? 0 : -NVXNU_ENOENT;
}

/* Linux resolves an fd of an NVIDIA device file and holds the file; here the "fd" is the RMT connection index, and
 * the lookup holds the connection. NULL when no open connection has that index. */
nv_file_private_t *NV_API_CALL nv_get_file_private(NvS32 fd, void **os_private)
{
    nvxnu_file_t *f;
    NvU64 s;

    if (files_lock == NULL)
        return NULL;
    s = files_take();
    for (f = files; f != NULL; f = f->next) {
        if (f->id == fd) {
            f->refs++;
            break;
        }
    }
    files_drop(s);
    if (f == NULL)
        return NULL;
    *os_private = f;
    return &f->nvfp;
}

void NV_API_CALL nv_put_file_private(void *os_private)
{
    file_unref(os_private);
}

nv_state_t *NV_API_CALL nv_get_state_ptr_from_nvfp(nv_file_private_t *nvfp)
{
    if (nvfp == NULL || nvxnu_file_of(nvfp)->gpu == NULL)
        return NULL;
    return &nvxnu_file_of(nvfp)->gpu->nv;
}

/* Linux asks whether the calling process holds an open file of this GPU; here, an open RMT connection. */
NvBool NV_API_CALL nv_is_gpu_accessible(nv_state_t *nv)
{
    unsigned int pid = nvxnu_kpi_current_pid();
    nvxnu_file_t *f;
    NvU64 s;

    if (files_lock == NULL)
        return NV_FALSE;
    s = files_take();
    for (f = files; f != NULL; f = f->next)
        if (f->pid == pid && f->gpu == nvxnu_gpu_of(nv))
            break;
    files_drop(s);
    return f != NULL ? NV_TRUE : NV_FALSE;
}

/* os_info is what the RMT glue hands the RM as the client's OS information: the connection (nvxnu_file_t), where
 * Linux hands the struct file. It matches when it is an open connection of this GPU. */
NvBool NV_API_CALL nv_match_gpu_os_info(nv_state_t *nv, void *os_info)
{
    nvxnu_file_t *f;
    NvBool match = NV_FALSE;
    NvU64 s;

    if (os_info == NULL || files_lock == NULL)
        return NV_FALSE;
    s = files_take();
    for (f = files; f != NULL; f = f->next) {
        if (f == os_info) {
            match = (f->gpu == nvxnu_gpu_of(nv)) ? NV_TRUE : NV_FALSE;
            break;
        }
    }
    files_drop(s);
    return match;
}

nv_alloc_mapping_list_node_t **NV_API_CALL nv_acquire_file_va(nv_file_private_t *nvfp, NvBool bWrite)
{
    nvxnu_file_t *f = nvxnu_file_of(nvfp);

    if (bWrite)
        (void)os_acquire_rwlock_write(f->file_va_lock);
    else
        (void)os_acquire_rwlock_read(f->file_va_lock);
    return &f->file_mapping_list;
}

void NV_API_CALL nv_release_file_va(nv_file_private_t *nvfp, NvBool bWrite)
{
    nvxnu_file_t *f = nvxnu_file_of(nvfp);

    if (bWrite)
        os_release_rwlock_write(f->file_va_lock);
    else
        os_release_rwlock_read(f->file_va_lock);
}

/* --- events ---------------------------------------------------------------------------------------------------- */

static NvU64 fp_take(nvxnu_file_t *f)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    nvxnu_kpi_spin_lock(f->fp_lock);
    return (NvU64)prev;
}

static void fp_drop(nvxnu_file_t *f, NvU64 prev)
{
    nvxnu_kpi_spin_unlock(f->fp_lock);
    nvxnu_kpi_set_interrupts((int)prev);
}

/* May run in atomic context (Linux allocates the node with GFP_ATOMIC); a failed allocation drops the event, as
 * on Linux. */
void NV_API_CALL nv_post_event(nv_event_t *event, NvHandle handle, NvU32 index, NvU32 info32, NvU16 info16,
                               NvBool data_valid)
{
    nvxnu_file_t *f = nvxnu_file_of(event->nvfp);
    nvxnu_event_node_t *n = NULL;
    NvU64 s;

    if (data_valid && os_alloc_mem((void **)&n, sizeof(*n)) != NV_OK)
        return;
    s = fp_take(f);
    if (n != NULL) {
        n->next = NULL;
        n->event = *event;
        n->event.hObject = handle;
        n->event.index = index;
        n->event.info32 = info32;
        n->event.info16 = info16;
        if (f->event_tail != NULL)
            f->event_tail->next = n;
        if (f->event_head == NULL)
            f->event_head = n;
        f->event_tail = n;
    } else {
        f->dataless_event_pending = NV_TRUE;
    }
    fp_drop(f, s);
    nvxnu_kpi_wakeup(&f->event_head, 0);
}

NvS32 NV_API_CALL nv_get_event(nv_file_private_t *nvfp, nv_event_t *event, NvU32 *pending)
{
    nvxnu_file_t *f = nvxnu_file_of(nvfp);
    nvxnu_event_node_t *n;
    NvU64 s;

    if (f->event_head == NULL)
        return NV_ERR_GENERIC;
    s = fp_take(f);
    n = f->event_head;
    if (n == NULL) {
        fp_drop(f, s);
        return NV_ERR_GENERIC;
    }
    *event = n->event;
    if (f->event_tail == n)
        f->event_tail = NULL;
    f->event_head = n->next;
    *pending = (f->event_head != NULL);
    fp_drop(f, s);
    os_free_mem(n);
    return NV_OK;
}

int nvxnu_file_wait_event(nvxnu_file_t *f, NvU64 timeout_ns)
{
    int r = 0;

    nvxnu_kpi_spin_lock(f->fp_lock);
    while (f->event_head == NULL && !f->dataless_event_pending && !f->waits_cancelled) {
        r = nvxnu_kpi_spin_sleep_timeout(f->fp_lock, &f->event_head, 1, timeout_ns);
        if (r != 0)
            break;
    }
    if (r == 0 && f->waits_cancelled && f->event_head == NULL && !f->dataless_event_pending)
        r = 1;  /* closing: the wait ends as if interrupted, as Linux's poll on a released file */
    if (r == 0)
        f->dataless_event_pending = NV_FALSE;
    nvxnu_kpi_spin_unlock(f->fp_lock);
    return r;
}

/* The RMT user client's close (K1 boot, 2026-12-04): a thread of the same process blocked in an event wait kept
 * IOServiceClose waiting for the whole timeout. Close now wakes it first. */
void nvxnu_file_cancel_waits(nvxnu_file_t *f)
{
    NvU64 s = fp_take(f);

    f->waits_cancelled = NV_TRUE;
    fp_drop(f, s);
    nvxnu_kpi_wakeup(&f->event_head, 0);
}

/* --- reporting with no Linux-only consumer -------------------------------------------------------------------- */

/* Linux feeds a tracepoint per level and rejects an unknown level; there are no tracepoints here. */
NV_STATUS NV_API_CALL nv_emit_tracepoint_gpu_op_event(nv_state_t *nv, const nv_gpu_op_event_t *op_event)
{
    (void)nv;
    switch (op_event->log_level) {
    case GPU_OPERATIONAL_EVENT_LOG_LEVEL_ERROR:
    case GPU_OPERATIONAL_EVENT_LOG_LEVEL_WARNING:
    case GPU_OPERATIONAL_EVENT_LOG_LEVEL_NOTICE:
    case GPU_OPERATIONAL_EVENT_LOG_LEVEL_DIAGNOSTIC:
    case GPU_OPERATIONAL_EVENT_LOG_LEVEL_TELEMETRY:
        return NV_OK;
    default:
        return NV_ERR_INVALID_ARGUMENT;
    }
}

/* Linux asks the NVLink capability driver for the fabric-management capability; with no NVLink fabric there is no
 * capability to grant, which Linux reports the same way. */
NV_STATUS NV_API_CALL nv_acquire_fabric_mgmt_cap(int fd, int *duped_fd)
{
    (void)fd;
    *duped_fd = -1;
    return NV_ERR_INSUFFICIENT_PERMISSIONS;
}
