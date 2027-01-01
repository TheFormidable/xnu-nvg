/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: everything the device needs, opened together (nvg_frontal.h). */
#include "nvg_frontal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include "nvg_shader.h"
#include "nvg_ngx.h"
#include "nvg_game_priority.h"
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <dlfcn.h>
#include <CoreFoundation/CoreFoundation.h>
#endif
#include "../../native/nvg_note.h"   /* notes never block on a full stderr pipe */

/* NGX for MetalFX (metal/docs/13): only in a process that has MetalFX loaded, is not the compositor, and either links
 * MetalFX from one of its own images or says it is a game. Its device extensions make the driver load its CUDA module
 * (~20 MiB of VRAM per process), and macOS 26's frameworks drag MetalFX into dozens of processes that never call it.
 * The extensions can only be asked for with the device; NGX itself starts at the first use of DLSS (nvg_frontal_ngx):
 * system frameworks load MetalFX into processes that never call it (DockHelper), and NGX's init cost them 1.7 s and
 * 100 MB (the first right click on a Dock icon). */
static char ngx_why[256] = "not asked";
const char *nvg_frontal_ngx_why(void) { return ngx_why; }
static int process_is_game(void);
#ifdef __APPLE__
/* 1 when an image that is not the system's (the app's executable, its frameworks and plugins) links MetalFX */
static int app_links_metalfx(void)
{
    for (uint32_t i = 0, n = _dyld_image_count(); i < n; i++) {
        const char *name = _dyld_get_image_name(i);
        if (!name || !strncmp(name, "/System/", 8) || !strncmp(name, "/usr/lib/", 9) || !strncmp(name, "/Library/Apple/", 15) ||
            !strncmp(name, "/Library/GPUBundles/", 20)) continue;
        const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (!h || h->magic != MH_MAGIC_64) continue;
        const struct load_command *lc = (const struct load_command *)(h + 1);
        for (uint32_t k = 0; k < h->ncmds; k++, lc = (const struct load_command *)((const char *)lc + lc->cmdsize)) {
            if (lc->cmd != LC_LOAD_DYLIB && lc->cmd != LC_LOAD_WEAK_DYLIB && lc->cmd != LC_REEXPORT_DYLIB &&
                lc->cmd != LC_LOAD_UPWARD_DYLIB && lc->cmd != LC_LAZY_LOAD_DYLIB) continue;
            const struct dylib_command *dc = (const struct dylib_command *)lc;
            if (strstr((const char *)dc + dc->dylib.name.offset, "/MetalFX.framework/")) return 1;
        }
    }
    return 0;
}
#endif
static int ngx_wanted(void)
{
#ifdef __APPLE__
    if (getuid() < 500) { snprintf(ngx_why, sizeof ngx_why, "a system account (the compositor)"); return 0; }
    for (uint32_t i = 0, n = _dyld_image_count(); i < n; i++) {
        const char *name = _dyld_get_image_name(i);
        if (name && strstr(name, "/MetalFX.framework/")) {
            /* NVG_NGX=1: every process with MetalFX loaded, as before (an app that only dlopens it) */
            const char *e = getenv("NVG_NGX");
            if ((e && e[0] == '1') || app_links_metalfx() || process_is_game()) return 1;
            snprintf(ngx_why, sizeof ngx_why, "only the system's frameworks link MetalFX here (NVG_NGX=1 forces it)");
            return 0;
        }
    }
    snprintf(ngx_why, sizeof ngx_why, "MetalFX is not loaded in this process");
#endif
    return 0;
}
#ifdef __APPLE__
static void mkdir_p(char *path)
{
    for (char *p = path + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(path, 0700); *p = '/'; }
    mkdir(path, 0700);
}
#endif
static struct nvg_ngx *ngx_load(void *runtime)
{
    if (!ngx_wanted()) return NULL;
    nvg_ngx_dlopen_fn o = (nvg_ngx_dlopen_fn)nvg_frontal_runtime_symbol(runtime, "nvg_backend_guest_dlopen_v1");
    nvg_ngx_dlsym_fn s = (nvg_ngx_dlsym_fn)nvg_frontal_runtime_symbol(runtime, "nvg_backend_guest_dlsym_v1");
    char why[200];
    struct nvg_ngx *n = nvg_ngx_load(o, s, why, sizeof why);
    if (!n) {
        /* the guest loader's own reason (a missing dependency, a path the sandbox refuses, a manifest mismatch...) */
        const char *(*err)(void) = (const char *(*)(void))nvg_frontal_runtime_symbol(runtime, "nvg_backend_guest_dlerror_v1");
        const char *e = err ? err() : NULL;
        snprintf(ngx_why, sizeof ngx_why, "%s%s%s", why, e && *e ? ": " : "", e && *e ? e : "");
    }
    return n;
}
static void ngx_start(struct nvg_frontal *f)
{
    struct nvg_ngx *n = f->ngx;
    const char *(*dir)(void) = (const char *(*)(void))nvg_frontal_runtime_symbol(f->runtime, "nvg_backend_driver_dir_v1");
    const char *snip = dir ? dir() : NULL;
    char app[1024] = "";
#ifdef __APPLE__
    size_t k = confstr(_CS_DARWIN_USER_CACHE_DIR, app, sizeof app);
    if (k && k < sizeof app - 32) { strcat(app, "com.theformidable.nvgmetal/ngx"); mkdir_p(app); }
#endif
    char why[200];
    if (!snip || !app[0]) snprintf(ngx_why, sizeof ngx_why, "no %s directory", snip ? "user cache" : "vendor");
    else if (nvg_ngx_start(n, f->device, (PFN_vkGetInstanceProcAddr)f->ngx_gipa, app, snip, why, sizeof why)) snprintf(ngx_why, sizeof ngx_why, "%s", why);
    else snprintf(ngx_why, sizeof ngx_why, "started");
}

