/* SPDX-License-Identifier: Apache-2.0
 *
 * NVGGL E4b-1 (macOS): NVIDIA's own GL behind an ordinary CGL context, from inside the renderer bundle GLEngine loaded.
 *
 * E4b-0's log of the 24H241 GLEngine showed that the GLD interface sits below the GL API: gldPopulateContextDispatch
 * fills 25 renderer slots, while the 975-member GL table is the CGL context's own (struct _CGLContextObject.disp,
 * public in CGLContext.h). So, as E3a did from a test program, the takeover replaces that table's slots with gl/gld's
 * generated thunks resolved through nvg_egl_resolve (NVIDIA's GL), after GLEngine attached the drawable or updated
 * the dispatch (gldAttachDrawable / gldUpdateDispatch: the CGL context is current then).
 *
 * Only for processes named in NVGGL_APPS (one "<process name> [present]" per line; root-owned, written by
 * nvggl_install.sh apps). Everything else keeps Apple's GL untouched, through the E4b-0 forwarders.
 * Guard: a table is taken only while every slot it holds points into GLEngine (or is already ours) - the layout of a
 * newer GLEngine that does not match is left alone and logged.
 *
 * NVIDIA's context draws into an EGL pbuffer of the drawable's size, so the app's framebuffer 0 is NVIDIA's (no
 * framebuffer remapping). "present": at each gldFlushContext the pbuffer is read back and blitted into Apple's
 * drawable through the table Apple had (a CPU copy; the IOSurface zero-copy path of E2/E4a comes after).
 * One NVIDIA context per CGL context, current on the thread that made the CGL context current (single-threaded GL use).
 */
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLContext.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvg_egl.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"
/* every thunk first checks that NVIDIA's current context on this thread is the calling CGL context's */
static __thread GLIContext t_rend;
static void nv_switch(GLIContext r);
#define NVGGL_THUNK_ENTER(ctx) do { if (__builtin_expect((ctx) != t_rend, 0)) nv_switch(ctx); } while (0)
#include "nvggl_dispatch.inc"
#include "nvggl_int.h"

#define NVGGL_APPS "/Library/GPUBundles/Library/GPUBundles/NVGGL.apps"
#define NVGGL_MAX_CTX 8
#define SLOTS (sizeof(GLIFunctionDispatch) / sizeof(void *))

