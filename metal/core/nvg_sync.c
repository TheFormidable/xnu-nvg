/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core synchronization and time (nvg_sync.h). */
#include "nvg_sync.h"
#include "nvg_device_internal.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECALIBRATE_NS 1000000000ull

/* ---- per-device state (slot NVG_EXT_SYNC) ---------------------------------------------------------------------------- */
struct sdev {
    struct nvg_device *d;
    struct nvg_vk_sync_fns f;
    PFN_vkGetSemaphoreFdKHR GetSemaphoreFd;
    PFN_vkImportSemaphoreFdKHR ImportSemaphoreFd;
    PFN_vkCmdCopyQueryPoolResults CmdCopyQueryPoolResults;
    PFN_vkGetCalibratedTimestampsKHR GetCalibratedTimestamps;
    int queue_ready;                 /* nvg_pq_set_sync done (or failed: ready_err) */
    int ready_err;
    uint32_t valid_bits;
    pthread_mutex_t mu;              /* the calibration */
    struct nvg_sync_clock clk;
    uint64_t gpu0, host0, when;      /* the pairing: device tick gpu0 is host ns host0, made at host ns `when` */
    /* B5: the live events and counter buffers (lmu), to make them again on a rebuilt device */
    pthread_mutex_t lmu;
    struct nvg_event *events;
    struct nvg_counter_buffer *counters;
    /* transient events given back (lmu): the driver makes a semaphore with RM calls, too slow for every commit */
    struct nvg_event *pool[32];
    int npool;
};
static int sdev_can(struct nvg_device *d, void *p, char *why, size_t n);
static void sdev_detach(struct nvg_device *d, void *p);
static int sdev_attach(struct nvg_device *d, void *p);

static void sdev_load(struct nvg_device *d, struct sdev *s)
{
    s->GetSemaphoreFd = NULL; s->ImportSemaphoreFd = NULL; s->GetCalibratedTimestamps = NULL;
    s->f.SignalSemaphore = (PFN_vkSignalSemaphore)nvg_dev_proc(d, "vkSignalSemaphore");
    s->f.CreateQueryPool = (PFN_vkCreateQueryPool)nvg_dev_proc(d, "vkCreateQueryPool");
    s->f.DestroyQueryPool = (PFN_vkDestroyQueryPool)nvg_dev_proc(d, "vkDestroyQueryPool");
    s->f.CmdResetQueryPool = (PFN_vkCmdResetQueryPool)nvg_dev_proc(d, "vkCmdResetQueryPool");
    s->f.CmdWriteTimestamp2 = (PFN_vkCmdWriteTimestamp2)nvg_dev_proc(d, "vkCmdWriteTimestamp2");
    s->f.GetQueryPoolResults = (PFN_vkGetQueryPoolResults)nvg_dev_proc(d, "vkGetQueryPoolResults");
    s->CmdCopyQueryPoolResults = (PFN_vkCmdCopyQueryPoolResults)nvg_dev_proc(d, "vkCmdCopyQueryPoolResults");
    if (d->caps.external_semaphore_fd) {
        /* the extension is not enough: the driver must export and import a TIMELINE semaphore as OPAQUE_FD (CI's
         * lavapipe offers the extension for binary semaphores only) */
        PFN_vkGetPhysicalDeviceExternalSemaphoreProperties gp = (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)
            nvg_dev_iproc(d, "vkGetPhysicalDeviceExternalSemaphoreProperties");
        VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 };
        VkPhysicalDeviceExternalSemaphoreInfo qi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO, &t,
                                                     VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkExternalSemaphoreProperties ep = { VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES, NULL, 0, 0, 0 };
        if (gp) gp(d->phys, &qi, &ep);
        if (ep.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT)
            s->GetSemaphoreFd = (PFN_vkGetSemaphoreFdKHR)nvg_dev_proc(d, "vkGetSemaphoreFdKHR");
        if (ep.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT)
            s->ImportSemaphoreFd = (PFN_vkImportSemaphoreFdKHR)nvg_dev_proc(d, "vkImportSemaphoreFdKHR");
    }
    if (d->caps.calibrated_timestamps)
        s->GetCalibratedTimestamps = (PFN_vkGetCalibratedTimestampsKHR)nvg_dev_proc(d,
            d->caps.calibrated_timestamps == 1 ? "vkGetCalibratedTimestampsKHR" : "vkGetCalibratedTimestampsEXT");
}
static void *sdev_make(struct nvg_device *d)
{
    struct sdev *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->d = d;
    pthread_mutex_init(&s->mu, NULL);
    pthread_mutex_init(&s->lmu, NULL);
    sdev_load(d, s);
    s->clk.period_ns = d->caps.props.limits.timestampPeriod;
    snprintf(s->clk.why, sizeof s->clk.why, "not calibrated yet");
    return s;
}
static void sdev_destroy(struct nvg_device *d, void *p)
{
    (void)d;
    struct sdev *s = p;
    while (s->npool) nvg_event_release(s->pool[--s->npool]);
    pthread_mutex_destroy(&s->mu);
    pthread_mutex_destroy(&s->lmu);
    free(s);
}

