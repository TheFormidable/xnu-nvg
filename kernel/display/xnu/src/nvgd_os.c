/*
 * NVGDisplay (D1): the OS layer of NVIDIA's NVKMS on XNU, NVIDIA side.
 *
 * Implements every function of nvidia-modeset-os-interface.h (620.70.06) that the unmodified NVKMS core references
 * (the 59 nvkms_* of kernel/display/d0's undefined list), plus the module start and stop and the KAPI exports that
 * nvidia-modeset-linux.c provides. Behaviour follows nvidia-modeset-linux.c (read to learn the behaviour, not
 * copied); every difference is on purpose and listed in 2508c38b:docs/historico/diseno/D0-D1-nvgdisplay.md:
 * - D-D3: XNU primitives come from NVGRM's nvxnu_kpi.h (NVGDisplay links against NVGRM), plus nvgd_kpi.h.
 * - D-D5: one worker thread (nvkms_kthread_q). Ref-ptr timers, which NVKMS asks for from the RM's callback
 *   context, come from a preallocated pool: no allocation in that context. An empty pool refuses, as GFP_ATOMIC can.
 * - D-D6: no user-space NVKMS clients (no /dev/nvidia-modeset); the only client is KAPI.
 * - D-D7: module parameters keep Linux's defaults; boot-args nvgd_<name> override them.
 * - D-D8: no Tegra syncpoints, no backlight class, no extcon: the answers Linux gives without them.
 *
 * Compiled with the NVKMS core's own flags (those of src/nvkms.c). Includes NVIDIA headers and nvxnu_kpi.h only.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvidia-modeset-os-interface.h"
#include "nvkms.h"
#include "nvkms-ioctl.h"
#include "nvkms-kapi.h"
#include "nvUnixVersion.h"
#include "kernel-open/common/inc/nv-modeset-interface.h"
#include "nvxnu_kpi.h"
#include "nvgd_kpi.h"
#include "nvgd_glue.h"
#include "nvgd_q.h"
#include "nvgd_fb.h"
#include "nvgd_display.h"
#include "nvgd_console.h"

#define NVGD_LOG_PREFIX "nvidia-modeset: "

/* Linux errno values NVKMS and KAPI callers compare against. */
#define NVGD_EINVAL 22
#define NVGD_EFAULT 14
#define NVGD_ENOMEM 12
#define NVGD_EPERM  1

#if defined(NVGD_HOST_TEST)
#include "nvgd_test.h"
#endif

/* --- module parameters (D-D7) ------------------------------------------------------------------------------ */

static struct {
    NvBool output_rounding_fix;
    NvBool disable_hdmi_frl;
    NvBool disable_vrr_memclk_switch;
    NvBool hdmi_deepcolor;
    unsigned int max_output_color_depth;
    NvBool opportunistic_display_sync;
    unsigned int debug_force_color_space;
    NvBool enable_overlay_layers;
    NvBool opportunistic_flip_sync;
    int fail_malloc_num;
    int force_frl_rate;
    NvBool conceal_vrr_caps;
    NvBool enhanced_pcon_support;
    int fail_alloc_core_channel_method;
    int debug;
} params;

static void params_defaults(void)
{
    /* nvidia-modeset-linux.c 620.70.06 module_param defaults */
    params.output_rounding_fix = NV_TRUE;
    params.disable_hdmi_frl = NV_FALSE;
    params.disable_vrr_memclk_switch = NV_FALSE;
    params.hdmi_deepcolor = NV_TRUE;
    params.max_output_color_depth = 10;
    params.opportunistic_display_sync = NV_TRUE;
    params.debug_force_color_space = NVKMS_DEBUG_FORCE_COLOR_SPACE_NONE;
    params.enable_overlay_layers = NV_TRUE;
    params.opportunistic_flip_sync = NV_TRUE;
    params.fail_malloc_num = -1;
    params.force_frl_rate = 0;
    params.conceal_vrr_caps = NV_FALSE;
    params.enhanced_pcon_support = NV_FALSE;
    params.fail_alloc_core_channel_method = -1;
    params.debug = 0;
}

static NvBool parse_int(const char *s, int *out)
{
    long v = 0;
    int neg = 0, any = 0;

    if (*s == '-') {
        neg = 1;
        s++;
    }
    for (; *s >= '0' && *s <= '9'; s++) {
        v = v * 10 + (*s - '0');
        if (v > 0x7fffffff)
            return NV_FALSE;
        any = 1;
    }
    if (!any || *s != '\0')
        return NV_FALSE;
    *out = (int)(neg ? -v : v);
    return NV_TRUE;
}

static void param_int(const char *name, int *val)
{
    char buf[16];
    int v;

    if (nvxnu_kpi_boot_arg(name, buf, sizeof(buf)) == 1 && parse_int(buf, &v))
        *val = v;
}

static void param_bool(const char *name, NvBool *val)
{
    int v = *val ? 1 : 0;

    param_int(name, &v);
    *val = (v != 0) ? NV_TRUE : NV_FALSE;
}

static void param_uint(const char *name, unsigned int *val)
{
    int v = (int)*val;

    param_int(name, &v);
    if (v >= 0)
        *val = (unsigned int)v;
}

static void params_from_boot_args(void)
{
    param_bool("nvgd_output_rounding_fix", &params.output_rounding_fix);
    param_bool("nvgd_disable_hdmi_frl", &params.disable_hdmi_frl);
    param_bool("nvgd_disable_vrr_memclk_switch", &params.disable_vrr_memclk_switch);
    param_bool("nvgd_hdmi_deepcolor", &params.hdmi_deepcolor);
    param_uint("nvgd_max_output_color_depth", &params.max_output_color_depth);
    param_bool("nvgd_opportunistic_display_sync", &params.opportunistic_display_sync);
    param_uint("nvgd_debug_force_color_space", &params.debug_force_color_space);
    param_bool("nvgd_enable_overlay_layers", &params.enable_overlay_layers);
    param_bool("nvgd_opportunistic_flip_sync", &params.opportunistic_flip_sync);
    param_int("nvgd_fail_malloc", &params.fail_malloc_num);
    param_int("nvgd_force_frl_rate", &params.force_frl_rate);
    param_bool("nvgd_conceal_vrr_caps", &params.conceal_vrr_caps);
    param_bool("nvgd_enhanced_pcon_support", &params.enhanced_pcon_support);
    param_int("nvgd_fail_alloc_core_channel", &params.fail_alloc_core_channel_method);
    param_int("nvgd_debug", &params.debug);
}

