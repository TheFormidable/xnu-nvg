/* SPDX-License-Identifier: Apache-2.0
 *
 * NVGGL E4b-1 (macOS): NVIDIA's own GL behind an ordinary CGL context. Built as libnvggl_nv.dylib; the NVGGL renderer
 * bundle (nvggl.c) dlopens it only in the processes NVGGL.apps names (root-owned: "<process> [present] [dylib path]").
 *
 * E4b-0's log of the 24H241 GLEngine showed that the GLD interface sits below the GL API: the 975-member GL table is the
 * CGL context's own (struct _CGLContextObject.disp, public in CGLContext.h). As E3a did from a test program, the takeover
 * replaces that table's slots with gl/gld's generated thunks resolved through nvg_egl_resolve (NVIDIA's GL), after
 * Apple's gldAttachDrawable / gldUpdateDispatch. Guard: a table is taken only while every slot points into GLEngine.
 *
 * Framebuffer 0: NVIDIA draws into an FBO of the drawable's size (RGBA8, plus depth 24 / stencil 8 when NVIDIA can
 * allocate it). Binding framebuffer 0, GL_BACK/GL_FRONT draw and read buffers and the binding queries are mapped to it
 * (on K1 the EGL pbuffer's own default framebuffer read back zeros; the pbuffer only makes the context current).
 * Drawable size: CGLGetSurface + CGSGetSurfaceBounds (looked up, never required) scaled by what GLEngine set as the
 * viewport at attach; else that viewport. Every thunk first makes current the NVIDIA context of the thread's current
 * CGL context (NVGGL_THUNK_ENTER), as libGL itself dispatches through CGLGetCurrentContext.
 * "present": when the app swaps (the table's swap_APPLE slot, see w_swap) NVIDIA's frame goes into Apple's back
 * buffer through an IOSurface (E4c; a CPU copy when that is refused) and Apple's blit.
 */
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLContext.h>
#include <OpenGL/gl3.h>
#include <OpenGL/CGLIOSurface.h>
#include <IOSurface/IOSurface.h>
#include <mach/mach_time.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvg_egl.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"

static __thread CGLContextObj t_cgl;   /* the CGL context whose NVIDIA context is current on this thread */
static void nv_switch(CGLContextObj cgl);
static void w_swap(GLIContext ctx);
#define NVGGL_THUNK_ENTER(ctx)                                                                                         \
    do {                                                                                                               \
        CGLContextObj cc_ = CGLGetCurrentContext();                                                                    \
        if (__builtin_expect(cc_ != t_cgl, 0))                                                                         \
            nv_switch(cc_);                                                                                            \
    } while (0)
#include "nvggl_dispatch.inc"

#define EXPORT __attribute__((visibility("default")))
#define NVGGL_MAX_CTX 8
#define SLOTS (sizeof(GLIFunctionDispatch) / sizeof(void *))

struct nv_ctx {
    CGLContextObj cgl;
    EGLContext ctx;
    EGLSurface pb;
    int w, h, aw, ah, presents, cfg, failed, depth, draw_default, read_default;
    double scale;                       /* drawable pixels per CGS surface unit, 0 until known */
    GLuint fbo, rb_color, rb_depth;     /* NVIDIA side: framebuffer 0 */
    GLIFunctionDispatch apple, ours;    /* Apple's table (kept current) and what we put in */
    unsigned char mine[SLOTS];          /* slots that are NVIDIA's */
    GLuint tex, afbo;                   /* Apple side: copy target */
    unsigned char *px;
    /* zero-copy present (E4c): an IOSurface whose video memory NVIDIA writes through a pack buffer (GPU copy, as in
     * E2/E4a), that Apple's GL reads as a rectangle texture; zc 1 on, -1 off (CPU copy), 0 not tried for this size */
    IOSurfaceRef surf;
    uint32_t block;
    GLuint pbo, mem, rtex, rfbo;
    int zc, zw, zh;
    size_t zrow;
    uint64_t t_sum, t_n;
};