/* the package's state, with the queue started (host signals, watcher, timestamps); NULL when it cannot start */
static struct sdev *sdev(struct nvg_device *d)
{
    struct sdev *s = nvg_dev_ext(d, NVG_EXT_SYNC, sdev_make, sdev_destroy);
    if (!s) return NULL;
    if (!d->ext_attach[NVG_EXT_SYNC]) nvg_dev_ext_rebuild(d, NVG_EXT_SYNC, sdev_can, sdev_detach, sdev_attach);
    pthread_mutex_lock(&s->mu);
    if (!s->queue_ready) {
        uint32_t n = 0, bits = 0;
        d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &n, NULL);
        VkQueueFamilyProperties qp[16];
        if (n > 16) n = 16;
        d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &n, qp);
        uint32_t fam = nvg_pq_family(d->pq);
        if (fam < n) bits = qp[fam].timestampValidBits;
        if (!s->f.CmdWriteTimestamp2 || d->caps.props.limits.timestampPeriod <= 0) bits = 0;
        s->valid_bits = bits;
        s->clk.valid_bits = bits;
        s->ready_err = s->f.SignalSemaphore ? nvg_pq_set_sync(d->pq, &s->f, bits) : -1;
        s->clk.timestamps = !s->ready_err && bits;
        s->queue_ready = 1;
    }
    int err = s->ready_err;
    pthread_mutex_unlock(&s->mu);
    return err ? NULL : s;
}

/* ---- clock ----------------------------------------------------------------------------------------------------------- */
static uint64_t mask_of(uint32_t bits) { return bits >= 64 ? ~0ull : (1ull << bits) - 1; }

/* s->mu held */
static int calibrate_locked(struct sdev *s)
{
    struct nvg_device *d = s->d;
    if (!s->GetCalibratedTimestamps) return -1;
    VkCalibratedTimestampInfoKHR info[2] = {
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, NULL, VK_TIME_DOMAIN_DEVICE_KHR },
        { VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_KHR, NULL, s->clk.host_domain },
    };
    uint32_t n = s->clk.host_domain ? 2 : 1;
    uint64_t ts[2] = { 0, 0 }, dev = 0;
    uint64_t t0 = nvg_host_ns();
    VkResult r = s->GetCalibratedTimestamps(d->dev, n, info, ts, &dev);
    uint64_t t1 = nvg_host_ns();
    if (r != VK_SUCCESS) { snprintf(s->clk.why, sizeof s->clk.why, "vkGetCalibratedTimestamps: %d", r); return -1; }
    s->gpu0 = ts[0] & mask_of(s->valid_bits ? s->valid_bits : 64);
    if (n == 2 && ts[1] >= t0 && ts[1] <= t1) {
        s->host0 = ts[1];                    /* the driver's host clock is ours: its pairing is exact to `dev` */
        s->clk.same_clock = 1;
        s->clk.deviation_ns = dev;
    } else {
        s->host0 = t0 + (t1 - t0) / 2;       /* our two reads bracket the device's */
        s->clk.same_clock = 0;
        s->clk.deviation_ns = dev + (t1 - t0 + 1) / 2;
    }
    s->when = t1;
    s->clk.calibrated = 1;
    s->clk.calibrations++;
    s->clk.why[0] = 0;
    return 0;
}