NvBool nvkms_test_fail_alloc_core_channel(enum NvKmsFailAllocCoreChannelMethod method)
{
    if ((int)method != params.fail_alloc_core_channel_method)
        return NV_FALSE;
    nvkms_log(NVKMS_LOG_LEVEL_INFO, NVGD_LOG_PREFIX, "Failing core channel allocation as asked");
    return NV_TRUE;
}

enum NvKmsFrlRateForce nvkms_force_frl_rate(void)
{
    switch (params.force_frl_rate) {
    case 2:
        return NVKMS_FRL_RATE_FORCE_MAX_DSC;
    case 1:
        return NVKMS_FRL_RATE_FORCE_MAX;
    }
    return NVKMS_FRL_RATE_FORCE_NONE;
}

NvBool nvkms_conceal_vrr_caps(void)            { return params.conceal_vrr_caps; }
NvBool nvkms_enhanced_pcon_support(void)       { return params.enhanced_pcon_support; }
NvBool nvkms_output_rounding_fix(void)         { return params.output_rounding_fix; }
NvBool nvkms_disable_hdmi_frl(void)            { return params.disable_hdmi_frl; }
NvBool nvkms_disable_vrr_memclk_switch(void)   { return params.disable_vrr_memclk_switch; }
NvBool nvkms_hdmi_deepcolor(void)              { return params.hdmi_deepcolor; }
NvBool nvkms_opportunistic_display_sync(void)  { return params.opportunistic_display_sync; }
NvBool nvkms_enable_overlay_layers(void)       { return params.enable_overlay_layers; }
NvBool nvkms_opportunistic_flip_sync(void)     { return params.opportunistic_flip_sync; }
NvBool nvkms_debug_logging(void)               { return params.debug != 0; }

NvU32 nvkms_max_output_color_bpc(void)
{
    switch (params.max_output_color_depth) {
    case 6:
        return 6;
    case 8:
        return 8;
    case 12:
        return 12;
    default:
        return 10;
    }
}

enum NvKmsDebugForceColorSpace nvkms_debug_force_color_space(void)
{
    if (params.debug_force_color_space >= NVKMS_DEBUG_FORCE_COLOR_SPACE_MAX)
        return NVKMS_DEBUG_FORCE_COLOR_SPACE_NONE;
    return (enum NvKmsDebugForceColorSpace)params.debug_force_color_space;
}

/* D-D8: no extcon, no Tegra syncpoints (Linux without CONFIG_EXTCON_DISP_CABLE_STATE or nvhost). */
void nvkms_extcon_report_hdmi(NvBool state) { (void)state; }
void nvkms_extcon_report_hdmi_audio(NvBool state) { (void)state; }
NvBool nvkms_kernel_supports_syncpts(void) { return NV_FALSE; }
NvBool nvkms_syncpt_op(enum NvKmsSyncPtOp op, NvKmsSyncPtOpParams *p) { (void)op; (void)p; return NV_FALSE; }

/* --- memory, strings, time, logging ---------------------------------------------------------------------- */

static volatile int alloc_called_count;

void *nvkms_alloc(size_t size, NvBool zero)
{
    void *p;

    if (params.fail_malloc_num >= 0) {
        int this_alloc = __atomic_fetch_add(&alloc_called_count, 1, __ATOMIC_RELAXED);
        if (this_alloc == params.fail_malloc_num) {
            nvkms_log(NVKMS_LOG_LEVEL_WARN, NVGD_LOG_PREFIX, "Failing an allocation as asked (nvgd_fail_malloc)");
            return NULL;
        }
    }
    /* nvxnu_kpi_alloc takes any size (IOMalloc); Linux splits kmalloc/vmalloc at a page only for its allocators. */
    p = nvxnu_kpi_alloc(size == 0 ? 1 : size);
    if (zero && p != NULL)
        __builtin_memset(p, 0, size);
    return p;
}

void nvkms_free(void *ptr, size_t size)
{
    if (ptr != NULL)
        nvxnu_kpi_free(ptr, size == 0 ? 1 : size);
}

void *nvkms_memset(void *ptr, NvU8 c, size_t size)          { return __builtin_memset(ptr, c, size); }
void *nvkms_memcpy(void *dest, const void *src, size_t n)   { return __builtin_memcpy(dest, src, n); }
void *nvkms_memmove(void *dest, const void *src, size_t n)  { return __builtin_memmove(dest, src, n); }
int   nvkms_memcmp(const void *s1, const void *s2, size_t n) { return __builtin_memcmp(s1, s2, n); }
size_t nvkms_strlen(const char *s)                          { return __builtin_strlen(s); }
int   nvkms_strcmp(const char *s1, const char *s2)          { return __builtin_strcmp(s1, s2); }

void nvkms_usleep(NvU64 usec)
{
    /* As Linux: a busy wait below a millisecond, otherwise a sleep rounded to milliseconds and capped at 0xFFF. */
    if (usec < 1000) {
        nvxnu_kpi_spin_delay_us((unsigned int)usec);
    } else {
        NvU64 msec = (usec + 500) / 1000;
        nvxnu_kpi_sleep_ms((unsigned int)(msec & 0xFFF));
    }
}

NvU64 nvkms_get_usec(void)
{
    return nvxnu_kpi_uptime_ns() / 1000;
}

int nvkms_copyin(void *kptr, NvU64 uaddr, size_t n)
{
    if (!nvKmsNvU64AddressIsSafe(uaddr))
        return -NVGD_EINVAL;
    return nvxnu_kpi_copyin(nvKmsNvU64ToPointer(uaddr), kptr, n) == 0 ? 0 : -NVGD_EFAULT;
}