static void (*g_log)(const char *fmt, ...);
#define LOG(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int t_busy;             /* Apple's GL called from here can come back through the GLD hooks */
static __thread struct nv_ctx *t_cur;
static int g_state;                     /* 0 untried, 1 on, -1 off for this process */
static int g_present, g_hooks;
static nvg_egl *g_e;
static nvg_surface_entry g_se = { { NVG_STRUCT_SURFACE_ENTRY, sizeof g_se }, 0, 0, 0, 0, 0 };
static int g_have_se;
static void (*gl_create_mem)(GLsizei, GLuint *);
static void (*gl_delete_mem)(GLsizei, const GLuint *);
static void (*gl_import_fd)(GLuint, uint64_t, GLenum, GLint);
static void (*gl_gen_buffers)(GLsizei, GLuint *);
static void (*gl_delete_buffers)(GLsizei, const GLuint *);
static void (*gl_bind_buffer)(GLenum, GLuint);
static void (*gl_buffer_storage_mem)(GLenum, ptrdiff_t, GLuint, uint64_t);
static void (*gl_pixel_storei)(GLenum, GLint);
static void (*gl_finish)(void);
static EGLDisplay g_dpy;
static EGLConfig g_cfg[2];              /* [0] RGBA8 + depth 24 + stencil 8, [1] RGBA8 only (E1's validated config) */
static struct nv_ctx g_ctx[NVGGL_MAX_CTX];
static EGLSurface (*p_create_pb)(EGLDisplay, EGLConfig, const EGLint *);
static EGLContext (*p_create_ctx)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
static EGLBoolean (*p_destroy_surface)(EGLDisplay, EGLSurface);
static EGLBoolean (*p_destroy_ctx)(EGLDisplay, EGLContext);
static EGLint (*p_get_error)(void);
/* NVIDIA's GL, called directly (not through a CGL table) */
static void (*gl_read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static void (*gl_bind_fb)(GLenum, GLuint);
static void (*gl_get_integerv)(GLenum, GLint *);
static void (*gl_draw_buffer)(GLenum);
static void (*gl_read_buffer)(GLenum);
static void (*gl_draw_buffers)(GLsizei, const GLenum *);
static void (*gl_gen_fb)(GLsizei, GLuint *);
static void (*gl_gen_rb)(GLsizei, GLuint *);
static void (*gl_bind_rb)(GLenum, GLuint);
static void (*gl_rb_storage)(GLenum, GLenum, GLsizei, GLsizei);
static void (*gl_fb_rb)(GLenum, GLenum, GLenum, GLuint);
static GLenum (*gl_check_fb)(GLenum);
static GLenum (*gl_get_error)(void);
static void (*gl_viewport)(GLint, GLint, GLsizei, GLsizei);
static void (*gl_scissor)(GLint, GLint, GLsizei, GLsizei);
/* drawable size: private, long-stable CGL / CoreGraphics entry points; looked up, never required */
typedef struct { double x, y, w, h; } nv_rect;
static CGLError (*p_cgl_get_surface)(CGLContextObj, int *, int *, int *);
static int (*p_cgs_surface_bounds)(int, int, int, nv_rect *);

#define NVP(var, name)                                                                                                 \
    if (!(*(void **) &(var) = (void *) nvg_egl_resolve(name))) {                                                       \
        LOG("NVGGL NVIDIA FAIL no %s", name);                                                                          \
        return 0;                                                                                                      \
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
        LOG("NVGGL NVIDIA FAIL open: %s", rt ? nvg_runtime_error(rt) : nvg_runtime_error(NULL));
        return 0;
    }
    EGLBoolean (*qdev)(EGLint, EGLDeviceEXT *, EGLint *) = nvg_egl_proc(g_e, "eglQueryDevicesEXT");
    EGLBoolean (*init)(EGLDisplay, EGLint *, EGLint *) = nvg_egl_proc(g_e, "eglInitialize");
    EGLBoolean (*choose)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *) = nvg_egl_proc(g_e, "eglChooseConfig");
    p_create_pb = nvg_egl_proc(g_e, "eglCreatePbufferSurface");
    p_create_ctx = nvg_egl_proc(g_e, "eglCreateContext");
    p_destroy_surface = nvg_egl_proc(g_e, "eglDestroySurface");
    p_destroy_ctx = nvg_egl_proc(g_e, "eglDestroyContext");
    p_get_error = nvg_egl_proc(g_e, "eglGetError");
    NVP(gl_read_pixels, "glReadPixels") NVP(gl_bind_fb, "glBindFramebuffer") NVP(gl_get_integerv, "glGetIntegerv")
    NVP(gl_draw_buffer, "glDrawBuffer") NVP(gl_read_buffer, "glReadBuffer") NVP(gl_draw_buffers, "glDrawBuffers")
    NVP(gl_gen_fb, "glGenFramebuffers") NVP(gl_gen_rb, "glGenRenderbuffers") NVP(gl_bind_rb, "glBindRenderbuffer")
    NVP(gl_rb_storage, "glRenderbufferStorage") NVP(gl_fb_rb, "glFramebufferRenderbuffer")
    NVP(gl_check_fb, "glCheckFramebufferStatus") NVP(gl_get_error, "glGetError") NVP(gl_viewport, "glViewport")
    NVP(gl_scissor, "glScissor")
    *(void **) &gl_create_mem = (void *) nvg_egl_resolve("glCreateMemoryObjectsEXT");
    *(void **) &gl_delete_mem = (void *) nvg_egl_resolve("glDeleteMemoryObjectsEXT");
    *(void **) &gl_import_fd = (void *) nvg_egl_resolve("glImportMemoryFdEXT");
    *(void **) &gl_gen_buffers = (void *) nvg_egl_resolve("glGenBuffers");
    *(void **) &gl_delete_buffers = (void *) nvg_egl_resolve("glDeleteBuffers");
    *(void **) &gl_bind_buffer = (void *) nvg_egl_resolve("glBindBuffer");
    *(void **) &gl_buffer_storage_mem = (void *) nvg_egl_resolve("glBufferStorageMemEXT");
    *(void **) &gl_pixel_storei = (void *) nvg_egl_resolve("glPixelStorei");
    *(void **) &gl_finish = (void *) nvg_egl_resolve("glFinish");
    g_have_se = nvg_runtime_surface(rt, &g_se) == NVG_OK && g_se.vram_fd && g_se.refresh && g_se.dirty && gl_create_mem &&
                gl_delete_mem && gl_import_fd && gl_gen_buffers && gl_delete_buffers && gl_bind_buffer &&
                gl_buffer_storage_mem && gl_pixel_storei && gl_finish;
    *(void **) &p_cgl_get_surface = dlsym(RTLD_DEFAULT, "CGLGetSurface");
    *(void **) &p_cgs_surface_bounds = dlsym(RTLD_DEFAULT, "CGSGetSurfaceBounds");
    EGLDeviceEXT dev;
    EGLint nd = 0, ma, mi, nc = 0, nc2 = 0;
    const EGLint ca[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3025, 24, 0x3026, 8, 0x3038 };
    const EGLint cb[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    if (!qdev || !init || !choose || !p_create_pb || !p_create_ctx || !p_destroy_surface || !p_destroy_ctx ||
        !p_get_error || !qdev(1, &dev, &nd) || !nd ||
        !(g_dpy = nvg_egl_imports(g_e)->getPlatformDisplay(0x313F, dev, NULL)) || !init(g_dpy, &ma, &mi) ||
        !nvg_egl_bind_api(g_e, 0x30A2) || !choose(g_dpy, ca, &g_cfg[0], 1, &nc) || !choose(g_dpy, cb, &g_cfg[1], 1, &nc2) ||
        nc + nc2 == 0) {
        LOG("NVGGL NVIDIA FAIL egl setup (error 0x%x)", (unsigned) nvg_egl_host_error());
        return 0;
    }
    if (!nc)
        g_cfg[0] = g_cfg[1];
    if (!nc2)
        g_cfg[1] = g_cfg[0];
    LOG("NVGGL NVIDIA on for %s (EGL %d.%d; drawable size from %s)%s%s", getprogname(), (int) ma, (int) mi,
        p_cgl_get_surface && p_cgs_surface_bounds ? "the CGS surface" : "GLEngine's viewport", g_present ? ", present" : "",
        g_present ? (g_have_se ? " through an IOSurface" : " by CPU copy (no surface entry)") : "");
    return 1;
}