int nvg_sync_device_init(struct nvg_device *d, char *why, size_t why_len)
{
    struct sdev *s = sdev(d);
    if (!s) { nvg_say(why, why_len, "the queue's sync functions are missing (vkSignalSemaphore)"); return -1; }
    pthread_mutex_lock(&s->mu);
    if (!s->clk.timestamps) {
        snprintf(s->clk.why, sizeof s->clk.why, "the queue family has no timestamp bits");
    } else if (!s->GetCalibratedTimestamps) {
        snprintf(s->clk.why, sizeof s->clk.why, "calibrated timestamps not enabled on the device");
    } else {
        /* the host domain to pair with the device's: one the driver can calibrate, preferring CLOCK_MONOTONIC */
        const char *nm = d->caps.calibrated_timestamps == 1 ? "vkGetPhysicalDeviceCalibrateableTimeDomainsKHR"
                                                            : "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT";
        PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR domains =
            (PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR)nvg_dev_iproc(d, nm);
        VkTimeDomainKHR dom[8];
        uint32_t nd = 8;
        int has_device = 0;
        if (domains && domains(d->phys, &nd, dom) >= 0) {
            for (uint32_t i = 0; i < nd; i++) {
                if (dom[i] == VK_TIME_DOMAIN_DEVICE_KHR) has_device = 1;
                if (dom[i] == VK_TIME_DOMAIN_CLOCK_MONOTONIC_KHR) s->clk.host_domain = dom[i];
                if (dom[i] == VK_TIME_DOMAIN_CLOCK_MONOTONIC_RAW_KHR && !s->clk.host_domain) s->clk.host_domain = dom[i];
            }
        }
        if (!domains) snprintf(s->clk.why, sizeof s->clk.why, "no calibrateable time domains query");
        else if (!has_device) snprintf(s->clk.why, sizeof s->clk.why, "the device's time domain is not calibrateable");
        else calibrate_locked(s);
        if (!has_device) s->GetCalibratedTimestamps = NULL;
    }
    pthread_mutex_unlock(&s->mu);
    nvg_say(why, why_len, "%s", s->clk.calibrated ? "ok" : s->clk.why);
    return 0;
}

void nvg_sync_clock(struct nvg_device *d, struct nvg_sync_clock *out)
{
    struct sdev *s = sdev(d);
    memset(out, 0, sizeof *out);
    if (!s) { snprintf(out->why, sizeof out->why, "sync not started"); return; }
    pthread_mutex_lock(&s->mu);
    *out = s->clk;
    pthread_mutex_unlock(&s->mu);
}

uint64_t nvg_sync_timestamp_hz(const struct nvg_sync_clock *c)
{
    if (!c || !c->timestamps || !(c->period_ns > 0)) return 0;
    return (uint64_t)(1e9 / c->period_ns + 0.5);
}

int nvg_sync_ticks_to_host(struct nvg_device *d, uint64_t ticks, uint64_t *host_ns)
{
    struct sdev *s = sdev(d);
    if (!s) return -1;
    pthread_mutex_lock(&s->mu);
    if (!s->clk.calibrated || (nvg_host_ns() - s->when > RECALIBRATE_NS && calibrate_locked(s) && !s->clk.calibrated)) {
        pthread_mutex_unlock(&s->mu);
        return -1;
    }
    uint32_t bits = s->valid_bits ? s->valid_bits : 64;
    uint64_t m = mask_of(bits), diff = (ticks - s->gpu0) & m;
    int64_t sd = bits >= 64 ? (int64_t)diff : (diff & (1ull << (bits - 1))) ? (int64_t)(diff | ~m) : (int64_t)diff;
    double ns = (double)sd * s->clk.period_ns;
    *host_ns = (uint64_t)((int64_t)s->host0 + (int64_t)ns);
    pthread_mutex_unlock(&s->mu);
    return 0;
}

int nvg_sync_gpu_times(struct nvg_device *d, struct nvg_cb *cb, double *start, double *end)
{
    uint64_t g0, g1, h0, h1;
    if (nvg_cb_gpu_ticks(cb, &g0, &g1) || nvg_sync_ticks_to_host(d, g0, &h0) || nvg_sync_ticks_to_host(d, g1, &h1)) {
        if (start) *start = 0;
        if (end) *end = 0;
        return -1;
    }
    if (start) *start = nvg_host_seconds(h0);
    if (end) *end = nvg_host_seconds(h1);
    return 0;
}

void nvg_sync_kernel_times(struct nvg_cb *cb, double *start, double *end)
{
    uint64_t k0, k1;
    nvg_cb_kernel_ns(cb, &k0, &k1);
    if (start) *start = k0 ? nvg_host_seconds(k0) : 0;
    if (end) *end = k1 ? nvg_host_seconds(k1) : 0;
}

int nvg_sync_sample_timestamps(struct nvg_device *d, uint64_t *cpu_ns, uint64_t *gpu_ticks)
{
    struct sdev *s = sdev(d);
    if (!s) return -1;
    pthread_mutex_lock(&s->mu);
    int rc = s->clk.calibrated ? calibrate_locked(s) : -1;
    if (!rc) { *cpu_ns = s->host0; *gpu_ticks = s->gpu0; }
    pthread_mutex_unlock(&s->mu);
    return rc;
}