int nvkms_copyout(NvU64 uaddr, const void *kptr, size_t n)
{
    if (!nvKmsNvU64AddressIsSafe(uaddr))
        return -NVGD_EINVAL;
    return nvxnu_kpi_copyout(kptr, nvKmsNvU64ToPointer(uaddr), n) == 0 ? 0 : -NVGD_EFAULT;
}

void nvkms_yield(void)
{
    nvgd_kpi_yield();
}

void nvkms_dump_stack(void)
{
    nvxnu_kpi_backtrace("nvidia-modeset");
}

int nvkms_vsnprintf(char *str, size_t size, const char *format, va_list ap)
{
    return nvxnu_kpi_vsnprintf(str, size, format, ap);
}

int nvkms_snprintf(char *str, size_t size, const char *format, ...)
{
    int ret;
    va_list ap;

    va_start(ap, format);
    ret = nvxnu_kpi_vsnprintf(str, size, format, ap);
    va_end(ap);
    return ret;
}

/* D-D15: the layer's own copy of every line it logs, readable with ioreg (the nub's nvg-log property). The second
 * K1 boot showed none of these lines in the unified log (early boot, kextlog=0x7E flooding the kernel's buffers), so
 * the boot can be read back without depending on it. A circular buffer under a spin lock: valid in any context. */
#define NVGD_LOG_RING 32768u
static struct {
    void         *lock;
    unsigned int  start, len;
    char          buf[NVGD_LOG_RING];
} log_ring;

void nvgd_log_init(void)
{
    if (log_ring.lock == NULL)
        log_ring.lock = nvxnu_kpi_spin_alloc();
    log_ring.start = log_ring.len = 0;
}

void nvgd_log_fini(void)
{
    if (log_ring.lock != NULL)
        nvxnu_kpi_spin_free(log_ring.lock);
    log_ring.lock = NULL;
}

static void log_ring_put(const char *line)
{
    unsigned int n = (unsigned int)nvkms_strlen(line), i;

    if (log_ring.lock == NULL || n == 0)
        return;
    if (n > NVGD_LOG_RING) {
        line += n - NVGD_LOG_RING;
        n = NVGD_LOG_RING;
    }
    nvxnu_kpi_spin_lock(log_ring.lock);
    for (i = 0; i < n; i++) {
        if (log_ring.len == NVGD_LOG_RING) {   /* full: drop the oldest byte */
            log_ring.start = (log_ring.start + 1) % NVGD_LOG_RING;
            log_ring.len--;
        }
        log_ring.buf[(log_ring.start + log_ring.len) % NVGD_LOG_RING] = line[i];
        log_ring.len++;
    }
    nvxnu_kpi_spin_unlock(log_ring.lock);
}

unsigned int nvgd_log_copy(char *buf, unsigned int size)
{
    unsigned int n, skip, i;

    if (buf == NULL || size == 0)
        return 0;
    buf[0] = 0;
    if (log_ring.lock == NULL)
        return 0;
    nvxnu_kpi_spin_lock(log_ring.lock);
    n = log_ring.len < size - 1 ? log_ring.len : size - 1;   /* the newest n bytes */
    skip = log_ring.len - n;
    for (i = 0; i < n; i++)
        buf[i] = log_ring.buf[(log_ring.start + skip + i) % NVGD_LOG_RING];
    nvxnu_kpi_spin_unlock(log_ring.lock);
    buf[n] = 0;
    return n;
}

void nvkms_log(const int level, const char *gpuPrefix, const char *msg)
{
    const char *levelPrefix;
    char line[512];

    switch (level) {
    case NVKMS_LOG_LEVEL_WARN:
        levelPrefix = "WARNING: ";
        break;
    case NVKMS_LOG_LEVEL_ERROR:
        levelPrefix = "ERROR: ";
        break;
    default:
        levelPrefix = "";
        break;
    }
    (void)nvkms_snprintf(line, sizeof(line), "%s%s%s%s\n", NVGD_LOG_PREFIX, levelPrefix,
                         gpuPrefix != NULL ? gpuPrefix : "", msg != NULL ? msg : "");
    nvxnu_kpi_log(line);
    log_ring_put(line);
}

/* --- locks --------------------------------------------------------------------------------------------------
 * nvkms_lock and nvkms_sema are Linux counting semaphores of 1: a down may be released by another thread, so they
 * are built from a spin lock and a sleep, not from a mutex. nvkms_pm_lock is a sleepable reader/writer lock. */

struct nvkms_sema_t {
    void *spin;
    int   count;
};

static int sema_init(struct nvkms_sema_t *s, int count)
{
    s->count = count;
    s->spin = nvxnu_kpi_spin_alloc();
    return s->spin != NULL ? 0 : -1;
}

static void sema_fini(struct nvkms_sema_t *s)
{
    if (s->spin != NULL)
        nvxnu_kpi_spin_free(s->spin);
    s->spin = NULL;
}

static void sema_down(struct nvkms_sema_t *s)
{
    nvxnu_kpi_spin_lock(s->spin);
    while (s->count == 0)
        (void)nvxnu_kpi_spin_sleep(s->spin, s, 0);
    s->count--;
    nvxnu_kpi_spin_unlock(s->spin);
}

static void sema_up(struct nvkms_sema_t *s)
{
    nvxnu_kpi_spin_lock(s->spin);
    s->count++;
    nvxnu_kpi_spin_unlock(s->spin);
    nvxnu_kpi_wakeup(s, 1);
}

nvkms_sema_handle_t *nvkms_sema_alloc(void)
{
    struct nvkms_sema_t *s = nvkms_alloc(sizeof(*s), NV_TRUE);

    if (s != NULL && sema_init(s, 1) != 0) {
        nvkms_free(s, sizeof(*s));
        s = NULL;
    }
    return s;
}