/* every slot of a table GLEngine filled points into GLEngine */
static int guard(const GLIFunctionDispatch *d, char *why, size_t n)
{
    void *const *s = (void *const *) d;
    unsigned engine = 0, null = 0, other = 0;
    const char *first = NULL;
    for (size_t i = 0; i < SLOTS; i++) {
        Dl_info di;
        if (!s[i])
            null++;
        else if (dladdr(s[i], &di) && di.dli_fname && strstr(di.dli_fname, "/GLEngine"))
            engine++;
        else {
            other++;
            if (!first && dladdr(s[i], &di) && di.dli_fname)
                first = di.dli_fname;
        }
    }
    snprintf(why, n, "%zu slots: %u GLEngine, %u null, %u elsewhere%s%s", SLOTS, engine, null, other, first ? " e.g. " : "",
             first ? first : "");
    return other == 0 && engine > SLOTS / 2;
}

static struct nv_ctx *find(CGLContextObj cgl)
{
    for (int i = 0; i < NVGGL_MAX_CTX; i++)
        if (g_ctx[i].cgl == cgl)
            return &g_ctx[i];
    return NULL;
}

static int current(struct nv_ctx *c)
{
    if (!nvg_egl_make_current(g_e, g_dpy, c->pb, c->pb, c->ctx))
        return 0;
    t_cgl = c->cgl, t_cur = c;
    return 1;
}

/* the drawable's size in pixels; 0 x 0 if unknown */
static void drawable_size(struct nv_ctx *c, int *w, int *h, char *from, size_t n)
{
    int cid = 0, wid = 0, sid = 0, have = 0;
    nv_rect r = { 0, 0, 0, 0 };
    if (p_cgl_get_surface && p_cgs_surface_bounds && !p_cgl_get_surface(c->cgl, &cid, &wid, &sid) && sid &&
        !p_cgs_surface_bounds(cid, wid, sid, &r) && r.w >= 1 && r.h >= 1)
        have = 1;
    if (have && c->scale > 0) {
        *w = (int) (r.w * c->scale + 0.5), *h = (int) (r.h * c->scale + 0.5);
        snprintf(from, n, "CGS %gx%g x %g", r.w, r.h, c->scale);
        return;
    }
    GLint vp[4] = { 0, 0, 0, 0 };   /* Apple's own state: GLEngine sets it to the drawable at the first attach */
    c->apple.get_integerv(c->cgl->rend, GL_VIEWPORT, vp);
    if (vp[2] > 0 && vp[3] > 0) {
        *w = vp[2], *h = vp[3];
        if (have)
            c->scale = (double) vp[2] / r.w;
        snprintf(from, n, "viewport%s", have ? " (CGS scale set)" : "");
        return;
    }
    *w = have ? (int) r.w : 0, *h = have ? (int) r.h : 0;
    snprintf(from, n, "%s", have ? "CGS, scale 1 assumed" : "unknown");
}

/* NVIDIA context + a small pbuffer only to make it current (depth and stencil live in our FBO): GL 4.1 core, else 3.3
 * core (E1's). Config 1 is E1's RGBA8; a depth/stencil config with 4.1 was refused at make current (EGL_BAD_ALLOC). */
/* The profile follows the app's: a core 3.2+ pixel format gets NVIDIA's 4.1 core (else 3.3 core); a legacy one
 * (NSOpenGLView's default, Apple's "2.1 ..." context: Chess) gets NVIDIA's compatibility profile, where its fixed
 * function calls are valid (in core they raised 0x500/0x502 and Chess drew nothing). */