/* ---- events ---------------------------------------------------------------------------------------------------------- */
struct nvg_event {
    struct nvg_timeline tl;          /* first: nvg_event_timeline */
    struct nvg_device *d;
    atomic_int refs;
    int exportable;
    int shared_out;                  /* B5: its fd was given out (another process may hold the payload) */
    uint64_t transient;              /* nvg_event_transient: the last value handed out */
    struct nvg_event *enext, *eprev; /* sdev.events */
};
static void event_list(struct nvg_device *d, struct nvg_event *e, int add)
{
    struct sdev *s = nvg_dev_ext(d, NVG_EXT_SYNC, NULL, NULL);
    if (!s) return;
    pthread_mutex_lock(&s->lmu);
    if (add) { e->enext = s->events; e->eprev = NULL; if (s->events) s->events->eprev = e; s->events = e; }
    else {
        if (e->eprev) e->eprev->enext = e->enext; else if (s->events == e) s->events = e->enext;
        if (e->enext) e->enext->eprev = e->eprev;
    }
    pthread_mutex_unlock(&s->lmu);
}

static struct nvg_event *event_new(struct nvg_device *d, VkSemaphore sem, int exportable, int foreign)
{
    struct nvg_event *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->tl.sem = sem;
    atomic_init(&e->tl.pending, 0);
    e->tl.foreign = (uint32_t)foreign;
    e->d = d;
    e->exportable = exportable;
    atomic_init(&e->refs, 1);
    event_list(d, e, 1);
    return e;
}

static VkSemaphore timeline_sem(struct nvg_device *d, int exportable, VkResult *r)
{
    VkExportSemaphoreCreateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL,
                                       VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, exportable ? &ex : NULL,
                                    VK_SEMAPHORE_TYPE_TIMELINE, 0 };
    VkSemaphoreCreateInfo ci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t, 0 };
    VkSemaphore sem = VK_NULL_HANDLE;
    *r = d->qf.CreateSemaphore(d->dev, &ci, NULL, &sem);
    return *r == VK_SUCCESS ? sem : VK_NULL_HANDLE;
}

struct nvg_event *nvg_event_create(struct nvg_device *d, uint32_t flags, char *why, size_t why_len)
{
    NVG_GATE(d);
    struct sdev *s = sdev(d);
    if (!s) { nvg_say(why, why_len, "events need vkSignalSemaphore"); return NULL; }
    int exportable = (flags & NVG_EVENT_SHARED) && s->GetSemaphoreFd;
    VkResult r;
    VkSemaphore sem = timeline_sem(d, exportable, &r);
    if (!sem) { nvg_say(why, why_len, "timeline semaphore: %d", r); return NULL; }
    struct nvg_event *e = event_new(d, sem, exportable, 0);
    if (!e) { d->qf.DestroySemaphore(d->dev, sem, NULL); nvg_say(why, why_len, "out of memory"); return NULL; }
    nvg_say(why, why_len, "ok");
    return e;
}

struct nvg_event *nvg_event_transient(struct nvg_device *d, uint64_t *value, char *why, size_t why_len)
{
    struct sdev *s = sdev(d);
    if (!s) { nvg_say(why, why_len, "events need vkSignalSemaphore"); return NULL; }
    pthread_mutex_lock(&s->lmu);
    struct nvg_event *e = s->npool ? s->pool[--s->npool] : NULL;
    pthread_mutex_unlock(&s->lmu);
    if (!e && !(e = nvg_event_create(d, 0, why, why_len))) return NULL;
    *value = ++e->transient;
    return e;
}

void nvg_event_recycle(struct nvg_event *e)
{
    struct sdev *s = nvg_dev_ext(e->d, NVG_EXT_SYNC, NULL, NULL);
    if (s) {
        pthread_mutex_lock(&s->lmu);
        const int keep = s->npool < (int)(sizeof s->pool / sizeof *s->pool);
        if (keep) s->pool[s->npool++] = e;
        pthread_mutex_unlock(&s->lmu);
        if (keep) return;
    }
    nvg_event_release(e);
}