/* M33: the main bundle's Info.plist says the process is a game (LSSupportsGameMode or a games category) */
static int process_is_game(void)
{
#ifdef __APPLE__
    CFBundleRef b = CFBundleGetMainBundle();
    if (!b) return 0;
    CFTypeRef gm = CFBundleGetValueForInfoDictionaryKey(b, CFSTR("LSSupportsGameMode"));
    int supports = gm && CFGetTypeID(gm) == CFBooleanGetTypeID() && CFBooleanGetValue((CFBooleanRef)gm);
    char cat[128] = "";
    CFTypeRef c = CFBundleGetValueForInfoDictionaryKey(b, CFSTR("LSApplicationCategoryType"));
    if (c && CFGetTypeID(c) == CFStringGetTypeID()) CFStringGetCString((CFStringRef)c, cat, sizeof cat, kCFStringEncodingUTF8);
    return nvg_game_is_game(supports, cat[0] ? cat : NULL);
#else
    return 0;
#endif
}

/* what is made on the device once it exists: the S3 context, B5's CPU rebind and the ICD's fd operations */
static int device_attach(struct nvg_frontal *f, char *why, size_t why_len)
{
    const struct nvg_device_caps *caps = nvg_device_caps(f->device);
    if (!(f->s3 = nvg_s3_ctx_create(nvg_device_vk(f->device), nvg_device_gdpa(f->device), &caps->props,
                                    f->key_cache[0] ? f->key_cache : NULL))) {
        snprintf(why, why_len, "S3 pipeline context refused (pipeline binary entry points or the global key)"); return -1;
    }
    nvg_s3_ctx_task_table(f->s3, caps->task_stage);   /* object functions: task donors that read the object layout's table */
    /* B5: a rebuilt device's host-visible memory shows again at the app's old CPU addresses */
    nvg_device_set_cpu_rebind(f->device, nvg_frontal_runtime_cpu_rebind(f->runtime));
    {
        int (*hold)(uint64_t, uint64_t, int) = NULL, (*unbind)(uint64_t, uint64_t) = NULL;
        nvg_frontal_runtime_cpu_hold(f->runtime, &hold, &unbind);
        nvg_device_set_cpu_hold(f->device, hold, unbind);
    }
    {
        int (*fd_dup)(int) = NULL, (*fd_close)(int) = NULL;
        nvg_frontal_runtime_fd_ops(f->runtime, &fd_dup, &fd_close);
        nvg_device_set_fd_ops(f->device, fd_dup, fd_close);
    }
    return 0;
}

/* macOS's own processes (WindowServer, Finder, Dock, daemons; not the applications of /System/Applications) */
static int process_is_system(void)
{
#ifdef __APPLE__
    char path[1024]; uint32_t n = sizeof path;
    if (_NSGetExecutablePath(path, &n)) return 0;
    if (!strncmp(path, "/System/Applications/", 21) || !strncmp(path, "/usr/local/", 11)) return 0;
    return !strncmp(path, "/System/", 8) || !strncmp(path, "/usr/", 5) || !strncmp(path, "/Library/Apple/", 15);
#else
    return 0;
#endif
}