static int make_context(struct nv_ctx *c, int legacy)
{
    static const EGLint v41[] = { 0x3098, 4, 0x30FB, 1, 0x30FD, 1, 0x3038 }, v33[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 };
    static const EGLint vcompat[] = { 0x30FD, 2, 0x3038 };   /* PROFILE_MASK = COMPATIBILITY, highest version */
    static const EGLint sa[] = { 0x3057, 16, 0x3056, 16, 0x3038 };
    const EGLint *const tries[2] = { legacy ? vcompat : v41, legacy ? NULL : v33 };
    for (int k = 0; k < 2 && tries[k]; k++) {
        EGLSurface pb = p_create_pb(g_dpy, g_cfg[1], sa);
        EGLContext x = pb ? p_create_ctx(g_dpy, g_cfg[1], NULL, tries[k]) : NULL;
        if (x && nvg_egl_make_current(g_e, g_dpy, pb, pb, x)) {
            c->ctx = x, c->pb = pb, c->cfg = k;
            t_cgl = c->cgl, t_cur = c;
            return 1;
        }
        LOG("NVGGL NVIDIA GL %s refused at %s: egl 0x%x", legacy ? "compatibility" : k ? "3.3" : "4.1",
            !pb ? "pbuffer" : !x ? "context" : "make current", (unsigned) p_get_error());
        if (x)
            p_destroy_ctx(g_dpy, x);
        if (pb)
            p_destroy_surface(g_dpy, pb);
    }
    return 0;
}

/* framebuffer 0 = an FBO of w x h; the NVIDIA context is current */
static int size_fbo(struct nv_ctx *c, int w, int h, const char *from)
{
    if (c->fbo && c->w == w && c->h == h)
        return 1;
    GLint prev_draw = 0, prev_read = 0;
    int first = !c->fbo;
    if (first) {
        gl_gen_fb(1, &c->fbo);
        gl_gen_rb(1, &c->rb_color);
        gl_gen_rb(1, &c->rb_depth);
        c->draw_default = c->read_default = 1;
    } else {
        gl_get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    }
    while (gl_get_error())
        ;
    gl_bind_rb(GL_RENDERBUFFER, c->rb_color);
    gl_rb_storage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    GLenum ec = gl_get_error();
    gl_bind_rb(GL_RENDERBUFFER, c->rb_depth);
    gl_rb_storage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    GLenum ed = gl_get_error();
    gl_bind_fb(GL_FRAMEBUFFER, c->fbo);
    gl_fb_rb(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, c->rb_color);
    gl_fb_rb(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ed ? 0 : c->rb_depth);
    GLenum st = gl_check_fb(GL_FRAMEBUFFER), st_depth = 0;
    c->depth = !ed;
    if (st != GL_FRAMEBUFFER_COMPLETE && c->depth) {   /* E1 validated color alone: drop depth/stencil, say so */
        st_depth = st;
        gl_fb_rb(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        st = gl_check_fb(GL_FRAMEBUFFER);
        c->depth = 0;
    }
    if (first) {   /* GL's rule: the first drawable sets viewport and scissor */
        gl_draw_buffer(GL_COLOR_ATTACHMENT0);
        gl_read_buffer(GL_COLOR_ATTACHMENT0);
        gl_viewport(0, 0, w, h);
        gl_scissor(0, 0, w, h);
    } else {
        gl_bind_fb(GL_DRAW_FRAMEBUFFER, c->draw_default ? c->fbo : (GLuint) prev_draw);
        gl_bind_fb(GL_READ_FRAMEBUFFER, c->read_default ? c->fbo : (GLuint) prev_read);
    }
    LOG("NVGGL NVIDIA framebuffer 0 of %p: %dx%d -> %dx%d (%s), color 0x%x, depth/stencil %s (0x%x, status with it 0x%x), "
        "status 0x%x, error 0x%x", (void *) c->cgl, c->w, c->h, w, h, from, ec, c->depth ? "yes" : "none", ed, st_depth, st,
        gl_get_error());
    if (ec || st != GL_FRAMEBUFFER_COMPLETE)
        return 0;
    c->w = w, c->h = h;
    free(c->px);
    c->px = malloc((size_t) w * h * 4);
    return c->px != NULL;
}

/* ---- the slots that see framebuffer 0 ---- */

static GLenum map_buffer(GLenum b)
{
    switch (b) {
    case GL_BACK: case GL_FRONT: case GL_BACK_LEFT: case GL_FRONT_LEFT: case GL_FRONT_AND_BACK: case GL_LEFT:
        return GL_COLOR_ATTACHMENT0;
    default:
        return b;
    }
}
static void w_bind_framebuffer(GLIContext ctx, GLenum target, GLuint fb)
{
    NVGGL_THUNK_ENTER(ctx);
    struct nv_ctx *c = t_cur;
    if (c && (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER))
        c->draw_default = fb == 0;
    if (c && (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER))
        c->read_default = fb == 0;
    gl_bind_fb(target, fb == 0 && c ? c->fbo : fb);
}
static void w_draw_buffer(GLIContext ctx, GLenum mode)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_draw_buffer(t_cur && t_cur->draw_default ? map_buffer(mode) : mode);
}
static void w_read_buffer(GLIContext ctx, GLenum mode)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_read_buffer(t_cur && t_cur->read_default ? map_buffer(mode) : mode);
}
static void w_draw_buffers(GLIContext ctx, GLsizei n, const GLenum *bufs)
{
    NVGGL_THUNK_ENTER(ctx);
    GLenum m[16];
    if (!t_cur || !t_cur->draw_default || n <= 0 || n > 16) {
        gl_draw_buffers(n, bufs);
        return;
    }
    for (GLsizei i = 0; i < n; i++)
        m[i] = map_buffer(bufs[i]);
    gl_draw_buffers(n, m);
}
static void w_get_integerv(GLIContext ctx, GLenum pname, GLint *v)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_get_integerv(pname, v);
    struct nv_ctx *c = t_cur;
    if (!c || !v)
        return;
    if ((pname == GL_DRAW_FRAMEBUFFER_BINDING || pname == GL_READ_FRAMEBUFFER_BINDING) && (GLuint) v[0] == c->fbo)
        v[0] = 0;
    else if ((pname == GL_DRAW_BUFFER || pname == GL_DRAW_BUFFER0) && c->draw_default && v[0] == GL_COLOR_ATTACHMENT0)
        v[0] = GL_BACK;
    else if (pname == GL_READ_BUFFER && c->read_default && v[0] == GL_COLOR_ATTACHMENT0)
        v[0] = GL_BACK;
}

