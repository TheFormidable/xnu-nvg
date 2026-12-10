Warning: truncated output (original token count: 12713)
Total output lines: 1415

/* SPDX-License-Identifier: Apache-2.0
 *
 * Host test of nvga_ctl (P9): the fake Mac it runs on. nvga_ctl.c, nvga_ctl_ce.c, nvga_ctl_publish.c and
 * nvga_ctl_all.c are compiled unchanged against the fake CoreFoundation, IOKit and IOSurface headers of host/ctl/sys,
 * and linked with this file, which plays:
 *
 *   - XnuNvgRM's RMT connections (control and GPU) over a small model of the RM: clients, devices, subdevices,
 *     system memory, semaphore surfaces (values set by SET_VALUE), DUP with the share policy, export/import through a
 *     connection index, CPU mapping. A model, not the RM: it answers what nvga_ctl and the NVGA core ask, nothing else.
 *   - NVGAccelerator's user client and IOSurface's CPU lock, as kext/nvga_surf.cpp, kext/nvga_cache.cpp and
 *     kext/nvga_present.cpp route them, calling the REAL NVGA core (src/nvga_core.c) and the REAL page-off decision of
 *     kext/nvga_cache_model.h. Only the struct nvga_backend under the core is fake (video memory = host memory, the
 *     copy = memcpy, the semaphore = the RM model's value): the core's rules, statuses and states are what is tested.
 *   - A display that latches one flip every few milliseconds (nvga_present_tick and nvga_present_vblank of the core).
 *   - NVGAControl's SELFTEST_CE record (the copy engine itself is the card's: here only its record and nvga_ctl's
 *     criteria on it are exercised).
 *   - The registry properties nvga_ctl reads (nvga-layout, nvga-slots, nvga-present, MetalPluginName...).
 *
 * Nothing of this reaches the kext or the card. Faults, for the tests that the criteria catch what they must
 * (NVGA_FAKE, comma separated; "x@stage" applies only to `nvga_ctl stage`):
 *   copy-drop    the backend's page-off copies nothing (the core believes it did)
 *   sem-stuck    the backend's semaphore read always says 0
 *   layout-bad   the PCI device's nvga-layout is a refusal
 *   ce-timeout   SELFTEST_CE reports a wait that timed out
 *   noroot       not root (nvga_ctl all skips ce and flip; flip refuses)
 *   hang@S       stage S sleeps forever at its first IOKit call (nvga_ctl all's timeout: SIGINT)
 *   hang-hard@S  the same, deaf to SIGINT (nvga_ctl all's SIGKILL 5 s later)
 *   crash@S      stage S aborts at its first IOKit call
 *   xid@S, ws@S  stage S leaves an Xid in "the log", or restarts "WindowServer" (files in NVGA_FAKE_DIR)
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOSurface/IOSurface.h>
#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "class/cl0000.h"
#include "class/cl0080.h"
#include "class/cl003e.h"
#include "class/cl00da.h"
#include "class/cl2080.h"
#include "ctrl/ctrl00da.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "ctrl/ctrl0000/ctrl0000unix.h"
#include "nv-ioctl.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "nv_escape.h"
#include "nv-ioctl-numbers.h"
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_selftest.h"
#include "nvga_cache_model.h"

#undef geteuid

/* ---------------------------------------------------------------- faults and the stage this process runs ---- */

static char g_stage[32];

static void load_stage(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    FILE *f = fopen("/proc/self/cmdline", "r");
    if (!f)
        return;
    char buf[512];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    const char *a1 = memchr(buf, 0, n) ? buf + strlen(buf) + 1 : NULL;
    if (a1 && a1 < buf + n)
        snprintf(g_stage, sizeof g_stage, "%s", a1);
}

