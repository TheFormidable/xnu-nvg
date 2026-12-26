/* SPDX-License-Identifier: GPL-3.0-only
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
    d->k[d->nd] = CFRetain(k), d->v[d->nd++] = v;
}

CFDictionaryRef CFDictionaryCreate(CFAllocatorRef a, const void **keys, const void **values, CFIndex n,
                                   const CFDictionaryKeyCallBacks *k, const CFDictionaryValueCallBacks *v)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(a, n, k, v);
    for (CFIndex i = 0; i < n; i++)
        CFDictionarySetValue(d, keys[i], values[i]);
    return d;
}

static void dset(CFMutableDictionaryRef d, const char *k, CFTypeRef v)   /* consumes v */
{
    CFDictionarySetValue(d, CFSTR(k), v);
    CFRelease(v);
}

const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k)
{
    int i = d && d->type == T_DICT ? dict_find(d, k) : -1;
    return i >= 0 ? d->v[i] : NULL;
}

CFIndex CFDictionaryGetCount(CFDictionaryRef d) { return d ? d->nd : 0; }

void CFDictionaryGetKeysAndValues(CFDictionaryRef d, const void **keys, const void **values)
{
    for (int i = 0; i < d->nd; i++)
        keys[i] = d->k[i], values[i] = d->v[i];
}

CFTypeID CFGetTypeID(CFTypeRef o) { return o ? (CFTypeID) ((const struct nvga_fake_cf *) o)->type : 0; }
CFTypeID CFStringGetTypeID(void) { return T_STR; }
CFTypeID CFNumberGetTypeID(void) { return T_NUM; }
CFTypeID CFBooleanGetTypeID(void) { return T_BOOL; }
CFTypeID CFDictionaryGetTypeID(void) { return T_DICT; }

/* ---------------------------------------------------------------- the kernel's lock, the RM model ---- */

static pthread_mutex_t K = PTHREAD_MUTEX_INITIALIZER;   /* the family's lock and the RM's, together */
#define TASK 1ull                                          /* the one task: this process */
#define KCLIENT 0xc1d00001u                                /* NVGA's kernel RM client */

struct mem {
    int refs;
    uint32_t cls;          /* 0x3e system, 0x40 video, 0xda semaphore surface */
    uint64_t bytes;
    uint8_t *data;
    uint64_t sem[64];      /* 0xda: the values */
    uint32_t share[8];     /* clients that may DUP it */
    int scan;              /* scan-out allocation (flip) */
};
struct obj { int used; uint32_t client, handle, parent, cls; struct mem *m; };
static struct obj O[512];
static uint32_t user_clients[8], next_client = 0xc1e00000u, next_kh = 0x4e470100u;

/* the display: counters of "nvga-present" */
static struct {
    int armed, thread;
    uint64_t arms, disarms;
    char rgb10a2[8];
    uint64_t scan_allocs, plain_allocs, forgets, homes, flips, not_scanout;
} D;
#define MODE_W 1280u
#define MODE_H 720u

static struct mem *mem_new(uint32_t cls, uint64_t bytes)
{
    struct mem *m = calloc(1, sizeof *m);
    if (!m)
        abort();
    m->refs = 1, m->cls = cls, m->bytes = bytes;
    if (bytes && !(m->data = aligned_alloc(4096, (bytes + 4095) & ~4095ull)))
        abort();
    if (bytes)
        memset(m->data, 0x5a, bytes);
    return m;
}

static void mem_put(struct mem *m)
{
    if (!m || --m->refs)
        return;
    if (m->scan)
        D.forgets++;   /* NVGFramebuffer forgets a scan-out allocation once it is freed */
    free(m->data);
    free(m);
}

static struct obj *obj_find(uint32_t client, uint32_t handle)
{
    for (unsigned i = 0; i < sizeof O / sizeof O[0]; i++)
        if (O[i].used && O[i].client == client && O[i].handle == handle)
            return &O[i];
    return NULL;
}

static uint32_t obj_new(uint32_t client, uint32_t parent, uint32_t handle, uint32_t cls, struct mem *m)
{
    if (obj_find(client, handle))
        return NV_ERR_INSERT_DUPLICATE_NAME;
    for (unsigned i = 0; i < sizeof O / sizeof O[0]; i++)
        if (!O[i].used) {
            O[i] = (struct obj){ 1, client, handle, parent, cls, m };
            if (m)
                m->refs++;
            return NV_OK;
        }
    return NV_ERR_INSUFFICIENT_RESOURCES;
}

static void obj_drop(struct obj *o)
{
    const uint32_t c = o->client, h = o->handle;
    struct mem *m = o->m;
    memset(o, 0, sizeof *o);
    mem_put(m);
    for (unsigned i = 0; i < sizeof O / sizeof O[0]; i++)   /* children */
        if (O[i].used && O[i].client == c && O[i].parent == h && O[i].handle != h)
            obj_drop(&O[i]);
}