void nvkms_sema_free(nvkms_sema_handle_t *sema)
{
    if (sema == NULL)
        return;
    sema_fini(sema);
    nvkms_free(sema, sizeof(*sema));
}

void nvkms_sema_down(nvkms_sema_handle_t *sema) { sema_down(sema); }
void nvkms_sema_up(nvkms_sema_handle_t *sema)   { sema_up(sema); }

static struct nvkms_sema_t nvkms_lock;
static void *nvkms_pm_lock;   /* nvxnu_kpi rw lock */

static int  pm_read_trylock(void) { return nvxnu_kpi_rw_try_shared(nvkms_pm_lock) ? 0 : 1; }  /* 0 when taken */
static void pm_read_lock(void)    { nvxnu_kpi_rw_lock_shared(nvkms_pm_lock); }
static void pm_read_unlock(void)  { nvxnu_kpi_rw_unlock_shared(nvkms_pm_lock); }
static void pm_write_lock(void)   { nvxnu_kpi_rw_lock_exclusive(nvkms_pm_lock); }
static void pm_write_unlock(void) { nvxnu_kpi_rw_unlock_exclusive(nvkms_pm_lock); }

/* --- the worker queue -------------------------------------------------------------------------------------- */

static nvgd_q_t nvkms_kthread_q;
static struct nvgd_stats stats;

/* --- the RM ------------------------------------------------------------------------------------------------ */

static nvidia_modeset_rm_ops_t rm_ops;
static NV_STATUS (*rm_ops_source)(nvidia_modeset_rm_ops_t *) = nvidia_get_rm_ops;

#if defined(NVGD_HOST_TEST)
void nvgd_os_set_rm_ops_source(NV_STATUS (*get)(nvidia_modeset_rm_ops_t *))
{
    rm_ops_source = get;
}
#endif

static void nvkms_suspend(NvU32 gpuId)
{
    nvKmsKapiSuspendResume(NV_TRUE);
    if (gpuId == 0)
        pm_write_lock();
    sema_down(&nvkms_lock);
    nvKmsSuspend(gpuId);
    sema_up(&nvkms_lock);
}

static void nvkms_resume(NvU32 gpuId)
{
    sema_down(&nvkms_lock);
    nvKmsResume(gpuId);
    sema_up(&nvkms_lock);
    if (gpuId == 0)
        pm_write_unlock();
    nvKmsKapiSuspendResume(NV_FALSE);
}

static void nvkms_remove(NvU32 gpuId)
{
    nvKmsKapiRemove(gpuId);
}

static void nvkms_probe(const nv_gpu_info_t *gpu_info)
{
    nvKmsKapiProbe(gpu_info);
}

static const nvidia_modeset_callbacks_t nvkms_rm_callbacks = {
    .suspend = nvkms_suspend,
    .resume  = nvkms_resume,
    .remove  = nvkms_remove,
    .probe   = nvkms_probe,
};

static int nvkms_alloc_rm(void)
{
    char msg[160];

    __builtin_memset(&rm_ops, 0, sizeof(rm_ops));
    rm_ops.version_string = NV_VERSION_STRING;
    if (rm_ops_source(&rm_ops) != NV_OK) {
        (void)nvkms_snprintf(msg, sizeof(msg), "Version mismatch: NVGRM(%s) NVGDisplay(%s)",
                             rm_ops.version_string != NULL ? rm_ops.version_string : "?", NV_VERSION_STRING);
        nvkms_log(NVKMS_LOG_LEVEL_ERROR, "", msg);
        return -NVGD_EINVAL;
    }
    if (rm_ops.set_callbacks(&nvkms_rm_callbacks) < 0) {
        nvkms_log(NVKMS_LOG_LEVEL_ERROR, "", "Failed to register callbacks");
        return -NVGD_EINVAL;
    }
    return 0;
}

static void nvkms_free_rm(void)
{
    if (rm_ops.set_callbacks != NULL)
        (void)rm_ops.set_callbacks(NULL);
    __builtin_memset(&rm_ops, 0, sizeof(rm_ops));
}

void nvkms_call_rm(void *ops)
{
    nvidia_modeset_stack_ptr stack = NULL;

    if (rm_ops.alloc_stack(&stack) != 0)
        return;
    __atomic_fetch_add(&stats.rm_calls, 1, __ATOMIC_RELAXED);
    rm_ops.op(stack, ops);
    rm_ops.free_stack(stack);
}

NvBool nvkms_open_gpu(NvU32 gpuId, NvBool reset_aware)
{
    nvidia_modeset_stack_ptr stack = NULL;
    NvBool ret;

    if (rm_ops.alloc_stack(&stack) != 0)
        return NV_FALSE;
    ret = rm_ops.open_gpu(gpuId, stack, reset_aware) == 0;
    rm_ops.free_stack(stack);
    return ret;
}

void nvkms_close_gpu(NvU32 gpuId, NvBool reset_aware)
{
    nvidia_modeset_stack_ptr stack = NULL;

    if (rm_ops.alloc_stack(&stack) != 0)
        return;
    rm_ops.close_gpu(gpuId, stack, reset_aware);
    rm_ops.free_stack(stack);
}

NvU32 nvkms_enumerate_gpus(nv_gpu_info_t *gpu_info)
{
    return rm_ops.enumerate_gpus(gpu_info);
}

NvBool nvkms_allow_write_combining(void)
{
    return rm_ops.system_info.allow_write_combining;
}

int nvgd_gpu_id_for_os_device(void *os_device, unsigned int *gpu_id)
{
    nv_gpu_info_t *info;
    NvU32 n, i;
    int found = 0;

    if (rm_ops.enumerate_gpus == NULL)
        return 0;
    info = nvkms_alloc(NV_MAX_GPUS * sizeof(*info), NV_TRUE);
    if (info == NULL)
        return 0;
    n = rm_ops.enumerate_gpus(info);
    for (i = 0; i < n; i++) {
        if (info[i].os_device_ptr == os_device) {
            *gpu_id = info[i].gpu_id;
            found = 1;
            break;
        }
    }
    nvkms_free(info, NV_MAX_GPUS * sizeof(*info));
    return found;
}