/* the fault `name` is on: "name", or "name@<this stage>" */
static int fault(const char *name)
{
    const char *f = getenv("NVGA_FAKE");
    if (!f)
        return 0;
    load_stage();
    char want[64];
    snprintf(want, sizeof want, "%s@%s", name, g_stage);
    for (const char *p = f; *p;) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t) (e - p) : strlen(p);
        if ((len == strlen(name) && !strncmp(p, name, len)) || (len == strlen(want) && !strncmp(p, want, len)))
            return 1;
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

static void mark(const char *what)
{
    const char *d = getenv("NVGA_FAKE_DIR");
    if (!d)
        return;
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", d, what);
    FILE *f = fopen(p, "a");
    if (f) {
        fputs("1\n", f);
        fclose(f);
    }
}

static int marks(const char *what)
{
    const char *d = getenv("NVGA_FAKE_DIR");
    if (!d)
        return 0;
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", d, what);
    FILE *f = fopen(p, "r");
    if (!f)
        return 0;
    int n = 0, c;
    while ((c = fgetc(f)) != EOF)
        n += c == '\n';
    fclose(f);
    return n;
}

static void stage_hooks(void)
{
    static int done;
    if (done)
        return;
    done = 1;
    if (fault("crash"))
        abort();
    if (fault("hang-hard"))
        signal(SIGINT, SIG_IGN);   /* only SIGKILL ends it */
    if (fault("hang") || fault("hang-hard"))
        for (;;)
            pause();
    if (fault("xid"))
        mark("xid");
    if (fault("ws"))
        mark("ws");
}

/* hooks of nvga_ctl_all.c and the fake headers */
uid_t nvga_fake_geteuid(void) { return fault("noroot") ? 501 : 0; }
int nvga_fake_is_root(void) { return !fault("noroot"); }
int nvga_fake_ws_pid(void) { return 4141 + marks("ws"); }
int nvga_fake_xid_count(time_t since) { (void) since; return marks("xid"); }
int nvga_fake_self_path(char *buf, size_t len)
{
    ssize_t n = readlink("/proc/self/exe", buf, len - 1);
    if (n <= 0)
        return -1;
    buf[n] = 0;
    return 0;
}
mach_port_t mach_task_self(void) { return 1; }

static uint64_t mono_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t) t.tv_sec * 1000000000ull + (uint64_t) t.tv_nsec;
}

/* ---------------------------------------------------------------- CoreFoundation ---- */

enum { T_STR = 1, T_NUM, T_BOOL, T_DICT, T_SURF };
struct surf;
struct nvga_fake_cf {
    int type, refs, immortal;
    char *s;
    long long n;
    int b;
    int nd;
    const void *k[64], *v[64];
    struct surf *surf;
};

const CFDictionaryKeyCallBacks kCFTypeDictionaryKeyCallBacks;
const CFDictionaryValueCallBacks kCFTypeDictionaryValueCallBacks;
static struct nvga_fake_cf cf_true = { .type = T_BOOL, .immortal = 1, .b = 1 }, cf_false = { .type = T_BOOL, .immortal = 1 };
const CFBooleanRef kCFBooleanTrue = &cf_true, kCFBooleanFalse = &cf_false;

static struct nvga_fake_cf *cf_new(int type)
{
    struct nvga_fake_cf *o = calloc(1, sizeof *o);
    if (!o)
        abort();
    o->type = type, o->refs = 1;
    return o;
}

static void surf_gone(struct surf *s);

CFTypeRef CFRetain(CFTypeRef p)
{
    struct nvga_fake_cf *o = (struct nvga_fake_cf *) p;
    if (o && !o->immortal)
        o->refs++;
    return p;
}

void CFRelease(CFTypeRef p)
{
    struct nvga_fake_cf *o = (struct nvga_fake_cf *) p;
    if (!o || o->immortal)
        return;
    if (o->refs <= 0)
        abort();   /* over-release: a bug of nvga_ctl the host test must see */
    if (--o->refs)
        return;
    for (int i = 0; i < o->nd; i++) {
        CFRelease(o->k[i]);
        CFRelease(o->v[i]);
    }
    if (o->type == T_SURF)
        surf_gone(o->surf);
    free(o->s);
    free(o);
}