static int user_client(uint32_t c)
{
    for (unsigned i = 0; i < 8; i++)
        if (c && user_clients[i] == c)
            return 1;
    return 0;
}

static uint32_t rm_free_obj(uint32_t client, uint32_t handle)
{
    if (handle == client) {
        for (unsigned i = 0; i < sizeof O / sizeof O[0]; i++)
            if (O[i].used && O[i].client == client)
                obj_drop(&O[i]);
        for (unsigned i = 0; i < 8; i++)
            if (user_clients[i] == client)
                user_clients[i] = 0;
        return NV_OK;
    }
    struct obj *o = obj_find(client, handle);
    if (!o)
        return NV_ERR_OBJECT_NOT_FOUND;
    obj_drop(o);
    return NV_OK;
}

/* ---------------------------------------------------------------- connections (io_connect_t) ---- */

enum { SVC_RM = 1, SVC_ACCEL = 2, SVC_CTL = 3, SVC_PCI = 4 };
struct conn { int used, svc; uint32_t type; struct mem *exported, *mapped; };
static struct conn C[64];
#define CONN0 100u

static struct conn *conn_of(io_connect_t c) { return c >= CONN0 && c < CONN0 + 64 && C[c - CONN0].used ? &C[c - CONN0] : NULL; }
static struct conn *conn_index(int32_t fd) { return fd >= 0 && fd < 64 && C[fd].used ? &C[fd] : NULL; }

/* ---------------------------------------------------------------- NVGA's backend over the RM model ---- */

static struct nvga core;
static struct nvga_plane planes[16];
static struct { struct mem *m; uint32_t index; int used; } semrefs[64];

static struct mem *kmem(uint32_t h) { struct obj *o = obj_find(KCLIENT, h); return o ? o->m : NULL; }

static uint32_t be_vram_alloc(void *ctx, uint64_t bytes, uint32_t layout, uint32_t *rm_memory, uint64_t *granted)
{
    (void) ctx, (void) layout;
    const uint64_t g = (bytes + 0xffffull) & ~0xffffull;
    struct mem *m = mem_new(0x40, g);
    const uint32_t h = next_kh++;
    uint32_t st = obj_new(KCLIENT, KCLIENT, h, 0x40, m);
    mem_put(m);
    if (st)
        return NVGA_ST_NO_VRAM;
    *rm_memory = h, *granted = g;
    return 0;
}

static uint32_t be_vram_alloc_plane(void *ctx, const struct nvga_plane_desc *d, uint64_t bytes, uint32_t layout,
                                    uint32_t *rm_memory, uint64_t *granted)
{
    uint32_t st = be_vram_alloc(ctx, bytes, layout, rm_memory, granted);
    if (st)
        return st;
    if (D.armed && d->width == MODE_W && d->height == MODE_H) {
        kmem(*rm_memory)->scan = 1;
        D.scan_allocs++;
    } else {
        D.plain_allocs++;
    }
    return 0;
}

static void be_vram_free(void *ctx, uint32_t h) { (void) ctx; rm_free_obj(KCLIENT, h); }

static uint32_t be_share(void *ctx, uint32_t h, uint32_t client, int grant)
{
    (void) ctx;
    struct mem *m = kmem(h);
    if (!m)
        return NVGA_ST_RM;
    for (unsigned i = 0; i < 8; i++)
        if (m->share[i] == client) {
            if (!grant)
                m->share[i] = 0;
            return 0;
        }
    if (!grant)
        return 0;
    for (unsigned i = 0; i < 8; i++)
        if (!m->share[i]) {
            m->share[i] = client;
            return 0;
        }
    return NVGA_ST_LIMIT;
}

static int be_client_of_task(void *ctx, uint32_t client, uint64_t task) { (void) ctx; return task == TASK && user_client(client); }
static int be_fd_of_task(void *ctx, int32_t fd, uint64_t task) { (void) ctx; return task == TASK && conn_index(fd); }

static uint32_t be_export_fd(void *ctx, uint32_t h, int32_t fd)
{
    (void) ctx;
    struct conn *c = conn_index(fd);
    struct mem *m = kmem(h);
    if (!c || !m || c->svc != SVC_RM || c->type != 0 || c->exported)
        return NVGA_ST_INVALID;
    c->exported = m, m->refs++;
    return 0;
}

static uint32_t be_copy(void *ctx, uint32_t h, uint64_t cookie, uint64_t bytes, int to_vram)
{
    (void) ctx;
    struct mem *m = kmem(h);
    if (!m || bytes > m->bytes)
        return NVGA_ST_RM;
    uint8_t *sys = (uint8_t *) (uintptr_t) cookie;
    if (to_vram)
        memcpy(m->data, sys, bytes);
    else if (!fault("copy-drop"))
        memcpy(sys, m->data, bytes);
    return 0;
}