struct nvg_event *nvg_event_import_fd(struct nvg_device *d, int fd, char *why, size_t why_len)
{
    struct sdev *s = sdev(d);
    if (!s || !s->ImportSemaphoreFd) {
        nvg_say(why, why_len, "the device cannot import a timeline semaphore as OPAQUE_FD (VK_KHR_external_semaphore_fd)");
        return NULL;
    }
    if (fd < 0) { nvg_say(why, why_len, "no fd"); return NULL; }
    /* the payload is imported into a timeline semaphore of our own (exportable again, as Metal's handles are) */
    VkResult r;
    int exportable = s->GetSemaphoreFd != NULL;
    VkSemaphore sem = timeline_sem(d, exportable, &r);
    if (!sem) { nvg_say(why, why_len, "timeline semaphore: %d", r); return NULL; }
    VkImportSemaphoreFdInfoKHR ii = { VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR, NULL, sem, 0,
                                      VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    if ((r = s->ImportSemaphoreFd(d->dev, &ii)) != VK_SUCCESS) {
        d->qf.DestroySemaphore(d->dev, sem, NULL);
        nvg_say(why, why_len, "vkImportSemaphoreFdKHR: %d", r);
        return NULL;
    }
    struct nvg_event *e = event_new(d, sem, exportable, 1);
    if (!e) { d->qf.DestroySemaphore(d->dev, sem, NULL); nvg_say(why, why_len, "out of memory"); return NULL; }
    nvg_say(why, why_len, "ok");
    return e;
}

VkResult nvg_event_export_fd(struct nvg_event *e, int *fd)
{
    struct sdev *s = sdev(e->d);
    if (!e->exportable || !s || !s->GetSemaphoreFd) return VK_ERROR_FEATURE_NOT_PRESENT;
    VkSemaphoreGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, NULL, e->tl.sem,
                                   VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
    e->shared_out = 1;
    return s->GetSemaphoreFd(e->d->dev, &gi, fd);
}
int nvg_event_exportable(const struct nvg_event *e) { return e->exportable; }
int nvg_event_foreign(const struct nvg_event *e) { return (int)e->tl.foreign; }
struct nvg_timeline *nvg_event_timeline(struct nvg_event *e) { return &e->tl; }
void nvg_event_retain(struct nvg_event *e) { atomic_fetch_add(&e->refs, 1); }
void nvg_event_release(struct nvg_event *e)
{
    if (!e || atomic_fetch_sub(&e->refs, 1) != 1) return;
    event_list(e->d, e, 0);
    nvg_pq_destroy_timeline(e->d->pq, e->tl.sem);
    free(e);
}

uint64_t nvg_event_value(struct nvg_event *e, VkResult *err)
{
    uint64_t v = 0;
    VkResult r = e->d->qf.GetSemaphoreCounterValue(e->d->dev, e->tl.sem, &v);
    if (err) *err = r;
    return r == VK_SUCCESS ? v : 0;
}

int nvg_event_set_value(struct nvg_event *e, uint64_t value)
{
    NVG_GATE(e->d);
    if (!sdev(e->d)) return VK_ERROR_FEATURE_NOT_PRESENT;
    return nvg_pq_signal(e->d->pq, &e->tl, value);
}

int nvg_event_wait(struct nvg_event *e, uint64_t value, uint64_t timeout_ns)
{
    VkSemaphoreWaitInfo wi = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, NULL, 0, 1, &e->tl.sem, &value };
    VkResult r = e->d->qf.WaitSemaphores(e->d->dev, &wi, timeout_ns);
    return r == VK_SUCCESS ? 0 : r == VK_TIMEOUT ? 1 : r;
}

struct note { struct nvg_event *e; nvg_notify_fn fn; void *ctx; };
static void note_fire(void *p, int status)
{
    struct note *n = p;
    n->fn(n->ctx, status);
    nvg_event_release(n->e);
    free(n);
}
int nvg_event_notify(struct nvg_event *e, uint64_t value, nvg_notify_fn fn, void *ctx)
{
    struct note *n = malloc(sizeof *n);
    if (!n || !fn || !sdev(e->d)) { free(n); return -1; }
    *n = (struct note){ e, fn, ctx };
    nvg_event_retain(e);
    if (nvg_pq_notify(e->d->pq, &e->tl, value, note_fire, n)) { nvg_event_release(e); free(n); return -1; }
    return 0;
}

/* the events a command buffer names, kept until it is done (slot NVG_EXT_SYNC of the command buffer) */
struct scmd { struct nvg_event **ev; size_t n, cap; uint64_t serial; };
static _Atomic uint64_t cmd_serials;
static void *scmd_make(struct nvg_cmd *c)
{
    (void)c;
    struct scmd *x = calloc(1, sizeof *x);
    if (x) x->serial = atomic_fetch_add(&cmd_serials, 1) + 1;   /* never 0, never reused (command structs are) */
    return x;
}
static void scmd_free(struct nvg_cmd *c, void *p)
{
    (void)c;
    struct scmd *x = p;
    for (size_t i = 0; i < x->n; i++) nvg_event_release(x->ev[i]);
    free(x->ev); free(x);
}
/* this command buffer's serial for the counters (0 without memory) */
static uint64_t cmd_serial(struct nvg_cmd *c)
{
    struct scmd *x = nvg_cmd_ext(c, NVG_EXT_SYNC, scmd_make, scmd_free);
    return x ? x->serial : 0;
}
static int keep_event(struct nvg_cmd *c, struct nvg_event *e)
{
    struct scmd *x = nvg_cmd_ext(c, NVG_EXT_SYNC, scmd_make, scmd_free);
    if (!x) return -1;
    for (size_t i = 0; i < x->n; i++) if (x->ev[i] == e) return 0;
    if (nvg_grow((void **)&x->ev, &x->cap, x->n + 1, sizeof *x->ev)) return -1;
    nvg_event_retain(e);
    x->ev[x->n++] = e;
    return 0;
}