static pthread_mutex_t cf_lock = PTHREAD_MUTEX_INITIALIZER;
CFStringRef nvga_fake_cfstr(const char *s)
{
    static struct nvga_fake_cf *interned[128];
    static int n;
    pthread_mutex_lock(&cf_lock);
    for (int i = 0; i < n; i++)
        if (!strcmp(interned[i]->s, s)) {
            pthread_mutex_unlock(&cf_lock);
            return interned[i];
        }
    if (n == 128)
        abort();
    struct nvga_fake_cf *o = cf_new(T_STR);
    o->immortal = 1, o->s = strdup(s);
    interned[n++] = o;
    pthread_mutex_unlock(&cf_lock);
    return o;
}

CFStringRef CFStringCreateWithCString(CFAllocatorRef a, const char *s, CFStringEncoding e)
{
    (void) a, (void) e;
    struct nvga_fake_cf *o = cf_new(T_STR);
    o->s = strdup(s);
    return o;
}

bool CFStringGetCString(CFStringRef s, char *buf, CFIndex len, CFStringEncoding e)
{
    (void) e;
    if (!s || s->type != T_STR || (CFIndex) strlen(s->s) >= len)
        return false;
    strcpy(buf, s->s);
    return true;
}

CFNumberRef CFNumberCreate(CFAllocatorRef a, CFNumberType t, const void *v)
{
    (void) a;
    struct nvga_fake_cf *o = cf_new(T_NUM);
    o->n = t == kCFNumberSInt32Type ? *(const int32_t *) v : *(const int64_t *) v;
    return o;
}

static CFNumberRef num(long long n) { return CFNumberCreate(NULL, kCFNumberSInt64Type, &n); }

bool CFNumberGetValue(CFNumberRef n, CFNumberType t, void *v)
{
    if (!n || n->type != T_NUM)
        return false;
    if (t == kCFNumberSInt32Type)
        *(int32_t *) v = (int32_t) n->n;
    else
        *(int64_t *) v = n->n;
    return true;
}

bool CFBooleanGetValue(CFBooleanRef b) { return b && b->type == T_BOOL && b->b; }

CFMutableDictionaryRef CFDictionaryCreateMutable(CFAllocatorRef a, CFIndex cap, const CFDictionaryKeyCallBacks *k,
                                                 const CFDictionaryValueCallBacks *v)
{
    (void) a, (void) cap, (void) k, (void) v;
    return cf_new(T_DICT);
}

static int dict_find(CFDictionaryRef d, const void *k)
{
    const struct nvga_fake_cf *key = k;
    for (int i = 0; i < d->nd; i++)
        if (!strcmp(((const struct nvga_fake_cf *) d->k[i])->s, key->s))
            return i;
    return -1;
}