struct nv_ctx {
    CGLContextObj cgl;
    GLIContext rend;
    EGLContext ctx;
    EGLSurface pb;
    int w, h, presents, cfg, failed;
    GLIFunctionDispatch apple, ours;   /* Apple's table (kept current) and what we put in */
    unsigned char mine[SLOTS];         /* slots that are NVIDIA's */
    GLuint tex, fbo;                   /* Apple-side copy target */
    unsigned char *px;
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int t_busy;            /* Apple's GL called from here can come back through the GLD hooks */
static int g_state;                    /* 0 untried, 1 on, -1 off for this process */
static int g_present;
static nvg_egl *g_e;
static EGLDisplay g_dpy;
static EGLConfig g_cfg[2];             /* [0] RGBA8 + depth 24 + stencil 8, [1] RGBA8 only (E1's validated config) */
static int g_ncfg;
static EGLint (*p_get_error)(void);
static struct nv_ctx g_ctx[NVGGL_MAX_CTX];
static EGLSurface (*p_create_pb)(EGLDisplay, EGLConfig, const EGLint *);
static EGLContext (*p_create_ctx)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
static EGLBoolean (*p_destroy_surface)(EGLDisplay, EGLSurface);
static void (*nv_read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static void (*nv_bind_fb)(GLenum, GLuint);
static void (*nv_get_integerv)(GLenum, GLint *);
static void (*nv_finish)(void);

/* is this process in NVGGL_APPS? sets g_present */
static int opted_in(void)
{
    FILE *f = fopen(NVGGL_APPS, "r");
    if (!f)
        return 0;
    const char *me = getprogname();
    char line[256];
    int in = 0;
    while (!in && fgets(line, sizeof line, f)) {
        char name[200] = "", opt[32] = "";
        if (sscanf(line, "%199s %31s", name, opt) >= 1 && name[0] != '#' && !strcmp(name, me)) {
            in = 1;
            g_present = !strcmp(opt, "present");
        }
    }
    fclose(f);
    return in;
}

static int nv_open(void)
{
    char why[256];
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0,
                                 "nvggl" };
    nvg_runtime *rt = NULL;
    nvg_egl_entry ee = { { NVG_STRUCT_EGL_ENTRY, sizeof ee }, 0 };
    if (nvg_runtime_open(&oi, &rt) != NVG_OK || nvg_runtime_egl(rt, &ee) != NVG_OK ||
        nvg_egl_open((nvg_egl_main_fn) ee.egl_main, &g_e, why, sizeof why)) {
        nvggl_log("NVGGL NVIDIA FAIL open: %s", rt ? nvg_runtime_error(rt) : nvg_runtime_error(NULL));
        return 0;
    }
    EGLBoolean (*qdev)(EGLint, EGLDeviceEXT *, EGLint *) = nvg_egl_proc(g_e, "eglQueryDevicesEXT");
    EGLBoolean (*init)(EGLDisplay, EGLint *, EGLint *) = nvg_egl_proc(g_e, "eglInitialize");
    EGLBoolean (*choose)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *) = nvg_egl_proc(g_e, "eglChooseConfig");
    p_create_pb = nvg_egl_proc(g_e, "eglCreatePbufferSurface");
    p_create_ctx = nvg_egl_proc(g_e, "eglCreateContext");
    p_destroy_surface = nvg_egl_proc(g_e, "eglDestroySurface");
    p_get_error = nvg_egl_proc(g_e, "eglGetError");
    nv_read_pixels = (void *) nvg_egl_resolve("glReadPixels");
    nv_bind_fb = (void *) nvg_egl_resolve("glBindFramebuffer");
    nv_get_integerv = (void *) nvg_egl_resolve("glGetIntegerv");
    nv_finish = (void *) nvg_egl_resolve("glFinish");
    EGLDeviceEXT dev;
    EGLint nd = 0, ma, mi, nc = 0;
    /* pbuffer + OpenGL, RGBA8 with depth 24 / stencil 8, and without */
    const EGLint ca[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3025, 24, 0x3026, 8, 0x3038 };
    const EGLint cb[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    EGLint nc2 = 0;
    if (!qdev || !init || !choose || !p_create_pb || !p_create_ctx || !p_destroy_surface || !p_get_error || !nv_read_pixels ||
        !nv_bind_fb || !nv_get_integerv || !nv_finish || !qdev(1, &dev, &nd) || !nd ||
        !(g_dpy = nvg_egl_imports(g_e)->getPlatformDisplay(0x313F, dev, NULL)) || !init(g_dpy, &ma, &mi) ||
        !nvg_egl_bind_api(g_e, 0x30A2) || !choose(g_dpy, ca, &g_cfg[0], 1, &nc) || !choose(g_dpy, cb, &g_cfg[1], 1, &nc2) ||
        nc + nc2 == 0) {
        nvggl_log("NVGGL NVIDIA FAIL egl setup (error 0x%x)", (unsigned) nvg_egl_host_error());
        return 0;
    }
    if (!nc)
        g_cfg[0] = g_cfg[1];
    if (!nc2)
        g_cfg[1] = g_cfg[0];
    g_ncfg = 2;
    nvggl_log("NVGGL NVIDIA on for %s (EGL %d.%d, configs depth %d plain %d)%s", getprogname(), (int) ma, (int) mi, (int) nc,
              (int) nc2, g_present ? ", present" : "");
    return 1;
}

/* every slot of a table GLEngine filled points into GLEngine (or is one of ours) */
static int guard(const GLIFunctionDispatch *d, const struct nv_ctx *c, char *why, size_t n)
{
    void *const *s = (void *const *) d;
    unsigned engine = 0, ours = 0, null = 0, other = 0;
    const char *first = NULL;
    for (size_t i = 0; i < SLOTS; i++) {
        Dl_info di;
        if (!s[i])
            null++;
        else if (c && c->mine[i] && s[i] == ((void *const *) &c->ours)[i])
            ours++;
        else if (dladdr(s[i], &di) && di.dli_fname && strstr(di.dli_fname, "/GLEngine"))
            engine++;
        else {
            other++;
            if (!first && dladdr(s[i], &di) && di.dli_fname)
                first = di.dli_fname;
        }
    }
    snprintf(why, n, "%zu slots: %u GLEngine, %u ours, %u null, %u elsewhere%s%s", SLOTS, engine, ours, null, other,
             first ? " e.g. " : "", first ? first : "");
    return other == 0 && engine + ours > SLOTS / 2;
}

static struct nv_ctx *find(CGLContextObj cgl)
{
    for (int i = 0; i < NVGGL_MAX_CTX; i++)
        if (g_ctx[i].cgl == cgl)
            return &g_ctx[i];
    return NULL;
}

/* (re)size the pbuffer to Apple's current viewport (the drawable's size at attach). First try: depth/stencil config,
 * GL 4.1 core; then E1's validated combination (no depth, 3.3 core). Logs each refusal with the vendor's EGL error. */
static int size_pbuffer(struct nv_ctx *c, int w, int h)
{
    if (c->pb && c->w == w && c->h == h)
        return 1;
    static const EGLint v41[] = { 0x3098, 4, 0x30FB, 1, 0x30FD, 1, 0x3038 }, v33[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 };
    const EGLint sa[] = { 0x3057, w, 0x3056, h, 0x3038 };
    for (int k = c->ctx ? c->cfg : 0; k < g_ncfg; k++) {
        EGLSurface pb = p_create_pb(g_dpy, g_cfg[k], sa);
        if (!pb) {
            nvggl_log("NVGGL NVIDIA pbuffer %dx%d config %d refused: egl 0x%x", w, h, k, (unsigned) p_get_error());
            continue;
        }
        int fresh = !c->ctx;
        if (fresh) {
            c->ctx = p_create_ctx(g_dpy, g_cfg[k], NULL, k ? v33 : v41);
            if (!c->ctx) {
                nvggl_log("NVGGL NVIDIA context %s config %d refused: egl 0x%x", k ? "3.3" : "4.1", k, (unsigned) p_get_error());
                p_destroy_surface(g_dpy, pb);
                continue;
            }
            c->cfg = k;
        }
        if (!nvg_egl_make_current(g_e, g_dpy, pb, pb, c->ctx)) {
            nvggl_log("NVGGL NVIDIA make current %dx%d config %d (%s) refused: egl 0x%x", w, h, k, k ? "3.3" : "4.1",
                      (unsigned) p_get_error());
            p_destroy_surface(g_dpy, pb);
            if (fresh) {   /* the next config gets a context of its own */
                EGLBoolean (*dc)(EGLDisplay, EGLContext) = nvg_egl_proc(g_e, "eglDestroyContext");
                if (dc)
                    dc(g_dpy, c->ctx);
                c->ctx = NULL;
                continue;
            }
            return 0;
        }
        nvggl_log("NVGGL NVIDIA current %dx%d config %d (%s)", w, h, k, k ? "3.3 core, no depth" : "4.1 core, depth 24 stencil 8");
        if (c->pb)
            p_destroy_surface(g_dpy, c->pb);
        c->pb = pb, c->w = w, c->h = h;
        free(c->px);
        c->px = malloc((size_t) w * h * 4);
        return c->px != NULL;
    }
    return 0;
}

void nvggl_nv_after_update(const char *why_called)
{
    if (t_busy)
        return;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    if (!g_state)
        g_state = opted_in() && nv_open() ? 1 : -1;
    CGLContextObj cgl = g_state > 0 ? CGLGetCurrentContext() : NULL;
    if (!cgl)
        goto out;
    struct nv_ctx *c = find(cgl);
    char why[300];
    if (!c) {
        if (!guard(&cgl->disp, NULL, why, sizeof why)) {
            nvggl_log("NVGGL NVIDIA REFUSED %s: dispatch layout (%s)", why_called, why);
            goto out;
        }
        c = find(NULL);
        if (!c) {
            nvggl_log("NVGGL NVIDIA REFUSED: more than %d contexts", NVGGL_MAX_CTX);
            goto out;
        }
        memset(c, 0, sizeof *c);
        GLint vp[4] = { 0, 0, 0, 0 };
        cgl->disp.get_integerv(cgl->rend, GL_VIEWPORT, vp);
        if (vp[2] <= 0 || vp[3] <= 0)
            vp[2] = vp[3] = 64;
        if (!size_pbuffer(c, vp[2], vp[3])) {
            nvggl_log("NVGGL NVIDIA FAIL context/pbuffer %dx%d: context %p stays Apple's", vp[2], vp[3], (void *) cgl);
            c->cgl = cgl, c->failed = 1;   /* not tried again */
            goto out;
        }
        c->cgl = cgl;
        c->rend = cgl->rend;
        t_rend = cgl->rend;
        c->apple = cgl->disp;
        unsigned char served[NVGGL_MEMBERS];
        int n = nvggl_fill_dispatch(&cgl->disp, nvg_egl_resolve, served);
        c->ours = cgl->disp;
        for (size_t i = 0; i < SLOTS; i++)
            c->mine[i] = ((void **) &c->ours)[i] != ((void **) &c->apple)[i];
        const char *ren = (const char *) glGetString(GL_RENDERER), *ver = (const char *) glGetString(GL_VERSION);
        nvggl_log("NVGGL NVIDIA took context %p at %s on thread %u: %d of %d GL entries, %dx%d, renderer \"%s\" version \"%s\" (%s)",
                  (void *) cgl, why_called, (unsigned) pthread_mach_thread_np(pthread_self()), n, NVGGL_MEMBERS, c->w, c->h,
                  ren ? ren : "", ver ? ver : "", why);
        goto out;
    }
    if (c->failed)
        goto out;
    /* known context: GLEngine may have rewritten slots; Apple's new values are kept, ours put back */
    void **cur = (void **) &cgl->disp, **ap = (void **) &c->apple, **ou = (void **) &c->ours;
    unsigned redone = 0;
    for (size_t i = 0; i < SLOTS; i++) {
        if (cur[i] == (c->mine[i] ? ou[i] : ap[i]))
            continue;
        ap[i] = cur[i];
        if (c->mine[i]) {
            cur[i] = ou[i];
            redone++;
        }
    }
    /* GLEngine sets the viewport itself when a drawable is first attached: that is the drawable's size */
    GLint vp[4] = { 0, 0, 0, 0 };
    c->apple.get_integerv(cgl->rend, GL_VIEWPORT, vp);
    if (vp[2] > 0 && vp[3] > 0 && (vp[2] != c->w || vp[3] != c->h)) {
        int ow = c->w, oh = c->h;
        if (size_pbuffer(c, vp[2], vp[3]))
            nvggl_log("NVGGL NVIDIA %p drawable %dx%d -> %dx%d at %s", (void *) cgl, ow, oh, c->w, c->h, why_called);
        else
            nvggl_log("NVGGL NVIDIA FAIL resize %p to %dx%d", (void *) cgl, vp[2], vp[3]);
    } else if (!nvg_egl_make_current(g_e, g_dpy, c->pb, c->pb, c->ctx))
        nvggl_log("NVGGL NVIDIA FAIL make current %p (egl 0x%x)", (void *) cgl, (unsigned) p_get_error());
    t_rend = cgl->rend;
    if (redone)
        nvggl_log("NVGGL NVIDIA %s: %u slots rewritten by GLEngine, ours again", why_called, redone);
out:
    pthread_mutex_unlock(&g_lock);
    t_busy = 0;
}

/* before Apple's flush: NVIDIA's frame into Apple's drawable (CPU copy, then Apple's blit) */
void nvggl_nv_flush(void)
{
    if (g_state <= 0 || !g_present || t_busy)
        return;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    CGLContextObj cgl = CGLGetCurrentContext();
    struct nv_ctx *c = cgl ? find(cgl) : NULL;
    if (!c || c->failed)
        goto out;
    GLIContext r = cgl->rend;
    GLIFunctionDispatch *a = &c->apple;
    if (!nvg_egl_make_current(g_e, g_dpy, c->pb, c->pb, c->ctx))   /* this CGL context's NVIDIA context, this thread */
        goto out;
    t_rend = r;
    GLint fb = 0;
    nv_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &fb);
    nv_bind_fb(GL_READ_FRAMEBUFFER, 0);
    nv_read_pixels(0, 0, c->w, c->h, GL_RGBA, GL_UNSIGNED_BYTE, c->px);
    nv_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) fb);
    if (!c->tex) {
        a->gen_textures(r, 1, &c->tex);
        a->bind_texture(r, GL_TEXTURE_2D, c->tex);
        a->tex_image2D(r, GL_TEXTURE_2D, 0, GL_RGBA8, c->w, c->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        a->tex_parameteri(r, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        a->tex_parameteri(r, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        a->gen_framebuffers_EXT(r, 1, &c->fbo);
        a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, c->fbo);
        a->framebuffer_texture2D_EXT(r, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->tex, 0);
        GLenum st = a->check_framebuffer_status_EXT(r, GL_FRAMEBUFFER);
        GLint dfb = -1;
        a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, 0);
        GLenum s0 = a->check_framebuffer_status_EXT(r, GL_FRAMEBUFFER);
        a->get_integerv(r, GL_DRAW_FRAMEBUFFER_BINDING, &dfb);
        nvggl_log("NVGGL NVIDIA present target %dx%d: copy fbo status 0x%x, default fbo status 0x%x (binding %d), apple error 0x%x",
                  c->w, c->h, st, s0, dfb, a->get_error(r));
    }
    a->bind_texture(r, GL_TEXTURE_2D, c->tex);
    a->tex_sub_image2D(r, GL_TEXTURE_2D, 0, 0, 0, c->w, c->h, GL_RGBA, GL_UNSIGNED_BYTE, c->px);
    a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, c->fbo);
    a->bind_framebuffer_EXT(r, GL_DRAW_FRAMEBUFFER, 0);
    a->blit_framebuffer_EXT(r, 0, 0, c->w, c->h, 0, 0, c->w, c->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    GLenum ae = a->get_error(r);
    if (c->presents++ < 3 || ae) {
        const unsigned char *m = c->px + 4 * ((size_t)(c->h / 2) * c->w + c->w / 2);
        nvggl_log("NVGGL NVIDIA present #%d %dx%d on thread %u centre %u,%u,%u,%u apple error 0x%x", c->presents, c->w, c->h,
                  (unsigned) pthread_mach_thread_np(pthread_self()), m[0], m[1], m[2], m[3], ae);
    }
out:
    pthread_mutex_unlock(&g_lock);
    t_busy = 0;
}

/* a thunk called with another CGL context than the one whose NVIDIA context is current on this thread */
static void nv_switch(GLIContext r)
{
    static int logged;
    t_rend = r;
    pthread_mutex_lock(&g_lock);
    struct nv_ctx *c = NULL;
    for (int i = 0; i < NVGGL_MAX_CTX && !c; i++)
        if (g_ctx[i].cgl && g_ctx[i].rend == r && !g_ctx[i].failed)
            c = &g_ctx[i];
    int ok = c && nvg_egl_make_current(g_e, g_dpy, c->pb, c->pb, c->ctx);
    if (logged++ < 8)
        nvggl_log("NVGGL NVIDIA switch to %p (CGL %p) on thread %u: %s", (void *) r, c ? (void *) c->cgl : NULL,
                  (unsigned) pthread_mach_thread_np(pthread_self()), ok ? "current" : c ? "make current failed" : "not ours");
    pthread_mutex_unlock(&g_lock);
}