static uint32_t sem_slot(struct mem *m, uint32_t index, uint32_t *ref)
{
    for (unsigned i = 1; i < 64; i++)
        if (!semrefs[i].used) {
            semrefs[i].used = 1, semrefs[i].m = m, semrefs[i].index = index;
            m->refs++;
            *ref = i;
            return 0;
        }
    return NVGA_ST_LIMIT;
}

static uint32_t be_sem_ref(void *ctx, uint32_t client, uint32_t object, uint32_t index, uint32_t *ref)
{
    (void) ctx;
    struct obj *o = obj_find(client, object);
    if (!o || index >= 64)
        return NVGA_ST_RM;
    if (o->cls != 0xda)
        return NVGA_ST_UNSUPPORTED;
    return sem_slot(o->m, index, ref);
}

static uint32_t be_sem_ref_fd(void *ctx, int32_t fd, uint32_t index, uint32_t *ref)
{
    (void) ctx;
    struct conn *c = conn_index(fd);
    if (!c || !c->exported || index >= 64)
        return NVGA_ST_RM;
    if (c->exported->cls != 0xda)
        return NVGA_ST_UNSUPPORTED;
    return sem_slot(c->exported, index, ref);
}

static uint32_t be_sem_read(void *ctx, uint32_t ref, uint64_t *v)
{
    (void) ctx;
    if (ref >= 64 || !semrefs[ref].used)
        return NVGA_ST_RM;
    *v = fault("sem-stuck") ? 0 : semrefs[ref].m->sem[semrefs[ref].index];
    return 0;
}

static void be_sem_unref(void *ctx, uint32_t ref)
{
    (void) ctx;
    if (ref < 64 && semrefs[ref].used) {
        mem_put(semrefs[ref].m);
        memset(&semrefs[ref], 0, sizeof semrefs[ref]);
    }
}

static uint32_t be_flip(void *ctx, uint32_t head, uint32_t h, const struct nvga_plane_desc *d)
{
    (void) ctx, (void) head, (void) d;
    struct mem *m = kmem(h);
    if (!m || !m->scan) {
        D.not_scanout++;
        return NVGA_ST_UNSUPPORTED;
    }
    D.flips++;
    return 0;
}

static uint64_t be_now(void *ctx) { (void) ctx; return mono_ns(); }
static void be_log(void *ctx, const char *what, uint32_t s, uint32_t p, uint64_t a, uint64_t b)
{
    (void) ctx;
    if (getenv("NVGA_FAKE_VERBOSE"))
        fprintf(stderr, "[core] %s: surface %u plane %u 0x%llx 0x%llx\n", what, s, p, (unsigned long long) a,
                (unsigned long long) b);
}

static const struct nvga_backend BE = {
    .ctx = NULL, .client = KCLIENT, .vram_alloc = be_vram_alloc, .vram_free = be_vram_free, .share = be_share,
    .client_of_task = be_client_of_task, .fd_of_task = be_fd_of_task, .export_fd = be_export_fd, .copy = be_copy,
    .sem_ref = be_sem_ref, .sem_read = be_sem_read, .sem_unref = be_sem_unref, .sem_ref_fd = be_sem_ref_fd,
    .flip = be_flip, .vram_alloc_plane = be_vram_alloc_plane, .now_ns = be_now, .log = be_log,
};

static void core_up(void)
{
    static int up;
    if (!up) {
        nvga_init(&core, &BE, planes, 16, 1ull << 30);
        up = 1;
    }
}

/* ---------------------------------------------------------------- IOSurface and NVGA's device cache ---- */

struct surf {
    struct nvga_fake_cf *cf;
    uint32_t id, w, h, bpr, format;
    uint64_t bytes, seed, seen;
    int seen_valid, bound;
    uint8_t *mem;
    nvga_copy_timeline copies;
};
static struct surf *S[64];
static uint32_t next_surface = 0x101;

/* nvga-slots, as the kext counts them (kext/nvga_cache.cpp) */
static struct { uint64_t alloc, current, copied, forced, unlockw, lockw, pageon, free_; } SL;

const CFStringRef kIOSurfaceWidth = &(struct nvga_fake_cf){ .type = T_STR, .immortal = 1, .s = "IOSurfaceWidth" };
const CFStringRef kIOSurfaceHeight = &(struct nvga_fake_cf){ .type = T_STR, .immortal = 1, .s = "IOSurfaceHeight" };
const CFStringRef kIOSurfaceBytesPerElement =
    &(struct nvga_fake_cf){ .type = T_STR, .immortal = 1, .s = "IOSurfaceBytesPerElement" };