const char *nvgd_kapi_version(void)
{
    return NV_VERSION_STRING;
}

/* --- ref pointers ------------------------------------------------------------------------------------------ */

struct nvkms_ref_ptr {
    int   refcnt;   /* atomic */
    void *ptr;      /* guarded by nvkms_lock */
};

struct nvkms_ref_ptr *nvkms_alloc_ref_ptr(void *ptr)
{
    struct nvkms_ref_ptr *r = nvkms_alloc(sizeof(*r), NV_FALSE);

    if (r != NULL) {
        r->refcnt = 1;  /* the owner's reference */
        r->ptr = ptr;
    }
    return r;
}

void *nvkms_dec_ref(struct nvkms_ref_ptr *r)
{
    void *ptr = r->ptr;

    if (__atomic_sub_fetch(&r->refcnt, 1, __ATOMIC_ACQ_REL) == 0)
        nvkms_free(r, sizeof(*r));
    return ptr;
}

void nvkms_free_ref_ptr(struct nvkms_ref_ptr *r)
{
    if (r != NULL) {
        r->ptr = NULL;
        (void)nvkms_dec_ref(r);
    }
}

void nvkms_inc_ref(struct nvkms_ref_ptr *r)
{
    __atomic_add_fetch(&r->refcnt, 1, __ATOMIC_RELAXED);
}

/* --- timers -------------------------------------------------------------------------------------------------
 * A timer is an item of the worker queue, and when it has a delay also an nvxnu_kpi timer that queues the item
 * when it fires. The worker runs proc under nvkms_pm_lock (read) and nvkms_lock, as nvkms_kthread_q_callback. */

struct nvkms_timer_t {
    nvgd_q_item_t item;
    void         *ktimer;        /* nvxnu_kpi timer, NULL for an immediate timer */
    NvBool        cancel;
    NvBool        complete;
    NvBool        isRefPtr;
    NvBool        fromPool;      /* D-D5: returns to the pool instead of being freed */
    NvBool        armed;         /* started with a delay: the kpi timer queues the item */
    NvBool        fired;         /* the kpi timer queued the item (under timers.lock) */
    NvBool        dead;          /* module stop took it off the list before it fired (under timers.lock) */
    nvkms_timer_proc_t *proc;
    void         *dataPtr;
    NvU32         dataU32;
    struct nvkms_timer_t *prev, *next;   /* timers.list, under timers.lock */
};

static struct {
    void *lock;   /* spin */
    struct nvkms_timer_t *list;
} timers;

#define NVGD_REF_TIMER_POOL 256
static struct {
    void *lock;   /* spin */
    struct nvkms_timer_t *free;   /* linked through next */
    unsigned int nfree;
    struct nvkms_timer_t *block;
} ref_pool;

static void timers_add(struct nvkms_timer_t *t)
{
    t->prev = NULL;
    t->next = timers.list;
    if (timers.list != NULL)
        timers.list->prev = t;
    timers.list = t;
}

static void timers_del(struct nvkms_timer_t *t)
{
    if (t->prev != NULL)
        t->prev->next = t->next;
    else
        timers.list = t->next;
    if (t->next != NULL)
        t->next->prev = t->prev;
    t->prev = t->next = NULL;
}

static struct nvkms_timer_t *ref_pool_get(void)
{
    struct nvkms_timer_t *t;

    nvxnu_kpi_spin_lock(ref_pool.lock);
    t = ref_pool.free;
    if (t != NULL) {
        ref_pool.free = t->next;
        ref_pool.nfree--;
    }
    nvxnu_kpi_spin_unlock(ref_pool.lock);
    return t;
}

static void ref_pool_put(struct nvkms_timer_t *t)
{
    nvxnu_kpi_spin_lock(ref_pool.lock);
    t->next = ref_pool.free;
    ref_pool.free = t;
    ref_pool.nfree++;
    nvxnu_kpi_spin_unlock(ref_pool.lock);
}

static void timer_release(struct nvkms_timer_t *t)
{
    if (t->fromPool) {
        ref_pool_put(t);
        return;
    }
    if (t->ktimer != NULL)
        nvxnu_kpi_timer_free(t->ktimer);
    nvkms_free(t, sizeof(*t));
}

static void timer_worker(void *arg)
{
    struct nvkms_timer_t *t = arg;
    void *dataPtr;

    nvxnu_kpi_spin_lock(timers.lock);
    timers_del(t);
    nvxnu_kpi_spin_unlock(timers.lock);
    /* The kpi timer already fired (it queued this item); waiting makes sure its callback has returned. */
    if (t->armed)
        nvxnu_kpi_timer_cancel_wait(t->ktimer);
    __atomic_fetch_add(&stats.timers_queued, 1, __ATOMIC_RELAXED);

    pm_read_lock();
    sema_down(&nvkms_lock);
    if (t->isRefPtr) {
        dataPtr = nvkms_dec_ref(t->dataPtr);
        if (dataPtr == NULL)
            t->cancel = NV_TRUE;  /* the object it refers to is gone */
    } else {
        dataPtr = t->dataPtr;
    }
    if (!t->cancel) {
        t->proc(dataPtr, t->dataU32);
        t->complete = NV_TRUE;
    }
    if (t->isRefPtr || t->cancel)
        timer_release(t);
    sema_up(&nvkms_lock);
    pm_read_unlock();
}

static void ktimer_fired(void *arg)
{
    struct nvkms_timer_t *t = arg;
    NvBool go;

    nvxnu_kpi_spin_lock(timers.lock);
    go = !t->dead;
    if (go)
        t->fired = NV_TRUE;
    nvxnu_kpi_spin_unlock(timers.lock);
    if (go)
        (void)nvgd_q_schedule(&nvkms_kthread_q, &t->item);
}