/* ---- called by the NVGGL renderer bundle (nvggl.c) ---- */

EXPORT void nvggl_nv_init(void (*log)(const char *fmt, ...), int present)
{
    g_log = log, g_present = present;
}

/* after Apple's gldAttachDrawable / gldUpdateDispatch: take or refresh the current CGL context's GL table */
EXPORT void nvggl_nv_after_update(const char *why_called)
{
    if (t_busy)
        return;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    /* NVIDIA's runtime opens only when an app attaches a drawable (a context we would take): an app that loads the
     * renderer for AppKit's own contexts alone never starts it */
    if (!g_state && strcmp(why_called, "gldAttachDrawable")) {
        pthread_mutex_unlock(&g_lock);
        t_busy = 0;
        return;
    }
    if (!g_state)
        g_state = nv_open() ? 1 : -1;
    CGLContextObj cgl = g_state > 0 ? CGLGetCurrentContext() : NULL;
    struct nv_ctx *c = cgl ? find(cgl) : NULL;
    if (g_hooks++ < 16)
        LOG("NVGGL NVIDIA hook %s on thread %u: current CGL %p rend %p, %s", why_called,
            (unsigned) pthread_mach_thread_np(pthread_self()), (void *) cgl, cgl ? (void *) cgl->rend : NULL,
            !c ? "new" : c->failed ? "failed before" : "ours");
    char why[300], from[64];
    int w = 0, h = 0;
    if (!cgl || (c && c->failed))
        goto out;
    if (!c) {
        /* only a context the app attaches a drawable to: a context first seen at gldUpdateDispatch was, on K1, the
         * layer-backed NSOpenGLView's own (AppKit composites the app's surface with it at flush): Apple's */
        if (strcmp(why_called, "gldAttachDrawable")) {
            if (g_hooks <= 16)
                LOG("NVGGL NVIDIA left %p to Apple: first seen at %s, no drawable attached", (void *) cgl, why_called);
            goto out;
        }
        if (!guard(&cgl->disp, why, sizeof why)) {
            LOG("NVGGL NVIDIA REFUSED %s: dispatch layout (%s)", why_called, why);
            goto out;
        }
        if (!(c = find(NULL))) {
            LOG("NVGGL NVIDIA REFUSED: more than %d contexts", NVGGL_MAX_CTX);
            goto out;
        }
        memset(c, 0, sizeof *c);
        c->cgl = cgl;
        c->apple = cgl->disp;
        drawable_size(c, &w, &h, from, sizeof from);
        if (w <= 0 || h <= 0)
            w = h = 64, snprintf(from, sizeof from, "no drawable yet");
        /* Apple's context is current here: its version says which profile the app's pixel format asked for */
        const char *av = (const char *) c->apple.get_string(cgl->rend, GL_VERSION);
        const int legacy = av && av[0] && av[0] < '3';
        LOG("NVGGL NVIDIA %p: Apple's context is \"%s\", NVIDIA's %s profile", (void *) cgl, av ? av : "",
            legacy ? "compatibility" : "core");
        if (!make_context(c, legacy) || !size_fbo(c, w, h, from)) {
            LOG("NVGGL NVIDIA FAIL %p %dx%d: stays Apple's", (void *) cgl, w, h);
            c->failed = 1;
            goto out;
        }
        unsigned char served[NVGGL_MEMBERS];
        int n = nvggl_fill_dispatch(&cgl->disp, nvg_egl_resolve, served);
        cgl->disp.bind_framebuffer_EXT = w_bind_framebuffer;
        cgl->disp.draw_buffer = w_draw_buffer;
        cgl->disp.read_buffer = w_read_buffer;
        cgl->disp.draw_buffers_ARB = w_draw_buffers;
        cgl->disp.get_integerv = w_get_integerv;
        if (cgl->disp.swap_APPLE)
            cgl->disp.swap_APPLE = w_swap;
        c->ours = cgl->disp;
        for (size_t i = 0; i < SLOTS; i++)
            c->mine[i] = ((void **) &c->ours)[i] != ((void **) &c->apple)[i];
        const char *ren = (const char *) glGetString(GL_RENDERER), *ver = (const char *) glGetString(GL_VERSION);
        LOG("NVGGL NVIDIA took %p at %s: %d of %d GL entries, %dx%d%s, renderer \"%s\" version \"%s\" (%s)", (void *) cgl,
            why_called, n, NVGGL_MEMBERS, c->w, c->h, c->depth ? " with depth/stencil" : "", ren ? ren : "", ver ? ver : "",
            why);
        goto out;
    }
    /* known context: GLEngine may have rewritten slots (Apple's new values kept, ours put back); size followed */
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
    if (redone)
        LOG("NVGGL NVIDIA %s: %u slots rewritten by GLEngine, ours again", why_called, redone);
    if (!current(c)) {
        LOG("NVGGL NVIDIA FAIL make current %p (egl 0x%x)", (void *) cgl, (unsigned) p_get_error());
        goto out;
    }
    drawable_size(c, &w, &h, from, sizeof from);
    if (w > 0 && h > 0)
        size_fbo(c, w, h, from);
out:
    pthread_mutex_unlock(&g_lock);
    t_busy = 0;
}