const CFStringRef kIOSurfaceBytesPerRow = &(struct nvga_fake_cf){ .type = T_STR, .immortal = 1, .s = "IOSurfaceBytesPerRow" };
const CFStringRef kIOSurfacePixelFormat = &(struct nvga_fake_cf){ .type = T_STR, .immortal = 1, .s = "IOSurfacePixelFormat" };

static long long dnum(CFDictionaryRef d, CFStringRef k)
{
    long long v = 0;
    CFNumberRef n = CFDictionaryGetValue(d, k);
    if (n)
        CFNumberGetValue(n, kCFNumberSInt64Type, &v);
    return v;
}

IOSurfaceRef IOSurfaceCreate(CFDictionaryRef props)
{
    stage_hooks();
    struct surf *s = calloc(1, sizeof *s);
    if (!s)
        abort();
    s->w = (uint32_t) dnum(props, kIOSurfaceWidth), s->h = (uint32_t) dnum(props, kIOSurfaceHeight);
    const uint32_t bpe = (uint32_t) dnum(props, kIOSurfaceBytesPerElement);
    s->bpr = (uint32_t) dnum(props, kIOSurfaceBytesPerRow);
    s->format = (uint32_t) dnum(props, kIOSurfacePixelFormat);
    if (!s->bpr)
        s->bpr = (s->w * bpe + 63) & ~63u;
    s->bytes = ((uint64_t) s->bpr * s->h + 4095) & ~4095ull;
    if (!s->w || !s->h || !bpe || !(s->mem = aligned_alloc(4096, s->bytes))) {
        free(s);
        return NULL;
    }
    memset(s->mem, 0, s->bytes);
    pthread_mutex_lock(&K);
    s->id = next_surface++;
    for (unsigned i = 0; i < 64; i++)
        if (!S[i]) {
            S[i] = s;
            break;
        }
    pthread_mutex_unlock(&K);
    s->cf = cf_new(T_SURF);
    s->cf->surf = s;
    return s->cf;
}

static struct surf *surf_lookup(uint32_t id)
{
    for (unsigned i = 0; i < 64; i++)
        if (S[i] && S[i]->id == id)
            return S[i];
    return NULL;
}

IOSurfaceID IOSurfaceGetID(IOSurfaceRef s) { return s->surf->id; }
size_t IOSurfaceGetAllocSize(IOSurfaceRef s) { return s->surf->bytes; }
size_t IOSurfaceGetBytesPerRow(IOSurfaceRef s) { return s->surf->bpr; }
void *IOSurfaceGetBaseAddress(IOSurfaceRef s) { return s->surf->mem; }

static struct nvga_plane *plane_of(uint32_t id)
{
    for (unsigned i = 0; i < 16; i++)
        if (planes[i].surface == id && planes[i].plane == 0)
            return &planes[i];
    return NULL;
}

/* kext/nvga_cache.cpp cache_bind (0.5.6, a3fcaed): the first grant or export binds the plane under the family lock
 * and gives it video memory; on 25G342 allocPhysical never comes without wire, which the 14.º K1 found (0x80000008) */
static uint32_t cache_get(struct surf *s)
{
    if (s->bound)
        return NVGA_ST_OK;
    struct nvga_plane_desc d = { s->w, s->h, s->bpr, s->format, s->bytes, NVGA_LAYOUT_PITCH, 1, nvga_vram_min(s->bpr, s->h), 0, 0 };
    uint32_t st = nvga_plane_add(&core, s->id, 0, TASK, &d, (uint64_t) (uintptr_t) s->mem);
    if (st)
        return st;
    s->bound = 1;
    SL.alloc++;
    return nvga_plane_vram(&core, s->id, 0);
}

/* kext/nvga_cache.cpp cache_acquire: a CPU write since NVGA last looked is paged on */
static uint32_t cache_acquire(struct surf *s)
{
    struct nvga_plane *p = plane_of(s->id);
    if (!p)
        return NVGA_ST_NO_SURFACE;
    if (p->rm_memory && (p->valid & NVGA_VALID_SYS) && nvga_po_cpu_may_have_written(s->seen, s->seen_valid, s->seed)) {
        uint32_t st = nvga_cpu_lock(&core, s->id, 0, 1);
        if (st == NVGA_ST_OK)
            st = nvga_cpu_unlock(&core, s->id, 0);
        if (st == NVGA_ST_OK)
            SL.pageon++;
        else if (st != NVGA_ST_BUSY)
            return st;
    }
    return NVGA_ST_OK;
}