int nvg_cmd_wait_event(struct nvg_cmd *c, struct nvg_event *e, uint64_t value)
{
    if (c->error) return -1;
    if (!e || e->d != c->d) { nvg_cmd_fail(c, -1, "encodeWaitForEvent: an event of another device"); return -1; }
    if (keep_event(c, e) || nvg_cb_wait_event(c->cb, &e->tl, value, 0)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "encodeWaitForEvent: %s", nvg_cb_error(c->cb) ? "the driver failed a part" : "no memory");
        return -1;
    }
    return 0;
}

int nvg_cmd_signal_event(struct nvg_cmd *c, struct nvg_event *e, uint64_t value)
{
    if (c->error) return -1;
    if (!e || e->d != c->d) { nvg_cmd_fail(c, -1, "encodeSignalEvent: an event of another device"); return -1; }
    if (!sdev(c->d)) { nvg_cmd_fail(c, -1, "encodeSignalEvent: events need vkSignalSemaphore"); return -1; }
    if (keep_event(c, e) || nvg_cb_signal_event(c->cb, &e->tl, value)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "encodeSignalEvent: no memory");
        return -1;
    }
    return 0;
}

/* ---- fences ---------------------------------------------------------------------------------------------------------- */
VkPipelineStageFlags2 nvg_render_stages(uint32_t m, int mesh)
{
    VkPipelineStageFlags2 s = 0;
    if (m & 1u) s |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if (m & (2u | 4u)) s |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (mesh && (m & 8u)) s |= VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT;
    if (mesh && (m & 16u)) s |= VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT;
    return s;
}

void nvg_fence_update(struct nvg_fence *f, VkPipelineStageFlags2 after)
{
    atomic_fetch_or(&f->stages, (uint64_t)(after ? after : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT));
    atomic_store(&f->updated, 1);
}

void nvg_fence_barrier(struct nvg_fence *f, VkPipelineStageFlags2 before, struct nvg_hz_barriers *b)
{
    /* an update not seen yet may be encoded on another thread into an earlier command buffer: all stages then */
    uint64_t src = atomic_load(&f->updated) ? atomic_load(&f->stages) : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b->src_stages |= src;
    b->src_access |= VK_ACCESS_2_MEMORY_WRITE_BIT;
    b->dst_stages |= before ? before : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b->dst_access |= VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
}

int nvg_cmd_fence_wait(struct nvg_cmd *c, struct nvg_fence *f, VkPipelineStageFlags2 before)
{
    if (c->error) return -1;
    struct nvg_hz_barriers b = { 0 };
    nvg_fence_barrier(f, before, &b);
    if (nvg_cb_barrier(c->cb, &b)) { nvg_cmd_fail(c, -1, "waitForFence: barrier"); return -1; }
    return 0;
}

/* ---- counters -------------------------------------------------------------------------------------------------------- */
struct nvg_counter_buffer {
    VkQueryPool pool;
    uint32_t count;
    struct nvg_counter_buffer *bnext, *bprev;   /* sdev.counters */
    _Atomic uint8_t *reset;          /* a reset of the slot was recorded: it may be read (Vulkan: never uninitialized) */
    _Atomic uint64_t *writer;        /* the serial of the command buffer whose last reset of the slot it also wrote */
};

struct nvg_counter_buffer *nvg_counter_buffer_create(struct nvg_device *d, uint32_t count, char *why, size_t why_len)
{
    NVG_GATE(d);
    struct sdev *s = sdev(d);
    if (!s || !s->clk.timestamps) { nvg_say(why, why_len, "the queue writes no timestamps"); return NULL; }
    if (!count) { nvg_say(why, why_len, "sampleCount 0"); return NULL; }
    if (!s->CmdCopyQueryPoolResults) { nvg_say(why, why_len, "no vkCmdCopyQueryPoolResults"); return NULL; }
    struct nvg_counter_buffer *b = calloc(1, sizeof *b);
    if (b) { b->reset = calloc(count, sizeof *b->reset); b->writer = calloc(count, sizeof *b->writer); }
    if (!b || !b->reset || !b->writer) {
        if (b) { free((void *)b->reset); free((void *)b->writer); free(b); }
        nvg_say(why, why_len, "out of memory");
        return NULL;
    }
    VkQueryPoolCreateInfo ci = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP, count, 0 };
    VkResult r = s->f.CreateQueryPool(d->dev, &ci, NULL, &b->pool);
    if (r != VK_SUCCESS) { free((void *)b->reset); free((void *)b->writer); free(b); nvg_say(why, why_len, "vkCreateQueryPool: %d", r); return NULL; }
    b->count = count;
    pthread_mutex_lock(&s->lmu);
    b->bnext = s->counters; if (s->counters) s->counters->bprev = b; s->counters = b;
    pthread_mutex_unlock(&s->lmu);
    nvg_say(why, why_len, "ok");
    return b;
}
uint32_t nvg_counter_buffer_count(const struct nvg_counter_buffer *b) { return b->count; }