static IOSurfaceRef make_surface(int w, int h, size_t row)
{
    int v[5] = { w, h, 4, (int) row, 'BGRA' };
    const CFStringRef k[5] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow,
                               kIOSurfacePixelFormat };
    CFNumberRef n[5];
    for (int i = 0; i < 5; i++)
        n[i] = CFNumberCreate(NULL, kCFNumberIntType, &v[i]);
    CFDictionaryRef d = CFDictionaryCreate(NULL, (const void **) k, (const void **) n, 5, &kCFTypeDictionaryKeyCallBacks,
                                           &kCFTypeDictionaryValueCallBacks);
    IOSurfaceRef sf = IOSurfaceCreate(d);
    CFRelease(d);
    for (int i = 0; i < 5; i++)
        CFRelease(n[i]);
    return sf;
}

/* the IOSurface of this size, NVIDIA's pack buffer over its video memory and Apple's rectangle texture over the
 * surface; 0 (and zc -1: the CPU copy from then on) when any step is refused. NVIDIA's context is current. */
static int zc_setup(struct nv_ctx *c, GLIContext r)
{
    if (!g_have_se || c->zc < 0)
        return 0;
    if (c->zc > 0 && c->zw == c->w && c->zh == c->h)
        return 1;
    if (c->pbo) {
        gl_delete_buffers(1, &c->pbo);
        gl_delete_mem(1, &c->mem);
        c->pbo = c->mem = 0;
    }
    if (c->surf)
        CFRelease(c->surf);
    GLIFunctionDispatch *a = &c->apple;
    const size_t row = ((size_t) c->w * 4 + 255) & ~(size_t) 255;
    const uint64_t bytes = ((uint64_t) row * c->h + 4095) & ~(uint64_t) 4095;
    const char *step = "surface";
    uint32_t st = UINT32_MAX, id = 0;
    int fd = -1, err = 0;
    GLint prev = 0;
    c->surf = make_surface(c->w, c->h, row);
    if (!c->surf)
        goto fail;
    id = IOSurfaceGetID(c->surf);
    step = "vram_fd";
    if ((fd = g_se.vram_fd(id, 0, bytes)) < 0) {
        err = g_se.error();
        goto fail;
    }
    step = "import";
    while (gl_get_error())
        ;
    gl_create_mem(1, &c->mem);
    gl_import_fd(c->mem, bytes, 0x9586 /* HANDLE_TYPE_OPAQUE_FD */, fd);   /* GL owns fd from here */
    if ((err = (int) gl_get_error()))
        goto fail;
    step = "refresh";
    if (g_se.refresh(id, 0, bytes, &st, &c->block) || st || !c->block) {
        err = (int) st;
        goto fail;
    }
    step = "pack_buffer";
    gl_get_integerv(GL_PIXEL_PACK_BUFFER_BINDING, &prev);
    gl_gen_buffers(1, &c->pbo);
    gl_bind_buffer(GL_PIXEL_PACK_BUFFER, c->pbo);
    gl_buffer_storage_mem(GL_PIXEL_PACK_BUFFER, (ptrdiff_t) bytes, c->mem, 0);
    err = (int) gl_get_error();
    gl_bind_buffer(GL_PIXEL_PACK_BUFFER, (GLuint) prev);
    if (err)
        goto fail;
    step = "apple_texture";
    if (!c->rtex) {
        a->gen_textures(r, 1, &c->rtex);
        a->gen_framebuffers_EXT(r, 1, &c->rfbo);
    }
    a->bind_texture(r, GL_TEXTURE_RECTANGLE, c->rtex);
    CGLError ce = CGLTexImageIOSurface2D(c->cgl, GL_TEXTURE_RECTANGLE, GL_RGBA8, c->w, c->h, GL_BGRA,
                                         GL_UNSIGNED_INT_8_8_8_8_REV, c->surf, 0);
    a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, c->rfbo);
    a->framebuffer_texture2D_EXT(r, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, c->rtex, 0);
    GLenum fs = a->check_framebuffer_status_EXT(r, GL_FRAMEBUFFER);
    a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, 0);
    if (ce || fs != GL_FRAMEBUFFER_COMPLETE) {
        err = ce ? (int) ce : (int) fs;
        goto fail;
    }
    c->zc = 1, c->zw = c->w, c->zh = c->h, c->zrow = row;
    c->presents = 0;   /* the first presents at each size are logged with what the drawable holds */
    LOG("NVGGL NVIDIA present surface %u for %p: %dx%d, row %zu, %llu bytes, block 0x%x, Apple texture complete", id,
        (void *) c->cgl, c->w, c->h, row, (unsigned long long) bytes, c->block);
    return 1;
fail:
    LOG("NVGGL NVIDIA present surface for %p %dx%d refused at %s (0x%x, surface %u): CPU copy from now on", (void *) c->cgl,
        c->w, c->h, step, (unsigned) err, id);
    c->zc = -1;
    return 0;
}