/* the page-off of IOSurfaceLock through the device cache (kext/nvga_cache.cpp NVGAResource::pageoff) */
struct po_ctx { struct surf *s; uint32_t rm_memory; };
static int po_ready(void *c) { return nvga_ready(&core, ((struct po_ctx *) c)->s->id, 0); }
static int po_sys(void *c) { struct nvga_plane *p = plane_of(((struct po_ctx *) c)->s->id); return !p || (p->valid & NVGA_VALID_SYS); }
static int po_same(void *c)
{
    struct po_ctx *x = c;
    struct nvga_plane *p = plane_of(x->s->id);
    return x->s->bound && p && p->rm_memory == x->rm_memory;
}
static void po_unlock(void *c) { (void) c; pthread_mutex_unlock(&K); }
static void po_lock(void *c) { (void) c; pthread_mutex_lock(&K); }
static void po_pause(void *c, int locked) { (void) c, (void) locked; usleep(1000); }
static uint64_t po_now(void *c) { (void) c; return mono_ns(); }

IOReturn IOSurfaceLock(IOSurfaceRef r, uint32_t opts, uint32_t *seed)
{
    (void) opts, (void) seed;
    struct surf *s = r->surf;
    pthread_mutex_lock(&K);
    struct nvga_plane *p = s->bound ? plane_of(s->id) : NULL;
    if (p && p->rm_memory && !(p->valid & NVGA_VALID_SYS)) {
        struct po_ctx x = { s, p->rm_memory };
        const struct nvga_po_ops ops = { &x, po_ready, po_sys, po_same, po_unlock, po_lock, po_pause, po_now };
        struct nvga_po_stats st;
        memset(&st, 0, sizeof st);
        const enum nvga_po_path path = nvga_po_decide(&ops, &s->copies, 1, 0, &st);
        SL.unlockw += st.unlocked_waits, SL.lockw += st.locked_pinned + st.locked_not_owner;
        if (path == NVGA_PO_COPY || path == NVGA_PO_FORCED) {
            const unsigned long long n = nvga_copy_ticket_issue(&s->copies);
            const uint32_t c = nvga_cpu_pageoff(&core, s->id, 0, path == NVGA_PO_FORCED);
            if (c == NVGA_ST_OK) {
                nvga_copy_ticket_complete(&s->copies, n);
                (*(path == NVGA_PO_FORCED ? &SL.forced : &SL.copied))++;
            }
        }
    }
    pthread_mutex_unlock(&K);
    return kIOReturnSuccess;
}

IOReturn IOSurfaceUnlock(IOSurfaceRef r, uint32_t opts, uint32_t *seed)
{
    (void) seed;
    if (!(opts & kIOSurfaceLockReadOnly))
        __atomic_add_fetch(&r->surf->seed, 1, __ATOMIC_RELAXED);
    return kIOReturnSuccess;
}

/* the IOSurface goes: its device cache's resource drops the plane (kext/nvga_surf.cpp a4_unbind) */
static void surf_gone(struct surf *s)
{
    pthread_mutex_lock(&K);
    if (s->bound) {
        struct nvga_plane *p = plane_of(s->id);
        if (p && p->rm_memory && !(p->valid & NVGA_VALID_SYS))
            nvga_cpu_pageoff(&core, s->id, 0, 0);
        nvga_plane_remove(&core, s->id, 0);
        SL.free_++;
    }
    for (unsigned i = 0; i < 64; i++)
        if (S[i] == s)
            S[i] = NULL;
    pthread_mutex_unlock(&K);
    free(s->mem);
    free(s);
}

/* ---------------------------------------------------------------- the display ---- */

static void *vblank(void *x)
{
    (void) x;
    for (;;) {
        usleep(4000);
        pthread_mutex_lock(&K);
        const int on = D.armed;
        if (on) {
            nvga_present_vblank(&core, 0);
            nvga_present_tick(&core, 0);
        }
        pthread_mutex_unlock(&K);
        if (!on)
            return NULL;
    }
}

/* ---------------------------------------------------------------- user clients ---- */