static void timer_start(struct nvkms_timer_t *t, nvkms_timer_proc_t *proc, void *dataPtr, NvU32 dataU32,
                        NvBool isRefPtr, NvU64 usec)
{
    t->cancel = NV_FALSE;
    t->complete = NV_FALSE;
    t->isRefPtr = isRefPtr;
    t->fired = NV_FALSE;
    t->dead = NV_FALSE;
    t->armed = usec != 0;
    t->proc = proc;
    t->dataPtr = dataPtr;
    t->dataU32 = dataU32;
    nvgd_q_item_init(&t->item, timer_worker, t);
    nvxnu_kpi_spin_lock(timers.lock);
    timers_add(t);
    nvxnu_kpi_spin_unlock(timers.lock);
    if (usec == 0)
        (void)nvgd_q_schedule(&nvkms_kthread_q, &t->item);
    else
        nvxnu_kpi_timer_arm(t->ktimer, usec * 1000ULL);
}

nvkms_timer_handle_t *nvkms_alloc_timer(nvkms_timer_proc_t *proc, void *dataPtr, NvU32 dataU32, NvU64 usec)
{
    /* Thread context only, as on Linux. */
    struct nvkms_timer_t *t = nvkms_alloc(sizeof(*t), NV_TRUE);

    if (t == NULL)
        return NULL;
    if (usec != 0) {
        t->ktimer = nvxnu_kpi_timer_alloc(ktimer_fired, t);
        if (t->ktimer == NULL) {
            nvkms_free(t, sizeof(*t));
            return NULL;
        }
    }
    timer_start(t, proc, dataPtr, dataU32, NV_FALSE, usec);
    return t;
}

NvBool nvkms_alloc_timer_with_ref_ptr(nvkms_timer_proc_t *proc, struct nvkms_ref_ptr *ref_ptr, NvU32 dataU32,
                                      NvU64 usec)
{
    /* D-D5: called from the RM's callback context (Linux: a tasklet, GFP_ATOMIC). No allocation here: a pooled
     * timer, or a refusal when the pool is empty. Each pooled timer got its kpi timer when the pool was made, so a
     * delay works here as on Linux (a kernel timer armed from atomic context); 620.70.06's callers ask for 0 today. */
    struct nvkms_timer_t *t;

    if ((t = ref_pool_get()) == NULL) {
        __atomic_fetch_add(&stats.ref_timers_dropped, 1, __ATOMIC_RELAXED);
        return NV_FALSE;
    }
    nvkms_inc_ref(ref_ptr);
    timer_start(t, proc, ref_ptr, dataU32, NV_TRUE, usec);
    return NV_TRUE;
}

void nvkms_free_timer(nvkms_timer_handle_t *handle)
{
    struct nvkms_timer_t *t = handle;

    if (t == NULL)
        return;
    if (t->complete) {
        timer_release(t);
        return;
    }
    t->cancel = NV_TRUE;  /* the worker frees it when it runs (under nvkms_lock, as the caller) */
}

static void ref_pool_fini(void);

static int ref_pool_init(void)
{
    unsigned int i;

    ref_pool.lock = nvxnu_kpi_spin_alloc();
    if (ref_pool.lock == NULL)
        return -1;
    ref_pool.block = nvkms_alloc(NVGD_REF_TIMER_POOL * sizeof(*ref_pool.block), NV_TRUE);
    if (ref_pool.block == NULL) {
        nvxnu_kpi_spin_free(ref_pool.lock);
        ref_pool.lock = NULL;
        return -1;
    }
    ref_pool.free = NULL;
    ref_pool.nfree = 0;
    for (i = 0; i < NVGD_REF_TIMER_POOL; i++) {
        ref_pool.block[i].fromPool = NV_TRUE;
        ref_pool.block[i].ktimer = nvxnu_kpi_timer_alloc(ktimer_fired, &ref_pool.block[i]);
        if (ref_pool.block[i].ktimer == NULL) {
            ref_pool_fini();
            return -1;
        }
        ref_pool_put(&ref_pool.block[i]);
    }
    return 0;
}

static void ref_pool_fini(void)
{
    unsigned int i;

    if (ref_pool.block != NULL) {
        for (i = 0; i < NVGD_REF_TIMER_POOL; i++) {
            if (ref_pool.block[i].ktimer == NULL)
                continue;
            nvxnu_kpi_timer_cancel_wait(ref_pool.block[i].ktimer);
            nvxnu_kpi_timer_free(ref_pool.block[i].ktimer);
        }
        nvkms_free(ref_pool.block, NVGD_REF_TIMER_POOL * sizeof(*ref_pool.block));
    }
    ref_pool.block = NULL;
    ref_pool.free = NULL;
    ref_pool.nfree = 0;
    if (ref_pool.lock != NULL)
        nvxnu_kpi_spin_free(ref_pool.lock);
    ref_pool.lock = NULL;
}

/* Module stop: timers whose delay has not expired never reach the worker; take them off and free them, as
 * nvkms_exit does for kernel timers it deletes before they fire. */
static void timers_drain_unfired(void)
{
    for (;;) {
        struct nvkms_timer_t *t;

        nvxnu_kpi_spin_lock(timers.lock);
        for (t = timers.list; t != NULL; t = t->next) {
            if (t->armed && !t->fired)
                break;
        }
        if (t != NULL) {
            t->dead = NV_TRUE;
            timers_del(t);
        }
        nvxnu_kpi_spin_unlock(timers.lock);
        if (t == NULL)
            return;
        nvxnu_kpi_timer_cancel_wait(t->ktimer);  /* a callback already running sees dead and does nothing */
        if (t->isRefPtr)
            (void)nvkms_dec_ref(t->dataPtr);
        timer_release(t);
    }
}

void nvgd_get_stats(struct nvgd_stats *s)
{
    s->timers_queued = __atomic_load_n(&stats.timers_queued, __ATOMIC_RELAXED);
    s->ref_timers_dropped = __atomic_load_n(&stats.ref_timers_dropped, __ATOMIC_RELAXED);
    s->rm_calls = __atomic_load_n(&stats.rm_calls, __ATOMIC_RELAXED);
    s->ref_pool_free = 0;
    if (ref_pool.lock != NULL) {
        nvxnu_kpi_spin_lock(ref_pool.lock);
        s->ref_pool_free = ref_pool.nfree;
        nvxnu_kpi_spin_unlock(ref_pool.lock);
    }
    s->bar1_live = nvgd_fb_live();
}