void CFDictionarySetValue(CFMutableDictionaryRef d, const void *k, const void *v)
{
    int i = dict_find(d, k);
    CFRetain(v);
    if (i >= 0) {
        CFRelease(d->v[i]);
        d->v[i] = v;
        return;
    }
    if (d->nd == 64)
        abort();
    d->k[d->nd] = CFRetain(k), d->v[d…7713 tokens truncated…mcpy(b, a, bytes);
    t.bar1_on_ns = t.bar1_off_ns = mono_ns() - t0 + 1;
    t0 = mono_ns();
    memcpy(a, b, bytes);
    t.ce_on_ns = t.ce_off_ns = (mono_ns() - t0) / 8 + 1;
    t.compare_bar1 = t.compare_ce_read = t.compare_ce_write = !memcmp(a, b, bytes);
    t.first_mismatch = ~0ull;
    free(a);
    free(b);
    t.state = 1, t.bound = 1, t.host_class = 0xc96f, t.ce_class = 0xc9b5, t.engine = 2, t.stage_bytes = 8u << 20;
    t.submits = 2 * ((bytes + (8u << 20) - 1) / (8u << 20)), t.waits = t.submits + 1, t.wake_callback = t.waits;
    t.timeouts = fault("ce-timeout") ? 1 : 0;
    memcpy(out, &t, sizeof t);
    return KERN_SUCCESS;
}

kern_return_t IOConnectCallStructMethod(io_connect_t cn, uint32_t sel, const void *in, size_t nin, void *out,
                                        size_t *nout)
{
    size_t none = 0;
    if (!nout)
        nout = &none;
    pthread_mutex_lock(&K);
    struct conn *c = conn_of(cn);
    kern_return_t kr = !c ? kIOReturnBadArgument
                     : c->svc == SVC_ACCEL ? accel_call(sel, in, nin, out, nout)
                     : c->svc == SVC_CTL ? ctl_call(sel, in, nin, out, nout) : kIOReturnUnsupported;
    pthread_mutex_unlock(&K);
    return kr;
}

/* ---------------------------------------------------------------- services and the registry ---- */

CFMutableDictionaryRef IOServiceMatching(const char *cls)
{
    stage_hooks();
    struct nvga_fake_cf *o = cf_new(T_DICT);
    dset(o, "IOProviderClass", CFStringCreateWithCString(NULL, cls, 0));
    return o;
}

static io_service_t match(CFDictionaryRef m)
{
    const struct nvga_fake_cf *c = CFDictionaryGetValue(m, CFSTR("IOProviderClass"));
    const char *cls = c ? c->s : "";
    return !strcmp(cls, "XnuNvgRM") ? SVC_RM : !strcmp(cls, "NVGAccelerator") ? SVC_ACCEL
         : !strcmp(cls, NVGA_CTL_SERVICE) ? SVC_CTL : !strcmp(cls, "IOPCIDevice") ? SVC_PCI : 0;
}

io_service_t IOServiceGetMatchingService(mach_port_t mp, CFDictionaryRef m)
{
    (void) mp;
    io_service_t s = match(m);
    CFRelease(m);
    return s;
}

static io_object_t iter_next;
kern_return_t IOServiceGetMatchingServices(mach_port_t mp, CFDictionaryRef m, io_iterator_t *it)
{
    (void) mp;
    iter_next = match(m);
    CFRelease(m);
    *it = 999;
    return KERN_SUCCESS;
}

io_object_t IOIteratorNext(io_iterator_t it)
{
    (void) it;
    io_object_t o = iter_next;
    iter_next = 0;
    return o;
}

kern_return_t IOObjectRelease(io_object_t o) { (void) o; return KERN_SUCCESS; }

kern_return_t IOServiceOpen(io_service_t s, task_port_t task, uint32_t type, io_connect_t *cn)
{
    (void) task;
    stage_hooks();
    if (s != SVC_RM && s != SVC_ACCEL && s != SVC_CTL)
        return kIOReturnBadArgument;
    if ((s == SVC_RM && type > 1) || (s != SVC_RM && type != NVGA_UC_CONTROL))
        return kIOReturnBadArgument;
    if (s == SVC_CTL && nvga_fake_geteuid())
        return kIOReturnNotPrivileged;
    pthread_mutex_lock(&K);
    kern_return_t kr = kIOReturnError;
    for (unsigned i = 0; i < 64; i++)
        if (!C[i].used) {
            C[i] = (struct conn){ 1, (int) s, type, NULL, NULL };
            *cn = CONN0 + i;
            kr = KERN_SUCCESS;
            break;
        }
    pthread_mutex_unlock(&K);
    return kr;
}

kern_return_t IOServiceClose(io_connect_t cn)
{
    pthread_mutex_lock(&K);
    struct conn *c = conn_of(cn);
    if (c) {
        if (c->svc == SVC_ACCEL) {   /* kext/nvga_surf.cpp a4_task_gone: grants and holds go with the connection */
            core_up();
            int others = 0;
            for (unsigned i = 0; i < 64; i++)
                others |= C[i].used && &C[i] != c && C[i].svc == SVC_ACCEL;
            if (!others)
                nvga_task_gone(&core, TASK);
        }
        mem_put(c->exported);
        memset(c, 0, sizeof *c);
    }
    pthread_mutex_unlock(&K);
    return c ? KERN_SUCCESS : kIOReturnBadArgument;
}

static struct { int metal; char plugin[16], gl[16]; } P = { 0, "nvgmetal", "apple" };

static CFDictionaryRef slots_dict(void)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
    dset(d, "NVGAResource::pageoff: copied", num((long long) SL.copied));
    dset(d, "NVGAResource::pageoff: forced after the wait for the holds ran out", num((long long) SL.forced));
    dset(d, "NVGAResource::pageoff: waited for the holds with the family's lock let go (2 s at most)", num((long long) SL.unlockw));
    dset(d, "NVGAResource::pageoff: waited for the holds with the family's lock held (100 ms at most)", num((long long) SL.lockw));
    dset(d, "cache: page-on after a CPU write", num((long long) SL.pageon));
    dset(d, "NVGAResource::free (bound plane dropped)", num((long long) SL.free_));
    dset(d, "NVGAVidMemory::allocPhysical (IOSurface plane)", num((long long) SL.alloc));
    dset(d, "cache: IOSurfaceDeviceCache::setCurrent", num((long long) SL.current));
    return d;
}