static uint64_t rm_escape(struct conn *c, uint32_t esc, void *arg, uint32_t size)
{
    if (c->svc != SVC_RM)
        return EINVAL;
    switch (esc) {
    case NV_ESC_CARD_INFO: {
        nv_ioctl_card_info_t *ci = arg;
        if (size < sizeof *ci)
            return EINVAL;
        memset(ci, 0, sizeof *ci);
        ci->valid = 1, ci->gpu_id = 0x2d00;
        return 0;
    }
    case NV_ESC_ATTACH_GPUS_TO_FD:
        return 0;
    case NV_ESC_RM_ALLOC: {
        NVOS21_PARAMETERS *a = arg;
        if (size != sizeof *a)
            return EINVAL;
        void *p = NvP64_VALUE(a->pAllocParms);
        if (a->hClass == NV01_ROOT_CLIENT) {
            unsigned i = 0;
            while (i < 8 && user_clients[i])
                i++;
            if (i == 8) {
                a->status = NV_ERR_INSUFFICIENT_RESOURCES;
                return 0;
            }
            user_clients[i] = next_client++;
            *(NvHandle *) p = a->hObjectNew = user_clients[i];
            a->status = NV_OK;
            return 0;
        }
        if (!user_client(a->hRoot)) {
            a->status = NV_ERR_INVALID_CLIENT;
            return 0;
        }
        struct mem *m = NULL;
        if (a->hClass == NV01_MEMORY_SYSTEM) {
            m = mem_new(0x3e, ((NV_MEMORY_ALLOCATION_PARAMS *) p)->size);
        } else if (a->hClass == NV_SEMAPHORE_SURFACE) {
            const NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS *sp = p;
            struct obj *sm = obj_find(a->hRoot, sp->hSemaphoreMem);
            if (!sm || sm->cls != NV01_MEMORY_SYSTEM) {
                a->status = NV_ERR_INVALID_OBJECT_HANDLE;
                return 0;
            }
            m = mem_new(0xda, 0);
        } else if (a->hClass != NV01_DEVICE_0 && a->hClass != NV20_SUBDEVICE_0) {
            a->status = NV_ERR_INVALID_CLASS;
            return 0;
        }
        a->status = obj_new(a->hRoot, a->hObjectParent, a->hObjectNew, a->hClass == NV01_MEMORY_SYSTEM ? 0x3e : a->hClass, m);
        mem_put(m);
        return 0;
    }
    case NV_ESC_RM_FREE: {
        NVOS00_PARAMETERS *f = arg;
        f->status = rm_free_obj(f->hRoot, f->hObjectOld);
        return 0;
    }
    case NV_ESC_RM_DUP_OBJECT: {
        NVOS55_PARAMETERS *d = arg;
        struct obj *src = obj_find(d->hClientSrc, d->hObjectSrc);
        int ok = src && user_client(d->hClient);
        if (ok && src->client != d->hClient) {
            ok = 0;
            for (unsigned i = 0; src->m && i < 8; i++)
                ok |= src->m->share[i] == d->hClient;
        }
        d->status = !src ? NV_ERR_OBJECT_NOT_FOUND : !ok ? NV_ERR_INSUFFICIENT_PERMISSIONS
                  : obj_new(d->hClient, d->hParent, d->hObject, src->cls, src->m);
        return 0;
    }
    case NV_ESC_RM_CONTROL: {
        NVOS54_PARAMETERS *k = arg;
        void *p = NvP64_VALUE(k->params);
        struct obj *o = obj_find(k->hClient, k->hObject);
        k->status = NV_OK;
        if (k->cmd == NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT) {
            NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS *l = p;
            if (!o || o->cls != NV20_SUBDEVICE_0) {
                k->status = NV_ERR_INVALID_OBJECT_HANDLE;
                return 0;
            }
            l->size = 16, l->maxSubmittedSemaphoreValueOffset = 8;
            l->caps = NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_64BIT_SEMAPHORES_SUPPORTED;
        } else if (k->cmd == NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE) {
            NV_SEMAPHORE_SURFACE_CTRL_SET_VALUE_PARAMS *v = p;
            if (!o || o->cls != 0xda || v->index >= 64 || v->newValue < o->m->sem[v->index])
                k->status = NV_ERR_INVALID_ARGUMENT;
            else
                o->m->sem[v->index] = v->newValue;
        } else if (k->cmd == NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD) {
            NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TO_FD_PARAMS *x = p;
            struct obj *e = obj_find(k->hClient, x->object.data.rmObject.hObject);
            struct conn *to = conn_index(x->fd);
            if (!user_client(k->hClient) || k->hObject != k->hClient || !e || !e->m || !to || to->exported)
                k->status = NV_ERR_INVALID_ARGUMENT;
            else
                to->exported = e->m, e->m->refs++;
        } else if (k->cmd == NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD) {
            NV0000_CTRL_OS_UNIX_IMPORT_OBJECT_FROM_FD_PARAMS *x = p;
            struct conn *from = conn_index(x->fd);
            if (!user_client(k->hClient) || !from || !from->exported)
                k->status = NV_ERR_INVALID_ARGUMENT;
            else
                k->status = obj_new(k->hClient, x->object.data.rmObject.hParent, x->object.data.rmObject.hObject,
                                    from->exported->cls, from->exported);
        } else {
            k->status = NV_ERR_NOT_SUPPORTED;
        }
        return 0;
    }
    case NV_ESC_RM_MAP_MEMORY: {
        nv_ioctl_nvos33_parameters_with_fd *m = arg;
        struct obj *o = obj_find(m->params.hClient, m->params.hMemory);
        struct conn *g = conn_index(m->fd);
        if (!o || !o->m || !o->m->data || m->params.length > o->m->bytes || !g || g->type != 1)
            m->params.status = NV_ERR_INVALID_ARGUMENT;
        else
            g->mapped = o->m, m->params.status = NV_OK, m->params.pLinearAddress = NV_PTR_TO_NvP64(o->m->data);
        return 0;
    }
    case NV_ESC_RM_UNMAP_MEMORY: {
        NVOS34_PARAMETERS *u = arg;
        u->status = NV_OK;
        return 0;
    }
    }
    return ENOTTY;
}