#ifdef __APPLE__
/* a NUL-separated string table holds one of the calls that make an acceleration structure */
static int strings_make_as(const char *p, unsigned long n)
{
    static const char *const sel[] = { "accelerationStructureSizesWithDescriptor:",
                                       "newAccelerationStructureWithDescriptor:", "newAccelerationStructureWithSize:" };
    for (const char *end = p + n; p < end; ) {
        const char *z = memchr(p, 0, (size_t)(end - p));
        if (!z) return 0;
        for (size_t i = 0; i < sizeof sel / sizeof *sel; i++)
            if (!strcmp(p, sel[i])) return 1;
        p = z + 1;
    }
    return 0;
}
#endif

/* does the application's own code (its executable and the libraries it ships; not macOS's, not this bundle) build
 * acceleration structures: the selector is there for Objective-C (__objc_methname) and metal-cpp (__cstring) */
static int process_uses_rt(void)
{
#ifdef __APPLE__
    Dl_info self;
    if (!dladdr((const void *)process_uses_rt, &self)) return 1;
    for (uint32_t i = 0, count = _dyld_image_count(); i < count; i++) {
        const char *path = _dyld_get_image_name(i);
        const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (!path || !h || (const void *)h == self.dli_fbase) continue;
        if (strncmp(path, "/System/Applications/", 21) &&
            (!strncmp(path, "/System/", 8) || !strncmp(path, "/usr/lib/", 9) || !strncmp(path, "/Library/Apple/", 15)))
            continue;
        static const char *const sect[] = { "__objc_methname", "__cstring" };
        for (int k = 0; k < 2; k++) {
            unsigned long n = 0;
            const uint8_t *p = getsectiondata(h, "__TEXT", sect[k], &n);
            if (p && strings_make_as((const char *)p, n)) return 1;
        }
    }
#endif
    return 0;
}