/* --- clients ------------------------------------------------------------------------------------------------
 * D-D6: the only clients are KAPI's (NVGFramebuffer); there is no /dev/nvidia-modeset, so no user-space client. */

struct nvkms_per_open {
    void *data;
    enum NvKmsClientType type;
    nvgd_q_item_t event_item;   /* kernel clients: KAPI's event handler on the worker */
};

void *nvkms_get_per_open_data(int fd)
{
    (void)fd;  /* no file descriptor can name an NVKMS client here */
    return NULL;
}

NvBool nvkms_fd_is_nvidia_chardev(int fd)
{
    (void)fd;
    return NV_FALSE;
}

void nvkms_event_queue_changed(nvkms_per_open_handle_t *pOpenKernel, NvBool eventsAvailable)
{
    struct nvkms_per_open *popen = pOpenKernel;

    if (popen->type == NVKMS_CLIENT_KERNEL_SPACE && eventsAvailable)
        (void)nvgd_q_schedule(&nvkms_kthread_q, &popen->event_item);
}

static void kapi_event_worker(void *arg)
{
    nvKmsKapiHandleEventQueueChange(arg);
}

struct nvkms_per_open *nvkms_open_from_kapi(struct NvKmsKapiDevice *device)
{
    struct nvkms_per_open *popen;

    pm_read_lock();
    popen = nvkms_alloc(sizeof(*popen), NV_TRUE);
    if (popen != NULL) {
        popen->type = NVKMS_CLIENT_KERNEL_SPACE;
        nvgd_q_item_init(&popen->event_item, kapi_event_worker, device);
        sema_down(&nvkms_lock);
        popen->data = nvKmsOpen(nvxnu_kpi_current_pid(), NVKMS_CLIENT_KERNEL_SPACE, popen);
        sema_up(&nvkms_lock);
        if (popen->data == NULL) {
            nvkms_free(popen, sizeof(*popen));
            popen = NULL;
        }
    }
    pm_read_unlock();
    return popen;
}

void nvkms_close_from_kapi(struct nvkms_per_open *popen)
{
    pm_read_lock();
    sema_down(&nvkms_lock);
    nvKmsClose(popen->data);
    popen->data = NULL;
    sema_up(&nvkms_lock);
    /* Flush: no pending event item may run after popen is freed. */
    nvgd_q_flush(&nvkms_kthread_q);
    nvkms_free(popen, sizeof(*popen));
    pm_read_unlock();
}

static NvBool ioctl_common(struct nvkms_per_open *popen, NvU32 cmd, void *params_address, size_t size)
{
    NvBool ret = NV_FALSE;

    sema_down(&nvkms_lock);
    if (popen->data != NULL)
        ret = nvKmsIoctl(popen->data, cmd, (NvU64)(NvUPtr)params_address, size);
    sema_up(&nvkms_lock);
    return ret;
}

NvBool nvkms_ioctl_from_kapi(struct nvkms_per_open *popen, NvU32 cmd, void *params_address,
                             const size_t params_size)
{
    NvBool ret;

    pm_read_lock();
    ret = ioctl_common(popen, cmd, params_address, params_size);
    pm_read_unlock();
    return ret;
}

/* 620.85.02: the KAPI takes the PM read lock around its own work (nvkms-kapi-sync.c), as nvidia-modeset-linux.c. */
void nvkms_lock_pm_from_kapi(void)   { pm_read_lock(); }
void nvkms_unlock_pm_from_kapi(void) { pm_read_unlock(); }

NvBool nvkms_ioctl_from_kapi_try_pmlock(struct nvkms_per_open *popen, NvU32 cmd, void *params_address,
                                        const size_t params_size)
{
    NvBool ret;

    if (pm_read_trylock() != 0)  /* as Linux: the PM lock must be allowed to fail (NVIDIA bug 4432810) */
        return NV_FALSE;
    ret = ioctl_common(popen, cmd, params_address, params_size);
    pm_read_unlock();
    return ret;
}

/* D-D8: a desktop GPU has no backlight here; Linux returns NULL without a backlight class too. */
struct nvkms_backlight_device *nvkms_register_backlight(NvU32 gpu_id, NvU32 display_id, void *drv_priv,
                                                        NvU32 current_brightness)
{
    (void)gpu_id; (void)display_id; (void)drv_priv; (void)current_brightness;
    return NULL;
}

void nvkms_unregister_backlight(struct nvkms_backlight_device *nvkms_bd)
{
    (void)nvkms_bd;
}

/* --- KAPI exports (D-D9): what nvidia-modeset.ko exports to nvidia-drm, for NVGFramebuffer ---------------- */

NvBool nvKmsKapiGetFunctionsTable(struct NvKmsKapiFunctionsTable *funcsTable)
{
    return nvKmsKapiGetFunctionsTableInternal(funcsTable);
}

/* D-D12: the same three entry points as pointers, for NVGFramebuffer (nvgd_glue.h). */
int nvgd_display_ptrs_fill(struct nvgd_display_ptrs *p)
{
    if (p == NULL || p->abi != NVGD_DISPLAY_PTRS_ABI)
        return 0;
    p->get_functions_table = (void *)nvKmsKapiGetFunctionsTable;
    p->mem_bar1 = (void *)nvg_display_mem_bar1;
    p->mem_bar1_put = (void *)nvg_display_mem_bar1_put;
    return 1;
}

int nvgd_display_flip_notifier_fill(struct nvgd_display_flip_notifier *n)
{
    if (n == NULL || n->abi != NVGD_DISPLAY_FLIP_NOTIFIER_ABI)
        return 0;
    n->fn = (void *)nvg_display_flip_notifier;
    return 1;
}