kern_return_t IOConnectCallScalarMethod(io_connect_t cn, uint32_t sel, const uint64_t *in, uint32_t nin, uint64_t *out,
                                        uint32_t *nout)
{
    pthread_mutex_lock(&K);
    struct conn *c = conn_of(cn);
    kern_return_t kr = KERN_SUCCESS;
    if (!c || c->svc != SVC_RM) {
        kr = kIOReturnBadArgument;
    } else if (sel == 1 && nin == 3 && *nout == 1) {
        out[0] = rm_escape(c, (uint32_t) in[0], (void *) (uintptr_t) in[1], (uint32_t) in[2]);
    } else if (sel == 2 && *nout == 1) {
        out[0] = (uint64_t) (c - C);
    } else if (sel == 4 && nin == 2 && *nout == 2) {
        out[0] = c->mapped && in[0] <= c->mapped->bytes ? 0 : EINVAL;
        out[1] = c->mapped ? (uint64_t) (uintptr_t) c->mapped->data : 0;
    } else if (sel == 5) {
        out[0] = 0;
    } else {
        kr = kIOReturnBadArgument;
    }
    pthread_mutex_unlock(&K);
    return kr;
}

/* NVGAccelerator's NVGA_UC_CONTROL, as kext/nvga_surf.cpp NVGAUserClient::call routes it. K held. */
static kern_return_t accel_call(uint32_t sel, const void *in, size_t nin, void *out, size_t *nout)
{
    core_up();
    if (sel == NVGA_SEL_CAPS) {
        struct nvga_caps c;
        if (nin || *nout != sizeof c)
            return kIOReturnBadArgument;
        memset(&c, 0, sizeof c);
        c.abi_major = NVGA_ABI_MAJOR, c.abi_minor = NVGA_ABI_MINOR;
        c.rm_version[0] = 620, c.rm_version[1] = 70, c.rm_version[2] = 6;
        c.vram_budget = 1ull << 30, c.max_grants_per_plane = NVGA_MAX_GRANTS, c.max_holds_per_plane = NVGA_MAX_HOLDS;
        memcpy(out, &c, sizeof c);
        return KERN_SUCCESS;
    }
    if (sel == NVGA_SEL_HOLD) {
        struct nvga_hold_req h;
        if (nin != sizeof h || *nout != sizeof h)
            return kIOReturnBadArgument;
        memcpy(&h, in, sizeof h);
        nvga_hold(&core, TASK, (uint32_t) getpid(), &h);
        if (h.status != NVGA_ST_OK && h.op == NVGA_HOLD_OPEN)
            h.hold = 0;
        memcpy(out, &h, sizeof h);
        return KERN_SUCCESS;
    }
    if (sel == NVGA_SEL_PRESENT_STATS) {
        struct nvga_present_stats r;
        if (nin != sizeof r || *nout != sizeof r)
            return kIOReturnBadArgument;
        memcpy(&r, in, sizeof r);
        const uint32_t head = r.head;
        if (head >= NVGA_MAX_HEADS) {
            memset(&r, 0, sizeof r);
            r.head = head, r.status = NVGA_ST_INVALID;
        } else {
            r = core.heads[head].stats;
            r.head = head, r.status = NVGA_ST_OK;
        }
        memcpy(out, &r, sizeof r);
        return KERN_SUCCESS;
    }
    if (sel == NVGA_SEL_PRESENT_SUBMIT) {   /* kext/nvga_present.cpp present_call */
        struct nvga_present_submit r;
        if (nin != sizeof r || *nout != sizeof r)
            return kIOReturnBadArgument;
        if (nvga_fake_geteuid())
            return kIOReturnNotPrivileged;
        memcpy(&r, in, sizeof r);
        r.status = NVGA_ST_OK;
        if (r.head >= NVGA_MAX_HEADS || r.pad) {
            r.status = NVGA_ST_INVALID;
        } else if (!r.surface) {
            r.status = nvga_present_off(&core, r.head);
            if (r.status == NVGA_ST_OK)
                D.homes++;
        } else if (!surf_lookup(r.surface)) {
            r.status = NVGA_ST_NO_SURFACE;
        } else if (!D.armed) {
            r.status = NVGA_ST_UNSUPPORTED;
        } else {
            r.status = nvga_present_submit(&core, r.head, r.surface, r.plane, (int) r.vsync);
        }
        memcpy(out, &r, sizeof r);
        return KERN_SUCCESS;
    }
    union { struct nvga_surf_share share; struct nvga_surf_export exp; struct nvga_surf_state state; } r;
    size_t size = sel == NVGA_SEL_SURF_GRANT || sel == NVGA_SEL_SURF_DIRTY ? sizeof r.share
                : sel == NVGA_SEL_SURF_EXPORT ? sizeof r.exp : sel == NVGA_SEL_SURF_STATE ? sizeof r.state : 0;
    if (!size)
        return kIOReturnUnsupported;
    if (nin != size || *nout != size)
        return kIOReturnBadArgument;
    memcpy(&r, in, size);
    const uint32_t id = sel == NVGA_SEL_SURF_EXPORT ? r.exp.surface : sel == NVGA_SEL_SURF_STATE ? r.state.surface : r.share.surface;
    const uint32_t plane = sel == NVGA_SEL_SURF_EXPORT ? r.exp.plane : sel == NVGA_SEL_SURF_STATE ? r.state.plane : r.share.plane;
    struct surf *s = id ? surf_lookup(id) : NULL;
    uint32_t fail = 0;
    switch (sel) {
    case NVGA_SEL_SURF_GRANT:
    case NVGA_SEL_SURF_EXPORT: {
        uint32_t st = !s ? NVGA_ST_NO_SURFACE : (plane & 0xffffu) ? NVGA_ST_UNSUPPORTED : cache_get(s);
        if (st == NVGA_ST_OK)
            st = cache_acquire(s);
        if (st) {
            fail = st;
            break;
        }
        if (sel == NVGA_SEL_SURF_GRANT)
            nvga_grant(&core, TASK, 1, &r.share);
        else
            nvga_export(&core, TASK, 1, &r.exp);
        s->seen = s->seed, s->seen_valid = 1;   /* cache_current */
        SL.current++;
        break;
    }
    case NVGA_SEL_SURF_DIRTY:
        nvga_dirty(&core, TASK, s != NULL, &r.share);
        break;
    case NVGA_SEL_SURF_STATE:
        if (s)
            nvga_state(&core, &r.state);
        else
            fail = NVGA_ST_NO_SURFACE;
        break;
    }
    if (fail) {
        if (sel == NVGA_SEL_SURF_EXPORT) {
            r.exp.block = r.exp.pad = 0, r.exp.status = fail;
        } else if (sel == NVGA_SEL_SURF_STATE) {
            memset(&r.state, 0, sizeof r.state);
            r.state.surface = id, r.state.plane = plane, r.state.status = fail;
        } else {
            r.share.source_client = r.share.source_memory = r.share.block = 0, r.share.status = fail;
        }
    }
    memcpy(out, &r, size);
    return KERN_SUCCESS;
}