/* NVIDIA's frame into the surface: the GPU copies framebuffer 0 into the pack buffer over its video memory */
static GLenum zc_write(struct nv_ctx *c)
{
    GLint fb = 0, pb = 0, rl = 0;
    gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &fb);
    gl_get_integerv(GL_PIXEL_PACK_BUFFER_BINDING, &pb);
    gl_get_integerv(GL_PACK_ROW_LENGTH, &rl);
    gl_bind_fb(GL_READ_FRAMEBUFFER, c->fbo);
    gl_bind_buffer(GL_PIXEL_PACK_BUFFER, c->pbo);
    gl_pixel_storei(GL_PACK_ROW_LENGTH, (GLint) (c->zrow / 4));
    gl_read_pixels(0, 0, c->w, c->h, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
    gl_pixel_storei(GL_PACK_ROW_LENGTH, rl);
    gl_bind_buffer(GL_PIXEL_PACK_BUFFER, (GLuint) pb);
    gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) fb);
    gl_finish();
    GLenum e = gl_get_error();
    uint32_t st = UINT32_MAX;
    if (!e && (g_se.dirty(IOSurfaceGetID(c->surf), 0, c->block, &st) || st))
        e = 0x10000 | (st & 0xffff);   /* the kernel did not take the GPU's copy */
    return e;
}

/* NVIDIA's frame into Apple's drawable of c (IOSurface or CPU copy, then Apple's blit); g_lock held */
static void present_locked(struct nv_ctx *c, const char *why_called)
{
    CGLContextObj cgl = c->cgl;
    if (c->failed || !c->fbo || !current(c))
        return;
    static int calls;
    if (calls++ < 6)
        LOG("NVGGL NVIDIA present %p at %s (current CGL %p)", (void *) cgl, why_called, (void *) CGLGetCurrentContext());
    char from[64];
    int dw = 0, dh = 0;
    drawable_size(c, &dw, &dh, from, sizeof from);
    if (dw > 0 && dh > 0)
        size_fbo(c, dw, dh, from);
    GLIContext r = cgl->rend;
    GLIFunctionDispatch *a = &c->apple;
    const uint64_t t0 = mach_absolute_time();
    GLenum ne = 0;
    /* Apple's state of this context as we found it: right after the swap starts, AppKit draws the back buffer to the
     * front with it (-[NSIOAccelSurface frontBuffer] -> glDrawArrays); a texture of ours left bound there crashed it
     * (setTexturesAndSamplersInternal, call through NULL). Put back on every return. */
    GLint s_unit = 0, s_t2d = 0, s_rect = 0, s_rfb = 0, s_dfb = 0;
    a->get_integerv(r, GL_ACTIVE_TEXTURE, &s_unit);
    a->get_integerv(r, GL_TEXTURE_BINDING_2D, &s_t2d);
    a->get_integerv(r, GL_TEXTURE_BINDING_RECTANGLE, &s_rect);
    a->get_integerv(r, GL_READ_FRAMEBUFFER_BINDING, &s_rfb);
    a->get_integerv(r, GL_DRAW_FRAMEBUFFER_BINDING, &s_dfb);
    int zc = zc_setup(c, r);
    if (zc) {
        ne = zc_write(c);
        a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, c->rfbo);
    } else {
        GLint fb = 0;
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &fb);
        gl_bind_fb(GL_READ_FRAMEBUFFER, c->fbo);
        gl_read_pixels(0, 0, c->w, c->h, GL_RGBA, GL_UNSIGNED_BYTE, c->px);
        gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) fb);
        ne = gl_get_error();
        if (!c->tex) {
            a->gen_textures(r, 1, &c->tex);
            a->bind_texture(r, GL_TEXTURE_2D, c->tex);
            a->tex_parameteri(r, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            a->tex_parameteri(r, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            a->gen_framebuffers_EXT(r, 1, &c->afbo);
        }
        if (c->aw != c->w || c->ah != c->h) {
            a->bind_texture(r, GL_TEXTURE_2D, c->tex);
            a->tex_image2D(r, GL_TEXTURE_2D, 0, GL_RGBA8, c->w, c->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
            a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, c->afbo);
            a->framebuffer_texture2D_EXT(r, GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->tex, 0);
            GLenum st = a->check_framebuffer_status_EXT(r, GL_FRAMEBUFFER);
            a->bind_framebuffer_EXT(r, GL_FRAMEBUFFER, 0);
            GLenum s0 = a->check_framebuffer_status_EXT(r, GL_FRAMEBUFFER);
            LOG("NVGGL NVIDIA present target %p %dx%d: copy fbo 0x%x, Apple's default framebuffer 0x%x, apple error 0x%x",
                (void *) cgl, c->w, c->h, st, s0, a->get_error(r));
            c->aw = c->w, c->ah = c->h;
        }
        a->bind_texture(r, GL_TEXTURE_2D, c->tex);
        a->tex_sub_image2D(r, GL_TEXTURE_2D, 0, 0, 0, c->w, c->h, GL_RGBA, GL_UNSIGNED_BYTE, c->px);
        a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, c->afbo);
    }
    a->bind_framebuffer_EXT(r, GL_DRAW_FRAMEBUFFER, 0);
    GLenum ds = a->check_framebuffer_status_EXT(r, GL_DRAW_FRAMEBUFFER);
    GLenum rs = a->check_framebuffer_status_EXT(r, GL_READ_FRAMEBUFFER);
    GLenum pe = a->get_error(r);
    /* Never blit unless Apple has both ends: no drawable behind its framebuffer 0, a copy source it could not back
     * (its renderer's memory refused: Chess crashed in gldBlitFramebufferData at 0x28), or any error Apple raised
     * while we set the source up. The frame is dropped, the app goes on. */
    if (ds != GL_FRAMEBUFFER_COMPLETE || rs != GL_FRAMEBUFFER_COMPLETE || pe) {
        static int skipped;
        if (skipped++ < 4)
            LOG("NVGGL NVIDIA present %p skipped: Apple's framebuffer 0 0x%x, source 0x%x, apple error 0x%x",
                (void *) cgl, ds, rs, pe);
        goto restore;
    }
    a->blit_framebuffer_EXT(r, 0, 0, c->w, c->h, 0, 0, c->w, c->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    GLenum ae = a->get_error(r);
    c->t_sum += mach_absolute_time() - t0, c->t_n++;
    if (c->presents++ < 3 || ae || ne) {
        /* what Apple's drawable holds now, at its centre (RGBA) */
        unsigned char m[4] = { 0, 0, 0, 0 };
        a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, 0);
        a->read_pixels(r, c->w / 2, c->h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, m);
        LOG("NVGGL NVIDIA present #%d %p %dx%d %s: drawable centre %u,%u,%u,%u nvidia error 0x%x apple error 0x%x/0x%x",
            c->presents, (void *) cgl, c->w, c->h, zc ? "IOSurface" : "CPU copy", m[0], m[1], m[2], m[3], ne, ae,
            a->get_error(r));
    }
    if (c->t_n == 120) {
        mach_timebase_info_data_t tb;
        mach_timebase_info(&tb);
        LOG("NVGGL NVIDIA present %p: %.3f ms per frame over 120 (%s)", (void *) cgl,
            (double) c->t_sum * tb.numer / tb.denom / 1e6 / 120.0, zc ? "IOSurface" : "CPU copy");
        c->t_sum = c->t_n = 0;
    }