int nvgd_display_mem_rm_fill(struct nvgd_display_mem_rm *a)
{
    NvU32 c = 0, m = 0;
    if (a == NULL) return 0;
    a->h_client = a->h_memory = 0;
    if (!a->device || !a->memory ||
        !nvg_display_mem_rm((struct NvKmsKapiDevice *)a->device, (struct NvKmsKapiMemory *)a->memory, &c, &m) ||
        !c || !m)
        return 0;
    a->h_client = c;
    a->h_memory = m;
    return 1;
}

NvU32 nvKmsKapiF16ToF32(NvU16 a)                       { return nvKmsKapiF16ToF32Internal(a); }
NvU16 nvKmsKapiF32ToF16(NvU32 a)                       { return nvKmsKapiF32ToF16Internal(a); }
NvU32 nvKmsKapiF32Mul(NvU32 a, NvU32 b)                { return nvKmsKapiF32MulInternal(a, b); }
NvU32 nvKmsKapiF32Div(NvU32 a, NvU32 b)                { return nvKmsKapiF32DivInternal(a, b); }
NvU32 nvKmsKapiF32Add(NvU32 a, NvU32 b)                { return nvKmsKapiF32AddInternal(a, b); }
NvU32 nvKmsKapiF32ToUI32RMinMag(NvU32 a, NvBool exact) { return nvKmsKapiF32ToUI32RMinMagInternal(a, exact); }
NvU32 nvKmsKapiUI32ToF32(NvU32 a)                      { return nvKmsKapiUI32ToF32Internal(a); }

/* --- module start and stop ------------------------------------------------------------------------------- */

static NvBool started;

static void free_locks(void)
{
    if (timers.lock != NULL)
        nvxnu_kpi_spin_free(timers.lock);
    timers.lock = NULL;
    timers.list = NULL;
    if (nvkms_pm_lock != NULL)
        nvxnu_kpi_rw_free(nvkms_pm_lock);
    nvkms_pm_lock = NULL;
    sema_fini(&nvkms_lock);
    ref_pool_fini();
}

int nvgd_module_start(void)
{
    int ret;

    if (started)
        return -NVGD_EINVAL;
    params_defaults();
    params_from_boot_args();
    alloc_called_count = 0;
    __builtin_memset(&stats, 0, sizeof(stats));

    ret = nvkms_alloc_rm();
    if (ret != 0)
        return ret;
    timers.list = NULL;
    timers.lock = nvxnu_kpi_spin_alloc();
    nvkms_pm_lock = nvxnu_kpi_rw_alloc();
    if (timers.lock == NULL || nvkms_pm_lock == NULL || sema_init(&nvkms_lock, 1) != 0 || ref_pool_init() != 0) {
        ret = -NVGD_ENOMEM;
        goto fail_locks;
    }
    if (nvgd_q_init(&nvkms_kthread_q) != 0) {
        ret = -NVGD_ENOMEM;
        goto fail_locks;
    }
    sema_down(&nvkms_lock);
    if (!nvKmsModuleLoad()) {
        sema_up(&nvkms_lock);
        ret = -NVGD_ENOMEM;
        goto fail_module_load;
    }
    sema_up(&nvkms_lock);
    if (nvgd_fb_init() != 0 || nvgd_console_init() != 0) {
        nvgd_fb_fini();
        sema_down(&nvkms_lock);
        nvKmsModuleUnload();
        sema_up(&nvkms_lock);
        timers_drain_unfired();
        ret = -NVGD_ENOMEM;
        goto fail_module_load;
    }
    started = NV_TRUE;
    return 0;

fail_module_load:
    nvgd_q_stop(&nvkms_kthread_q);
fail_locks:
    free_locks();
    nvkms_free_rm();
    return ret;
}

void nvgd_module_stop(void)
{
    if (!started)
        return;
    nvgd_console_fini();
    nvgd_fb_fini();
    sema_down(&nvkms_lock);
    nvKmsModuleUnload();
    sema_up(&nvkms_lock);
    timers_drain_unfired();
    nvgd_q_stop(&nvkms_kthread_q);   /* runs what was already queued, as nv_kthread_q_stop */
    nvkms_free_rm();
    free_locks();
    started = NV_FALSE;
}

#if defined(NVGD_HOST_TEST)
/* Host harness only (kernel/display/xnu/host): the layer's runtime (locks, pool, worker) without nvKmsModuleLoad,
 * which needs a live RM, so that timers and the worker can be checked on their own. Never built into the kext. */
int nvgd_test_runtime_start(void)
{
    params_defaults();
    __builtin_memset(&stats, 0, sizeof(stats));
    timers.list = NULL;
    timers.lock = nvxnu_kpi_spin_alloc();
    nvkms_pm_lock = nvxnu_kpi_rw_alloc();
    if (timers.lock == NULL || nvkms_pm_lock == NULL || sema_init(&nvkms_lock, 1) != 0 || ref_pool_init() != 0 ||
        nvgd_q_init(&nvkms_kthread_q) != 0) {
        free_locks();
        return -1;
    }
    return 0;
}

void nvgd_test_runtime_stop(void)
{
    timers_drain_unfired();
    nvgd_q_stop(&nvkms_kthread_q);
    free_locks();
}

void nvgd_test_lock(void)          { sema_down(&nvkms_lock); }
void nvgd_test_unlock(void)        { sema_up(&nvkms_lock); }
int  nvgd_test_lock_held(void)     { return nvkms_lock.count == 0; }
int  nvgd_test_on_worker(void)     { return nvgd_q_on_worker(&nvkms_kthread_q); }
void nvgd_test_flush(void)         { nvgd_q_flush(&nvkms_kthread_q); }
int  nvgd_test_pm_trylock(void)    { return pm_read_trylock(); }
void nvgd_test_pm_unlock(void)     { pm_read_unlock(); }
void nvgd_test_pm_write_lock(void)   { pm_write_lock(); }
void nvgd_test_pm_write_unlock(void) { pm_write_unlock(); }
#endif