static void counter_free(struct nvg_device *d, void *p)
{
    struct nvg_counter_buffer *b = p;
    struct sdev *s = sdev(d);
    if (s) {
        s->f.DestroyQueryPool(d->dev, b->pool, NULL);
        pthread_mutex_lock(&s->lmu);
        if (b->bprev) b->bprev->bnext = b->bnext; else if (s->counters == b) s->counters = b->bnext;
        if (b->bnext) b->bnext->bprev = b->bprev;
        pthread_mutex_unlock(&s->lmu);
    }
    free((void *)b->reset);
    free((void *)b->writer);
    free(b);
}
void nvg_counter_buffer_destroy(struct nvg_device *d, struct nvg_counter_buffer *b)
{
    NVG_GATE(d);
    if (!b) return;
    if (nvg_dev_defer_fn(d, counter_free, b)) { nvg_device_collect(d); counter_free(d, b); }
}

int nvg_cmd_reset_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index)
{
    struct sdev *s = sdev(c->d);
    if (c->error) return -1;
    if (!s || index >= b->count) { nvg_cmd_fail(c, -1, "counter sample index %u of %u", index, b ? b->count : 0); return -1; }
    s->f.CmdResetQueryPool(nvg_cb_vk(c->cb), b->pool, index, 1);
    atomic_store(&b->reset[index], 1);
    atomic_store(&b->writer[index], 0);          /* reset, not written yet */
    return 0;
}
int nvg_cmd_write_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index, VkPipelineStageFlags2 stage)
{
    struct sdev *s = sdev(c->d);
    if (c->error) return -1;
    if (!s || index >= b->count || !atomic_load(&b->reset[index])) {
        nvg_cmd_fail(c, -1, "counter sample %u written before its reset", index);
        return -1;
    }
    s->f.CmdWriteTimestamp2(nvg_cb_vk(c->cb), stage ? stage : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, b->pool, index);
    atomic_store(&b->writer[index], cmd_serial(c));
    return 0;
}
int nvg_cmd_sample_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index, int barrier)
{
    if (nvg_cmd_reset_counter(c, b, index)) return -1;
    return nvg_cmd_write_counter(c, b, index, barrier ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT);
}

int nvg_cmd_resolve_counters(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t first, uint32_t count,
                             const struct nvg_buffer *dst, uint64_t offset)
{
    struct sdev *s = sdev(c->d);
    if (c->error) return -1;
    if (!s || !dst || first > b->count || count > b->count - first || offset % 8 ||
        offset > dst->length || (uint64_t)count * 8 > dst->length - offset) {
        nvg_cmd_fail(c, -1, "resolveCounters: range %u+%u of %u into %llu bytes at %llu", first, count, b ? b->count : 0,
                     dst ? (unsigned long long)dst->length : 0ull, (unsigned long long)offset);
        return -1;
    }
    if (!count) return 0;
    struct nvg_hz_use u = { dst->rid, 0, 0, 0, 0, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0 };
    /* MTLCounterErrorValue everywhere first; then the samples that are available (no WAIT: an unfinished one keeps it) */
    if (nvg_cmd_point(c, &u, 1)) return -1;
    c->d->vk.CmdFillBuffer(nvg_cb_vk(c->cb), dst->buffer, offset, (uint64_t)count * 8, 0xffffffffu);
    if (nvg_cmd_point(c, &u, 1)) return -1;      /* the second write of the same range: the tracker's WAW barrier */
    /* Samples written earlier in THIS command buffer are copied with WAIT: the GPU waits for their availability (on
     * the RTX 5050 a copy without WAIT, even after an ALL_COMMANDS -> COPY barrier, found them unavailable: 13th K1).
     * That cannot hang: their writes precede the copy in this command buffer's order. Any other slot (written by
     * another command buffer, which may be held or never run) is copied without WAIT: what is available by then. */
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0,
                            VK_PIPELINE_STAGE_2_COPY_BIT, 0 };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    int barrier = 0;
    uint64_t me = cmd_serial(c);
    for (uint32_t i = 0; i < count;) {
        if (!atomic_load(&b->reset[first + i])) { i++; continue; }   /* never sampled: stays MTLCounterErrorValue */
        int own = me && atomic_load(&b->writer[first + i]) == me;
        uint32_t j = i + 1;
        while (j < count && atomic_load(&b->reset[first + j]) && (me && atomic_load(&b->writer[first + j]) == me) == own) j++;
        if (!barrier) { c->d->qf.CmdPipelineBarrier2(nvg_cb_vk(c->cb), &di); barrier = 1; }
        s->CmdCopyQueryPoolResults(nvg_cb_vk(c->cb), b->pool, first + i, j - i, dst->buffer, offset + (uint64_t)i * 8, 8,
                                   VK_QUERY_RESULT_64_BIT | (own ? VK_QUERY_RESULT_WAIT_BIT : 0));
        i = j;
    }
    return 0;
}