restore:
    a->bind_texture(r, GL_TEXTURE_2D, (GLuint) s_t2d);
    a->bind_texture(r, GL_TEXTURE_RECTANGLE, (GLuint) s_rect);
    a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, (GLuint) s_rfb);
    a->bind_framebuffer_EXT(r, GL_DRAW_FRAMEBUFFER, (GLuint) s_dfb);
    (void) s_unit;   /* nothing here changes the active unit */
}

/* the app's CGLFlushDrawable / -[NSOpenGLContext flushBuffer] reach GLEngine's swap through the table's swap_APPLE
 * slot (glSwapAPPLE: NVIDIA has none, so it stays Apple's): NVIDIA's frame goes into Apple's back buffer right
 * before Apple swaps it. Inside the swap (gldFlushContext from -[NSIOAccelSurface frontBuffer]) Apple's drawable
 * can be gone: a blit there crashed Chess (gldBlitFramebufferData, NULL+0x28). */
static void w_swap(GLIContext ctx)
{
    void (*apple_swap)(GLIContext) = NULL;
    if (!t_busy) {
        t_busy = 1;
        pthread_mutex_lock(&g_lock);
        struct nv_ctx *c = NULL;
        for (int i = 0; i < NVGGL_MAX_CTX && !c; i++)
            if (g_ctx[i].cgl && g_ctx[i].cgl->rend == ctx)
                c = &g_ctx[i];
        if (c) {
            apple_swap = c->apple.swap_APPLE;
            if (g_present)
                present_locked(c, "swap");
        }
        pthread_mutex_unlock(&g_lock);
        t_busy = 0;
    }
    if (!apple_swap) {   /* not one of ours (or re-entered): whatever Apple's table of the current context has */
        CGLContextObj cc = CGLGetCurrentContext();
        struct nv_ctx *k = NULL;
        for (int i = 0; i < NVGGL_MAX_CTX && !k; i++)
            if (g_ctx[i].cgl && g_ctx[i].cgl->rend == ctx)
                k = &g_ctx[i];
        apple_swap = k ? k->apple.swap_APPLE : cc && cc->rend == ctx && cc->disp.swap_APPLE != w_swap ? cc->disp.swap_APPLE : NULL;
    }
    if (apple_swap)
        apple_swap(ctx);
}

/* before Apple's gldFlushContext: only for a context whose table has no swap slot to hook (see w_swap) */
EXPORT void nvggl_nv_flush(void)
{
    if (g_state <= 0 || !g_present || t_busy)
        return;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    CGLContextObj cgl = CGLGetCurrentContext();
    struct nv_ctx *c = cgl ? find(cgl) : NULL;
    if (c && !c->apple.swap_APPLE)
        present_locked(c, "gldFlushContext");
    pthread_mutex_unlock(&g_lock);
    t_busy = 0;
}

/* a GL call under another CGL context than the one whose NVIDIA context is current on this thread */
static void nv_switch(CGLContextObj cgl)
{
    static int logged;
    t_cgl = cgl, t_cur = NULL;
    pthread_mutex_lock(&g_lock);
    struct nv_ctx *c = cgl ? find(cgl) : NULL;
    int ok = c && !c->failed && current(c);
    if (logged++ < 6)
        LOG("NVGGL NVIDIA switch to %p on thread %u: %s", (void *) cgl, (unsigned) pthread_mach_thread_np(pthread_self()),
            ok ? "current" : c ? "make current failed" : "not ours");
    pthread_mutex_unlock(&g_lock);
}