static CFDictionaryRef present_dict(void)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
    const struct { const char *k; long long v; } kv[] = {
        { "table", 1 }, { "device", 1 }, { "bind-status", 0 }, { "head-ok", 1 }, { "pool-made", 2 }, { "head", 0 },
        { "width", MODE_W }, { "height", MODE_H }, { "pitch-align", 256 }, { "scan-allocs", (long long) D.scan_allocs },
        { "plain-allocs", (long long) D.plain_allocs }, { "scan-alloc-failed", 0 }, { "pool-misses", 0 },
        { "nvgfb-flip-refused", 0 }, { "flip-not-scanout", (long long) D.not_scanout }, { "done-abandoned", 0 },
        { "nvgfb-last-flip-status", 0 }, { "flip-waits", 0 }, { "kapi-imports", 0 }, { "kapi-import-failed", 0 },
        { "nvgfb-homes", (long long) D.homes }, { "nvgfb-forgets", (long long) D.forgets }, { "nvgfb-forget-busy", 0 },
        { "forget-retried", 0 }, { "armed", D.armed }, { "arms", (long long) D.arms }, { "disarms", (long long) D.disarms },
        { "formats", 3 },
    };
    for (unsigned i = 0; i < sizeof kv / sizeof kv[0]; i++)
        dset(d, kv[i].k, num(kv[i].v));
    dset(d, "armed-by", CFStringCreateWithCString(NULL, "nvga_ctl (uid 0)", 0));
    if (D.rgb10a2[0])
        dset(d, "rgb10a2-fourcc", CFStringCreateWithCString(NULL, D.rgb10a2, 0));
    return d;
}

CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef key, CFAllocatorRef a, uint32_t opts)
{
    (void) a, (void) opts;
    const char *k = key->s;
    const char *layout = fault("layout-bad") ? "refused: NVGAIOFamily size 0x1a8, expected 0x1b0" : "ok: 27 classes, 18 vtables";
    CFTypeRef r = NULL;
    pthread_mutex_lock(&K);
    if (e == SVC_PCI) {
        if (!strcmp(k, "nvga-layout"))
            r = CFStringCreateWithCString(NULL, layout, 0);
        else if (!strcmp(k, "nvga-layout-vtables"))
            r = CFStringCreateWithCString(NULL, "18 compared, 0 differ", 0);
    } else if (e == SVC_ACCEL) {
        if (!strcmp(k, "nvga-layout"))
            r = CFStringCreateWithCString(NULL, layout, 0);
        else if (!strcmp(k, "nvga-state"))
            r = CFStringCreateWithCString(NULL, "started", 0);
        else if (!strcmp(k, "nvga-stay-loaded"))
            r = CFStringCreateWithCString(NULL, "held", 0);
        else if (!strcmp(k, "IOAccelRevision"))
            r = num(2);
        else if (!strcmp(k, "nvga-metal-plugin"))
            r = CFStringCreateWithCString(NULL, P.plugin, 0);
        else if (!strcmp(k, "nvga-gl"))
            r = CFStringCreateWithCString(NULL, P.gl, 0);
        else if (!strcmp(k, "nvga-metal"))
            r = P.metal ? kCFBooleanTrue : kCFBooleanFalse;
        else if (P.metal && !strcmp(k, "MetalPluginName"))
            r = CFStringCreateWithCString(NULL, "../../../Library/GPUBundles/NVGMetal", 0);
        else if (P.metal && !strcmp(k, "MetalPluginClassName"))
            r = CFStringCreateWithCString(NULL, "NVGMTLDevice", 0);
        else if (P.metal && !strcmp(k, "IOGLBundleName"))
            r = CFStringCreateWithCString(NULL, "AppleMetalOpenGLRenderer", 0);
        else if (!strcmp(k, "nvga-wsurf"))
            r = CFDictionaryCreateMutable(NULL, 0, NULL, NULL);
        else if (!strcmp(k, "nvga-slots"))
            r = slots_dict();
        else if (!strcmp(k, "nvga-present-armed"))
            r = D.armed ? kCFBooleanTrue : kCFBooleanFalse;
        else if (D.armed && !strcmp(k, "nvga-present"))
            r = present_dict();
    }
    pthread_mutex_unlock(&K);
    return r;
}

kern_return_t IORegistryEntrySetCFProperty(io_registry_entry_t e, CFStringRef key, CFTypeRef v)
{
    if (e != SVC_ACCEL)
        return kIOReturnUnsupported;
    if (nvga_fake_geteuid())
        return kIOReturnNotPrivileged;
    const char *k = key->s;
    pthread_mutex_lock(&K);
    kern_return_t kr = KERN_SUCCESS;
    if (!strcmp(k, "nvga-present") && CFGetTypeID(v) == T_BOOL) {
        core_up();
        D.armed = CFBooleanGetValue(v);
        D.arms += D.armed, D.disarms += !D.armed;
        if (D.armed && !D.thread) {
            pthread_t t;
            D.thread = !pthread_create(&t, NULL, vblank, NULL);
            if (D.thread)
                pthread_detach(t);
        } else if (!D.armed) {
            D.thread = 0;
        }
    } else if (!strcmp(k, "nvga-present") && CFGetTypeID(v) == T_DICT) {   /* P8: {"rgb10a2-fourcc": "XXXX"} */
        const struct nvga_fake_cf *f = CFDictionaryGetValue(v, CFSTR("rgb10a2-fourcc"));
        if (f && f->type == T_STR && strlen(f->s) == 4)
            snprintf(D.rgb10a2, sizeof D.rgb10a2, "%s", f->s);
        else
            kr = kIOReturnBadArgument;
    } else if (!strcmp(k, "nvga-metal") && CFGetTypeID(v) == T_BOOL) {
        P.metal = CFBooleanGetValue(v);
    } else {
        kr = kIOReturnBadArgument;
    }
    pthread_mutex_unlock(&K);
    return kr;
}

kern_return_t IORegistryEntryGetParentEntry(io_registry_entry_t e, const char *plane, io_registry_entry_t *parent)
{
    (void) plane;
    *parent = e == SVC_ACCEL ? SVC_PCI : 0;
    return *parent ? KERN_SUCCESS : kIOReturnBadArgument;
}