int nvg_counter_buffer_read(struct nvg_device *d, struct nvg_counter_buffer *b, uint32_t first, uint32_t count, uint64_t *out)
{
    NVG_GATE(d);
    struct sdev *s = sdev(d);
    if (!s || first > b->count || count > b->count - first) return -1;
    for (uint32_t i = 0; i < count; i++) {
        out[i] = NVG_COUNTER_ERROR;
        if (!atomic_load(&b->reset[first + i])) continue;
        uint64_t v[2] = { 0, 0 };                /* value, availability */
        VkResult r = s->f.GetQueryPoolResults(d->dev, b->pool, first + i, 1, sizeof v, v, sizeof v,
                                              VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        if (r < 0) return r;
        if (v[1]) out[i] = v[0] & mask_of(s->valid_bits ? s->valid_bits : 64);
    }
    return 0;
}

/* ---- B5: rebuild (nvg_device_rebuild) -------------------------------------------------------------------------------- */
/* An event shared with another process (imported, or its fd given out) names a payload that process also holds: a new
 * semaphore here would no longer be the one it signals or waits on. Such a device stays lost. */
static int sdev_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    (void)d;
    struct sdev *s = p;
    int ok = 1;
    pthread_mutex_lock(&s->lmu);
    for (struct nvg_event *e = s->events; e && ok; e = e->enext) ok = !e->tl.foreign && !e->shared_out;
    pthread_mutex_unlock(&s->lmu);
    if (!ok) nvg_say(why, n, "an event is shared with another process");
    return ok;
}
static void sdev_detach(struct nvg_device *d, void *p)
{
    struct sdev *s = p;
    pthread_mutex_lock(&s->lmu);
    for (struct nvg_event *e = s->events; e; e = e->enext) {
        /* the value it will have again: what was signaled (a command buffer that the loss ended never signals in
         * Metal either; waiters on it would wait forever on the new device too, so the largest value given wins) */
        uint64_t v = 0;
        if (d->qf.GetSemaphoreCounterValue(d->dev, e->tl.sem, &v)) v = 0;
        uint64_t pend = atomic_load(&e->tl.pending);
        atomic_store(&e->tl.pending, v > pend ? v : pend);
        d->qf.DestroySemaphore(d->dev, e->tl.sem, NULL);
        e->tl.sem = VK_NULL_HANDLE;
    }
    for (struct nvg_counter_buffer *b = s->counters; b; b = b->bnext) { s->f.DestroyQueryPool(d->dev, b->pool, NULL); b->pool = VK_NULL_HANDLE; }
    pthread_mutex_unlock(&s->lmu);
    pthread_mutex_lock(&s->mu);
    s->queue_ready = 0;              /* nvg_pq_set_sync again on the new device */
    s->clk.calibrated = 0;
    pthread_mutex_unlock(&s->mu);
}
static int sdev_attach(struct nvg_device *d, void *p)
{
    struct sdev *s = p;
    sdev_load(d, s);
    int bad = 0;
    pthread_mutex_lock(&s->lmu);
    for (struct nvg_event *e = s->events; e && !bad; e = e->enext) {
        VkExportSemaphoreCreateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, NULL, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, e->exportable ? &ex : NULL,
                                        VK_SEMAPHORE_TYPE_TIMELINE, atomic_load(&e->tl.pending) };
        VkSemaphoreCreateInfo ci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t, 0 };
        if (d->qf.CreateSemaphore(d->dev, &ci, NULL, &e->tl.sem)) { e->tl.sem = VK_NULL_HANDLE; bad = 1; }
    }
    for (struct nvg_counter_buffer *b = s->counters; b && !bad; b = b->bnext) {
        VkQueryPoolCreateInfo ci = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, VK_QUERY_TYPE_TIMESTAMP, b->count, 0 };
        if (s->f.CreateQueryPool(d->dev, &ci, NULL, &b->pool)) { b->pool = VK_NULL_HANDLE; bad = 1; break; }
        for (uint32_t i = 0; i < b->count; i++) { atomic_store(&b->reset[i], 0); atomic_store(&b->writer[i], 0); }   /* never written on this device */
    }
    pthread_mutex_unlock(&s->lmu);
    if (bad) return -1;
    return sdev(d) ? 0 : -1;         /* the queue's sync functions on the new device */
}