static int frontal_open_here(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     const char *compute_layout, const char *graphics_layout, struct nvg_frontal *f, char *why, size_t why_len)
{
    memset(f, 0, sizeof *f);
    PFN_vkGetInstanceProcAddr gipa = NULL;
    void *lk = NULL, *gi = NULL;
    if (nvg_frontal_runtime_open(app, &f->runtime, &gipa, &lk, &gi, why, why_len)) return -1;
    /* ray tracing is on for applications whose code builds acceleration structures and off for the rest: the driver loads
     * its CUDA module for a device with them (+0.5 s, +146 MB per process, README-rt.md). NVGMETAL_RAYTRACING=1 or 0
     * overrides. */
    const char *rt = getenv("NVGMETAL_RAYTRACING");
    const int rt_on = rt ? !strcmp(rt, "1") : !process_is_system() && process_uses_rt();
    struct nvg_device_info di = { gipa, 0x10de, NVG_DEV_EXPORTABLE_TIMELINE | (rt_on ? NVG_DEV_RAY_TRACING : 0) |
                                  (getenv("NVG_GAME_GPU_PRIORITY") && process_is_game() ? NVG_DEV_GAME : 0), app,
                                  NULL, 0 };
    struct nvg_ngx *ngx = ngx_load(f->runtime);
    if (ngx) nvg_ngx_device_extensions(ngx, &di.ngx_exts, &di.n_ngx_exts);
    f->di = di;
    snprintf(f->key_cache, sizeof f->key_cache, "%s", key_cache ? key_cache : "");
    f->device = nvg_device_create(&di, why, why_len);
    if (!f->device && rt_on && !rt) {   /* on by default only: a process that cannot have it (sandbox) keeps its device */
        fprintf(stderr, "NVGMetal: device with ray tracing failed (%s); made without it\n", why);
        di.flags &= ~NVG_DEV_RAY_TRACING; f->di = di;
        f->device = nvg_device_create(&di, why, why_len);
    }
    /* NGX's device extensions make the driver load its CUDA module; a sandboxed process that may not open UVM (Safari:
     * WebGL empty, K1 reinicio21) cannot have it and keeps its device without DLSS */
    const int ngx_dropped = !f->device && di.n_ngx_exts;
    char dropped[200] = "";
    if (ngx_dropped) {
        fprintf(stderr, "NVGMetal: device with NGX failed (%s); made without it\n", why);
        snprintf(dropped, sizeof dropped, "%s", why);
        di.ngx_exts = NULL; di.n_ngx_exts = 0; f->di = di;
        f->device = nvg_device_create(&di, why, why_len);
    }
    if (!f->device) { nvg_ngx_free(ngx); goto fail; }
    if (ngx && nvg_device_caps(f->device)->ngx) {
        f->ngx = ngx;
        f->ngx_gipa = (void *)gipa;
        snprintf(ngx_why, sizeof ngx_why, "not started: DLSS not used yet");
    } else if (ngx) {
        if (ngx_dropped) snprintf(ngx_why, sizeof ngx_why, "the device could not be made with NGX's extensions: %s", dropped);
        else snprintf(ngx_why, sizeof ngx_why, "the driver lacks one of NGX's device extensions");
        nvg_ngx_free(ngx);
    }
    const struct nvg_device_caps *caps = nvg_device_caps(f->device);
    if (!caps->pipeline_binary) { snprintf(why, why_len, "the driver offers no VK_KHR_pipeline_binary (S3 is the only shader path)"); goto fail; }
    if (!(f->compiler = nvg_s3_compiler_create((nvg_s3_lookup_fn)lk, (nvg_s3_getif_fn)gi))) {
        snprintf(why, why_len, "NVIDIA's compiler refused to start"); goto fail;
    }
    if (!(f->shader = nvg_shader_create(f->compiler, templates, dp_templates, 2))) { snprintf(why, why_len, "shader compiler: no memory"); goto fail; }
    /* the generation the driver names (its compute capability); a driver that does not say: the PCI id's */
    if (!nvg_shader_set_arch(f->shader, caps->cc_major, caps->cc_minor)) nvg_shader_set_card(f->shader, caps->props.deviceID);
    /* the tessellation layout (NVG_TESSELLATION=1 widens the device's graphics and heap layouts: another fingerprint, other rules and dumps,
     * pb50/pb51): the "<dir>-tess" directories; none there means no pipelines, as for any layout that was not measured */
    char cdir[1000], gdir[1000];
    if (caps->tess_layout) {
        if (compute_layout) { snprintf(cdir, sizeof cdir, "%s-tess", compute_layout); compute_layout = cdir; }
        if (graphics_layout) { snprintf(gdir, sizeof gdir, "%s-tess", graphics_layout); graphics_layout = gdir; }
    }
    if (compute_layout) {
        char rules[1024], dump[1024];
        snprintf(rules, sizeof rules, "%s/rules.txt", compute_layout);
        snprintf(dump, sizeof dump, "%s/layout.txt", compute_layout);
        int hr = access(rules, R_OK) == 0, hd = access(dump, R_OK) == 0;
        if (hr != hd) { snprintf(why, why_len, "compute layout: %s without %s", hr ? rules : dump, hr ? dump : rules); goto fail; }
        if (hr) {
            if (nvg_shader_set_compute_layout(f->shader, rules, dump)) { snprintf(why, why_len, "compute layout: %s or %s does not parse", rules, dump); goto fail; }
            f->compute_layout = 1;
        }
    }
    if (graphics_layout) {
        char rules[1024], vert[1024], frag[1024];
        snprintf(rules, sizeof rules, "%s/rules.txt", graphics_layout);
        snprintf(vert, sizeof vert, "%s/vertex.txt", graphics_layout);
        snprintf(frag, sizeof frag, "%s/fragment.txt", graphics_layout);
        int n = (access(rules, R_OK) == 0) + (access(vert, R_OK) == 0) + (access(frag, R_OK) == 0);
        if (n && n != 3) { snprintf(why, why_len, "graphics layout: %s needs rules.txt, vertex.txt and fragment.txt together", graphics_layout); goto fail; }
        if (n == 3) {
            if (nvg_shader_set_graphics_layout(f->shader, rules, vert, frag)) {
                snprintf(why, why_len, "graphics layout: %s/{rules,vertex,fragment}.txt does not parse", graphics_layout); goto fail;
            }
            f->graphics_layout = 1;
            /* the widened layout (-tess) also carries the tessellation evaluation stage's entries (model 2) */
            char tese[1024];
            snprintf(tese, sizeof tese, "%s/tese.txt", graphics_layout);
            if (access(tese, R_OK) == 0 && nvg_shader_set_tess_layout(f->shader, tese)) {
                snprintf(why, why_len, "graphics layout: %s does not parse", tese); goto fail;
            }
            /* the object layout's entries (an object function's compile, model 5267, ronda 27 otask) */
            char obj[1024];
            snprintf(obj, sizeof obj, "%s/object.txt", graphics_layout);
            if (access(obj, R_OK) == 0 && nvg_shader_set_object_layout(f->shader, obj)) {
                snprintf(why, why_len, "graphics layout: %s does not parse", obj); goto fail;
            }
        }
    }
    if (device_attach(f, why, why_len)) goto fail;
    return 0;
fail:
    nvg_frontal_close(f);
    return -1;
}