/* NVGAControl's SELFTEST_CE record: what the copy engine run reports on the card, made here from two host copies so
 * that nvga_ctl ce's criteria have a record to judge (the copy engine itself is only the card's). */
static kern_return_t ctl_call(uint32_t sel, const void *in, size_t nin, void *out, size_t *nout)
{
    if (sel == NVGA_SEL_CAPS) {
        struct nvga_caps c;
        if (nin || *nout != sizeof c)
            return kIOReturnBadArgument;
        memset(&c, 0, sizeof c);
        c.abi_major = NVGA_ABI_MAJOR, c.abi_minor = NVGA_ABI_MINOR;
        memcpy(out, &c, sizeof c);
        return KERN_SUCCESS;
    }
    if (sel != NVGA_SEL_SELFTEST_CE)
        return kIOReturnUnsupported;
    struct nvga_selftest_ce t;
    if (nin != sizeof t || *nout != sizeof t)
        return kIOReturnBadArgument;
    memcpy(&t, in, sizeof t);
    if (t.version != NVGA_SELFTEST_CE_VERSION || !t.mib || t.mib > NVGA_SELFTEST_MAX_MIB)
        return kIOReturnBadArgument;
    const uint64_t bytes = (uint64_t) t.mib << 20;
    uint8_t *a = malloc(bytes), *b = malloc(bytes);
    if (!a || !b)
        abort();
    for (uint64_t i = 0; i < bytes; i++)
        a[i] = (uint8_t) (i * 131u);
    uint64_t t0 = mono_ns();
    memcpy(b, a, bytes);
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
            r = CFStringCreateWithCString(NULL, strcmp(P.gl, "nvgl") ? "AppleMetalOpenGLRenderer"
                                                                     : "../../../Library/GPUBundles/NVGGL", 0);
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
    } else if (!strcmp(k, "nvga-gl") && CFGetTypeID(v) == T_STR && (!strcmp(((const struct nvga_fake_cf *) v)->s, "apple") ||
                                                                 !strcmp(((const struct nvga_fake_cf *) v)->s, "nvgl"))) {
        snprintf(P.gl, sizeof P.gl, "%s", ((const struct nvga_fake_cf *) v)->s);   /* NVGA's closed list (nvga_gate.cpp nvga_gl_bundles) */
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