/* The driver's device creation, its CUDA module (NGX's device extensions) and NGX's init run deep on the stack. An app may
 * create its MTLDevice on a dispatch thread (512 KiB: No Man's Sky does, on com.Metal.DeviceDispatch); there the open runs
 * on a thread of its own with a 16 MiB stack, and the caller waits for it. */
#define NVG_FRONTAL_STACK (16u << 20)
struct frontal_open_args {
    const char *app, *templates, *dp_templates, *key_cache, *compute_layout, *graphics_layout;
    struct nvg_frontal *f; char *why; size_t why_len; int rc;
};
static void *frontal_open_thread(void *p)
{
    struct frontal_open_args *a = p;
    a->rc = frontal_open_here(a->app, a->templates, a->dp_templates, a->key_cache, a->compute_layout, a->graphics_layout,
                              a->f, a->why, a->why_len);
    return NULL;
}
int nvg_frontal_open(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     const char *compute_layout, const char *graphics_layout, struct nvg_frontal *f, char *why, size_t why_len)
{
#ifdef __APPLE__
    if (pthread_get_stacksize_np(pthread_self()) < NVG_FRONTAL_STACK) {
        struct frontal_open_args a = { app, templates, dp_templates, key_cache, compute_layout, graphics_layout, f, why, why_len, -1 };
        pthread_attr_t at;
        pthread_t t;
        if (!pthread_attr_init(&at)) {
            int ok = !pthread_attr_setstacksize(&at, NVG_FRONTAL_STACK) && !pthread_create(&t, &at, frontal_open_thread, &a);
            pthread_attr_destroy(&at);
            if (ok) { pthread_join(t, NULL); return a.rc; }
        }
    }
#endif
    return frontal_open_here(app, templates, dp_templates, key_cache, compute_layout, graphics_layout, f, why, why_len);
}

/* NGX's state is one per process; this also keeps its start and a device rebuild apart */
static pthread_mutex_t ngx_mu = PTHREAD_MUTEX_INITIALIZER;
static void *ngx_start_thread(void *p) { ngx_start(p); return NULL; }
int nvg_frontal_ngx_offered(const struct nvg_frontal *f) { return f && f->ngx && !f->ngx_failed; }
struct nvg_ngx *nvg_frontal_ngx(struct nvg_frontal *f)
{
    struct nvg_ngx *n = NULL;
    if (!f) return NULL;
    pthread_mutex_lock(&ngx_mu);
    if (f->ngx && !f->ngx_failed && f->device) {
        if (!nvg_ngx_started(f->ngx) && !nvg_device_lost(f->device)) {
            int run = 0;
#ifdef __APPLE__
            pthread_attr_t at;
            pthread_t t;
            if (pthread_get_stacksize_np(pthread_self()) < NVG_FRONTAL_STACK && !pthread_attr_init(&at)) {   /* runs deep */
                run = !pthread_attr_setstacksize(&at, NVG_FRONTAL_STACK) && !pthread_create(&t, &at, ngx_start_thread, f);
                pthread_attr_destroy(&at);
                if (run) pthread_join(t, NULL);
            }
#endif
            if (!run) ngx_start(f);
            if (!nvg_ngx_started(f->ngx)) f->ngx_failed = 1;   /* once: nvg_frontal_ngx_why says why */
        }
        if (nvg_ngx_started(f->ngx)) n = f->ngx;
    }
    pthread_mutex_unlock(&ngx_mu);
    return n;
}

int nvg_frontal_recover_check(struct nvg_frontal *f, char *why, size_t why_len)
{
    snprintf(why, why_len, "ok");
    if (!f || !f->device) return 0;   /* not open yet: opened as its settings say */
    if (f->ngx && nvg_ngx_started(f->ngx)) { snprintf(why, why_len, "DLSS (NGX) features live on the device"); return -1; }
    return nvg_device_rebuild_check(f->device, why, why_len);
}

static int recover_locked(struct nvg_frontal *f, char *why, size_t why_len)
{
    snprintf(why, why_len, "ok");
    if (!f || !f->device || !nvg_device_lost(f->device)) return 1;
    if (f->ngx && nvg_ngx_started(f->ngx)) { snprintf(why, why_len, "DLSS (NGX) features live on the lost device"); return -1; }
    const int r = nvg_device_rebuild(f->device, why, why_len);
    if (r) return r < 0 ? -1 : 1;
    if (nvg_s3_ctx_rebind(f->s3, nvg_device_vk(f->device), nvg_device_gdpa(f->device))) {
        snprintf(why, why_len, "the S3 pipeline context could not move to the rebuilt device");
        nvg_device_mark_lost(f->device);   /* pipelines would be made on the old VkDevice: never */
        return -1;
    }
    return 0;
}

int nvg_frontal_recover(struct nvg_frontal *f, char *why, size_t why_len)
{
    pthread_mutex_lock(&ngx_mu);
    const int r = recover_locked(f, why, why_len);
    pthread_mutex_unlock(&ngx_mu);
    return r;
}

int nvg_frontal_park(struct nvg_frontal *f)
{
    if (!f || !f->device || (f->ngx && nvg_ngx_started(f->ngx))) return -1;   /* NGX only loaded: it starts on the reopened device */
    if (f->s3) { nvg_s3_ctx_destroy(f->s3); f->s3 = NULL; }
    nvg_device_destroy(f->device);
    f->device = NULL;
    return 0;
}
static int device_open_here(struct nvg_frontal *f, char *why, size_t why_len)
{
    if (!(f->device = nvg_device_create(&f->di, why, why_len))) return -1;
    if (device_attach(f, why, why_len)) {
        if (f->s3) { nvg_s3_ctx_destroy(f->s3); f->s3 = NULL; }
        nvg_device_destroy(f->device);
        f->device = NULL;
        return -1;
    }
    return 0;
}
struct device_open_args { struct nvg_frontal *f; char *why; size_t why_len; int rc; };
static void *device_open_thread(void *p)
{
    struct device_open_args *a = p;
    a->rc = device_open_here(a->f, a->why, a->why_len);
    return NULL;
}
int nvg_frontal_device_open(struct nvg_frontal *f, char *why, size_t why_len)
{
    snprintf(why, why_len, "ok");
    if (!f || !f->runtime) { snprintf(why, why_len, "no runtime"); return -1; }
    if (f->device) return 0;
#ifdef __APPLE__
    if (pthread_get_stacksize_np(pthread_self()) < NVG_FRONTAL_STACK) {   /* the driver's device creation runs deep */
        struct device_open_args a = { f, why, why_len, -1 };
        pthread_attr_t at;
        pthread_t t;
        if (!pthread_attr_init(&at)) {
            int ok = !pthread_attr_setstacksize(&at, NVG_FRONTAL_STACK) && !pthread_create(&t, &at, device_open_thread, &a);
            pthread_attr_destroy(&at);
            if (ok) { pthread_join(t, NULL); return a.rc; }
        }
    }
#endif
    return device_open_here(f, why, why_len);
}

void nvg_frontal_close(struct nvg_frontal *f)
{
    if (f->s3) nvg_s3_ctx_destroy(f->s3);
    if (f->shader) nvg_shader_destroy(f->shader);
    if (f->compiler) nvg_s3_compiler_destroy(f->compiler);
    if (f->ngx) nvg_ngx_free(f->ngx);   /* NGX's own state goes with the process: Shutdown would need every feature gone */
    if (f->device) nvg_device_destroy(f->device);
    if (f->runtime) nvg_frontal_runtime_close(f->runtime);
    memset(f, 0, sizeof *f);
}

/* replaced by the Sync package's definition (metal/core) when it is linked */
__attribute__((weak)) int nvg_sync_device_init(struct nvg_device *d, char *why, size_t why_len)
{
    (void)d; (void)why; (void)why_len;
    return 0;
}
