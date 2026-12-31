/* SPDX-License-Identifier: GPL-3.0-only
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
 * System-wide (GL-S): an app's offscreen context (no drawable: Firefox's GPU process, any CGL pbuffer-less renderer) is
 * NVIDIA's too, with no framebuffer 0 until a drawable is attached; contexts of system frameworks stay Apple's (see
 * apps_offscreen_context). Every NVIDIA context shares objects with the process's first one (CGL share groups), and
 * CGLTexImageIOSurface2D is rebound in the app's images so IOSurface textures work in NVIDIA's contexts (nv_iost).
 */
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLContext.h>
#include <OpenGL/gl3.h>
#include <OpenGL/CGLIOSurface.h>
#include <IOSurface/IOSurface.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
#include <mach/mach.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <execinfo.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <CoreGraphics/CGAffineTransform.h>
#include <CoreGraphics/CGGeometry.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvg_egl.h"
#include "../../../metal/core/nvg_present_tick.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"
#include "nvga_abi.h"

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
#include "nvggl_ext_cmds.inc"
#include "nvggl_ext.h"
#include "nvggl_extra.h"
#include "nvggl_vsync.h"

#define EXPORT __attribute__((visibility("default")))
#define NVGGL_MAX_CTX 4096   /* GL contexts at once in one process: no cap of our own; loops stop at g_nctx */
#define SLOTS (sizeof(GLIFunctionDispatch) / sizeof(void *))

/* one present surface, as struct nv_ctx's zero-copy fields: PC3's layer keeps two spares so the one on screen is not
 * written while CoreAnimation shows it */
struct zc_slot {
    IOSurfaceRef surf;
    uint32_t block;
    GLuint pbo, mem, rtex, rfbo;
    int zc, zw, zh;
    size_t zrow;
};

struct nv_ctx {
    CGLContextObj cgl;
    GLIContext rend;                    /* GLEngine's context when taken: another one at the same CGL address is new */
    int offscreen;                      /* taken without a drawable (CGL offscreen: Firefox, glff); fbo 0 until one */
    GLuint cfbo;                        /* read framebuffer for IOSurface texture copies (FBOs are per context) */
    EGLContext ctx;
    EGLSurface pb;
    int w, h, aw, ah, presents, cfg, failed, depth, draw_default, read_default;
    int legacy;                         /* NVIDIA's compatibility profile: pixel transfer state exists */
    double scale;                       /* drawable pixels per CGS surface unit, 0 until known */
    GLuint fbo, rb_color, rb_depth;     /* NVIDIA side: framebuffer 0 */
    int samples;                        /* the pixel format's (kCGLPFASamples): framebuffer 0 multisampled, resolved */
    GLuint rsfbo, rs_color;             /* single-sample resolve target of a multisampled framebuffer 0 */
    GLuint rs_depth;                    /* its depth/stencil, made at the first depth or stencil read (0: none yet) */
    int bad_w, bad_h;                   /* a size whose framebuffer 0 was refused: kept the old one, not retried */
    int size_age;                       /* presents since the drawable size was last asked (CGS is a WindowServer call) */
    int apple_ok;                       /* Apple's present framebuffers checked complete at this size */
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
    int err_logs;                       /* errors at a present logged with where they came from (3 per context) */
    int dbg_on;                         /* NVIDIA's debug output on in this context (nv_debug_message) */
    size_t zrow;
    uint64_t t_sum, t_n, t_blit;   /* present time, and Apple's glBlitFramebuffer + glGetError in it (PC3) */
    /* PC3 (NVGGL_LAYER=1): a CALayer over the view shows the IOSurface itself; layer_state 1 on, -1 off for good */
    id layer, view;
    int layer_state, ring_i;
    struct zc_slot ring[2];
};

static void (*g_log)(const char *fmt, ...);
#define LOG(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread int t_busy;             /* Apple's GL called from here can come back through the GLD hooks */
static __thread struct nv_ctx *t_cur;
static int g_state;                     /* 0 untried, 1 on, -1 off for this process */
static int g_present, g_hooks;
static EGLContext g_share;              /* every NVIDIA context of the process shares objects with the first one */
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
static int g_nctx;   /* high-water mark of g_ctx */
static EGLSurface (*p_create_pb)(EGLDisplay, EGLConfig, const EGLint *);
static EGLContext (*p_create_ctx)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
static EGLBoolean (*p_destroy_surface)(EGLDisplay, EGLSurface);
static EGLBoolean (*p_destroy_ctx)(EGLDisplay, EGLContext);
static EGLint (*p_get_error)(void);
/* NVIDIA's GL, called directly (not through a CGL table) */
static void (*gl_read_pixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static void (*gl_bind_fb)(GLenum, GLuint);
static void (*gl_get_integerv)(GLenum, GLint *);
static const GLubyte *(*gl_get_string)(GLenum);
static const GLubyte *(*gl_get_stringi)(GLenum, GLuint);
static void (*gl_draw_buffer)(GLenum);
static void (*gl_read_buffer)(GLenum);
static void (*gl_draw_buffers)(GLsizei, const GLenum *);
static void (*gl_gen_fb)(GLsizei, GLuint *);
static void (*gl_gen_rb)(GLsizei, GLuint *);
static void (*gl_bind_rb)(GLenum, GLuint);
static void (*gl_rb_storage)(GLenum, GLenum, GLsizei, GLsizei);
static void (*gl_rb_storage_ms)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
static void (*gl_blit_fb)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static GLboolean (*gl_is_enabled)(GLenum);
static void (*gl_enable)(GLenum);
static void (*gl_disable)(GLenum);
static void (*gl_fb_rb)(GLenum, GLenum, GLenum, GLuint);
static GLenum (*gl_check_fb)(GLenum);
static void (*gl_delete_fbs)(GLsizei, const GLuint *);
static void (*gl_delete_rbs)(GLsizei, const GLuint *);
static GLenum (*gl_get_error)(void);
static void (*gl_viewport)(GLint, GLint, GLsizei, GLsizei);
static void (*gl_scissor)(GLint, GLint, GLsizei, GLsizei);
static void (*gl_bind_texture)(GLenum, GLuint);
static void (*gl_delete_textures)(GLsizei, const GLuint *);
static void (*gl_tex_image2d)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
static void (*gl_tex_sub_image2d)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
static void (*gl_fb_tex2d)(GLenum, GLenum, GLenum, GLuint, GLint);
static void (*gl_flush)(void);
static void (*gl_pixel_transferf)(GLenum, GLfloat);
static void (*gl_pixel_transferi)(GLenum, GLint);
static void (*gl_get_floatv)(GLenum, GLfloat *);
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
    NVP(gl_get_string, "glGetString") NVP(gl_get_stringi, "glGetStringi")
    NVP(gl_draw_buffer, "glDrawBuffer") NVP(gl_read_buffer, "glReadBuffer") NVP(gl_draw_buffers, "glDrawBuffers")
    NVP(gl_gen_fb, "glGenFramebuffers") NVP(gl_gen_rb, "glGenRenderbuffers") NVP(gl_bind_rb, "glBindRenderbuffer")
    NVP(gl_rb_storage, "glRenderbufferStorage") NVP(gl_fb_rb, "glFramebufferRenderbuffer")
    NVP(gl_check_fb, "glCheckFramebufferStatus") NVP(gl_get_error, "glGetError") NVP(gl_viewport, "glViewport")
    NVP(gl_scissor, "glScissor") NVP(gl_bind_texture, "glBindTexture") NVP(gl_delete_textures, "glDeleteTextures")
    NVP(gl_tex_image2d, "glTexImage2D") NVP(gl_tex_sub_image2d, "glTexSubImage2D") NVP(gl_fb_tex2d, "glFramebufferTexture2D")
    NVP(gl_flush, "glFlush") NVP(gl_rb_storage_ms, "glRenderbufferStorageMultisample")
    NVP(gl_blit_fb, "glBlitFramebuffer") NVP(gl_is_enabled, "glIsEnabled") NVP(gl_enable, "glEnable")
    NVP(gl_disable, "glDisable") NVP(gl_delete_fbs, "glDeleteFramebuffers") NVP(gl_delete_rbs, "glDeleteRenderbuffers")
    *(void **) &gl_create_mem = (void *) nvg_egl_resolve("glCreateMemoryObjectsEXT");
    *(void **) &gl_delete_mem = (void *) nvg_egl_resolve("glDeleteMemoryObjectsEXT");
    *(void **) &gl_import_fd = (void *) nvg_egl_resolve("glImportMemoryFdEXT");
    *(void **) &gl_gen_buffers = (void *) nvg_egl_resolve("glGenBuffers");
    *(void **) &gl_delete_buffers = (void *) nvg_egl_resolve("glDeleteBuffers");
    *(void **) &gl_bind_buffer = (void *) nvg_egl_resolve("glBindBuffer");
    *(void **) &gl_buffer_storage_mem = (void *) nvg_egl_resolve("glBufferStorageMemEXT");
    *(void **) &gl_pixel_storei = (void *) nvg_egl_resolve("glPixelStorei");
    *(void **) &gl_pixel_transferf = (void *) nvg_egl_resolve("glPixelTransferf");   /* compatibility only */
    *(void **) &gl_pixel_transferi = (void *) nvg_egl_resolve("glPixelTransferi");
    *(void **) &gl_get_floatv = (void *) nvg_egl_resolve("glGetFloatv");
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
    for (int i = 0; i < g_nctx; i++)
        if (g_ctx[i].cgl == cgl)
            return &g_ctx[i];
    if (!cgl && g_nctx < NVGGL_MAX_CTX)
        return &g_ctx[g_nctx++];
    return NULL;
}

/* EGL's bound API is per thread and starts as OpenGL ES on every thread (EGL 1.5 3.7): nv_open bound OpenGL on its
 * own thread only, so a context made on another thread was an ES one with a desktop profile mask, EGL_BAD_ATTRIBUTE
 * (K1 17-dic, Firefox: the compositor's context taken on its thread, every WebGL context on the WebGL thread refused at
 * 4.1 and 3.3 with 0x3004 and left on Apple's GL). Bound once per thread before any create or make current. */
static __thread int t_gl_api;
static int bind_gl_api(void)
{
    if (!t_gl_api && nvg_egl_bind_api(g_e, 0x30A2 /* EGL_OPENGL_API */))
        t_gl_api = 1;
    return t_gl_api;
}
static int current(struct nv_ctx *c)
{
    bind_gl_api();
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
    GLint bs[2] = { 0, 0 }, on = 0;   /* an app that set its backing size (kCGLCPSurfaceBackingSize) said it exactly */
    if (!CGLIsEnabled(c->cgl, kCGLCESurfaceBackingSize, &on) && on &&
        !CGLGetParameter(c->cgl, kCGLCPSurfaceBackingSize, bs) && bs[0] > 0 && bs[1] > 0) {
        *w = bs[0], *h = bs[1];
        snprintf(from, n, "backing size");
        return;
    }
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
static void debug_on(void);
static int make_context(struct nv_ctx *c, int legacy)
{
    static const EGLint v41[] = { 0x3098, 4, 0x30FB, 1, 0x30FD, 1, 0x3038 }, v33[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 };
    static const EGLint vcompat[] = { 0x30FD, 2, 0x3038 };   /* PROFILE_MASK = COMPATIBILITY, highest version */
    static const EGLint sa[] = { 0x3057, 16, 0x3056, 16, 0x3038 };
    const EGLint *const tries[2] = { legacy ? vcompat : v41, legacy ? NULL : v33 };
    if (!bind_gl_api())
        LOG("NVGGL NVIDIA eglBindAPI(OpenGL) refused on this thread: egl 0x%x", (unsigned) p_get_error());
    for (int k = 0; k < 2 && tries[k]; k++) {
        EGLSurface pb = p_create_pb(g_dpy, g_cfg[1], sa);
        EGLContext x = pb && g_share ? p_create_ctx(g_dpy, g_cfg[1], g_share, tries[k]) : NULL;
        if (pb && !x)   /* first context, or a profile that cannot share with the first: its own objects */
            x = p_create_ctx(g_dpy, g_cfg[1], NULL, tries[k]);
        if (x && nvg_egl_make_current(g_e, g_dpy, pb, pb, x)) {
            c->ctx = x, c->pb = pb, c->cfg = k;
            if (!g_share)
                g_share = x;
            t_cgl = c->cgl, t_cur = c;
            debug_on();
            c->dbg_on = 1;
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

/* NVIDIA's own word on GL errors (KHR_debug, errors only): reinicio14, Chess's own calls raised 0x502 between presents
 * and its image froze, and only this said why ("Drawable does not have depth buffer"). The first 12 of the process are
 * logged; then debug output goes off again in each context at its next present. Not synchronous (the K1 stacks came out
 * empty and it would slow every app): the stack is whatever thread NVIDIA calls back on. */
typedef void (*nv_debug_proc)(GLenum, GLenum, GLuint, GLenum, GLsizei, const GLchar *, const void *);
static void (*gl_debug_callback)(nv_debug_proc, const void *);
static void (*gl_debug_control)(GLenum, GLenum, GLenum, GLsizei, const GLuint *, GLboolean);
static int g_dbg_left = 12;
static void nv_debug_message(GLenum src, GLenum type, GLuint id, GLenum sev, GLsizei len, const GLchar *msg, const void *u)
{
    (void) u;
    if (type != 0x824C /* DEBUG_TYPE_ERROR */ || __atomic_sub_fetch(&g_dbg_left, 1, __ATOMIC_RELAXED) < 0)
        return;
    void *fr[16];
    int n = backtrace(fr, 16);
    char line[900];
    size_t o = 0;
    line[0] = 0;
    for (int i = 1; i < n && o < sizeof line - 96; i++) {
        Dl_info di;
        if (!dladdr(fr[i], &di) || !di.dli_fname)
            continue;
        const char *img = strrchr(di.dli_fname, '/');
        img = img ? img + 1 : di.dli_fname;
        o += (size_t) snprintf(line + o, sizeof line - o, " | %s`%s+%ld", img, di.dli_sname ? di.dli_sname : "",
                               (long) ((const char *) fr[i] - (const char *) (di.dli_saddr ? di.dli_saddr : di.dli_fbase)));
    }
    LOG("NVGGL NVIDIA GL error from NVIDIA (source 0x%x, id %u, severity 0x%x): %.*s; stack%s", src, id, sev,
        len > 0 && len < 400 ? (int) len : 400, msg ? msg : "", line);
}
static void debug_on(void)
{
    if (!gl_debug_callback) {
        *(void **) &gl_debug_callback = (void *) nvg_egl_resolve("glDebugMessageCallback");
        *(void **) &gl_debug_control = (void *) nvg_egl_resolve("glDebugMessageControl");
    }
    if (!gl_debug_callback || !gl_debug_control || __atomic_load_n(&g_dbg_left, __ATOMIC_RELAXED) <= 0)
        return;
    gl_debug_control(0x1100, 0x1100, 0x1100, 0, NULL, GL_FALSE);   /* DONT_CARE everything off, */
    gl_debug_control(0x1100, 0x824C, 0x1100, 0, NULL, GL_TRUE);    /* errors on */
    gl_debug_callback(nv_debug_message, NULL);
    gl_enable(0x92E0 /* DEBUG_OUTPUT */);
    while (gl_get_error())
        ;
}
static void debug_off_when_done(struct nv_ctx *c)
{
    if (c->dbg_on && __atomic_load_n(&g_dbg_left, __ATOMIC_RELAXED) <= 0) {
        gl_disable(0x92E0);
        c->dbg_on = 0;
    }
}

/* framebuffer 0 = an FBO of w x h; the NVIDIA context is current. A resize builds new objects and swaps them in only
 * once complete: K1 15-dic, re-allocating the attached renderbuffers of Chess's framebuffer 0 (851x828 -> 1081x828)
 * left it GL_FRAMEBUFFER_UNSUPPORTED, every present read it with 0x506 and the window stayed blank. A size that cannot
 * be built keeps the old framebuffer (the frame is cut or padded, never lost) and is not retried until the size changes. */
static int size_fbo(struct nv_ctx *c, int w, int h, const char *from)
{
    if (c->fbo && c->w == w && c->h == h)
        return 1;
    if (c->fbo && c->bad_w == w && c->bad_h == h)
        return 0;
    const int first = !c->fbo;
    GLint prev_draw = 0, prev_read = 0, prev_rb = 0;
    gl_get_integerv(GL_RENDERBUFFER_BINDING, &prev_rb);
    GLint db = GL_COLOR_ATTACHMENT0, rb = GL_COLOR_ATTACHMENT0;   /* the app's draw/read buffer of framebuffer 0 */
    if (!first) {
        gl_get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
        gl_bind_fb(GL_FRAMEBUFFER, c->fbo);
        gl_get_integerv(GL_DRAW_BUFFER, &db);
        gl_get_integerv(GL_READ_BUFFER, &rb);
    }
    GLuint fbo = 0, rbc = 0, rbd = 0, rsfbo = 0, rsc = 0;
    gl_gen_fb(1, &fbo);
    gl_gen_rb(1, &rbc);
    gl_gen_rb(1, &rbd);
    while (gl_get_error())
        ;
    GLenum es = 0;
    int samples = c->samples;
    if (samples > 1) {   /* the app asked for a multisampled drawable: framebuffer 0 is, resolved at present */
        gl_gen_fb(1, &rsfbo);
        gl_gen_rb(1, &rsc);
        gl_bind_rb(GL_RENDERBUFFER, rsc);
        gl_rb_storage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        gl_bind_fb(GL_FRAMEBUFFER, rsfbo);
        gl_fb_rb(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rsc);
        if ((es = gl_get_error()) || gl_check_fb(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            LOG("NVGGL NVIDIA %p: resolve target refused (0x%x): single-sample framebuffer 0", (void *) c->cgl, es);
            samples = 1;
            gl_bind_fb(GL_FRAMEBUFFER, 0);
            gl_delete_fbs(1, &rsfbo);
            gl_delete_rbs(1, &rsc);
            rsfbo = rsc = 0;
        }
    }
    const GLsizei ns = samples > 1 ? samples : 0;
    gl_bind_rb(GL_RENDERBUFFER, rbc);
    if (ns)
        gl_rb_storage_ms(GL_RENDERBUFFER, ns, GL_RGBA8, w, h);
    else
        gl_rb_storage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    GLenum ec = gl_get_error();
    gl_bind_rb(GL_RENDERBUFFER, rbd);
    if (ns)
        gl_rb_storage_ms(GL_RENDERBUFFER, ns, GL_DEPTH24_STENCIL8, w, h);
    else
        gl_rb_storage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    GLenum ed = gl_get_error();
    gl_bind_fb(GL_FRAMEBUFFER, fbo);
    gl_fb_rb(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rbc);
    gl_fb_rb(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ed ? 0 : rbd);
    GLenum st = gl_check_fb(GL_FRAMEBUFFER), st_depth = 0;
    int depth = !ed;
    if (st != GL_FRAMEBUFFER_COMPLETE && depth) {   /* E1 validated color alone: drop depth/stencil, say so */
        st_depth = st;
        gl_fb_rb(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        st = gl_check_fb(GL_FRAMEBUFFER);
        depth = 0;
    }
    if (st == GL_FRAMEBUFFER_COMPLETE) {   /* draw/read buffer are per object: the old one's carried to the new */
        gl_draw_buffer((GLenum) db);
        gl_read_buffer((GLenum) rb);
    }
    const int ok = !ec && st == GL_FRAMEBUFFER_COMPLETE;
    LOG("NVGGL NVIDIA framebuffer 0 of %p: %dx%d -> %dx%d (%s), %d samples, color 0x%x, depth/stencil %s (0x%x, status "
        "with it 0x%x), status 0x%x, error 0x%x%s", (void *) c->cgl, c->w, c->h, w, h, from, samples > 1 ? samples : 1, ec,
        depth ? "yes" : "none", ed, st_depth, st, gl_get_error(), ok || first ? "" : ": the old one is kept");
    GLuint old[3] = { c->fbo, c->rsfbo, 0 }, oldrb[3] = { c->rb_color, c->rb_depth, c->rs_color };
    if (ok) {
        if (c->rs_depth) {   /* on the old resolve target: made again at the size of the new one when read */
            gl_delete_rbs(1, &c->rs_depth);
            c->rs_depth = 0;
        }
        c->fbo = fbo, c->rb_color = rbc, c->rb_depth = rbd, c->rsfbo = rsfbo, c->rs_color = rsc;
        c->samples = samples, c->depth = depth;
        c->bad_w = c->bad_h = 0;
    } else {
        old[0] = fbo, old[1] = rsfbo, oldrb[0] = rbc, oldrb[1] = rbd, oldrb[2] = rsc;
        c->bad_w = w, c->bad_h = h;
    }
    if (first && ok) {   /* GL's rule: the first drawable sets viewport and scissor */
        c->draw_default = c->read_default = 1;
        gl_viewport(0, 0, w, h);
        gl_scissor(0, 0, w, h);
    } else if (!first) {   /* the app's bindings back; framebuffer 0 is whichever FBO is ours now */
        gl_bind_fb(GL_DRAW_FRAMEBUFFER, c->draw_default ? c->fbo : (GLuint) prev_draw);
        gl_bind_fb(GL_READ_FRAMEBUFFER, c->read_default ? c->fbo : (GLuint) prev_read);
    } else {
        gl_bind_fb(GL_FRAMEBUFFER, 0);
    }
    gl_delete_fbs(old[1] ? 2 : 1, old);   /* names of 0 are ignored; a failed first build leaves c->fbo 0 */
    gl_delete_rbs(3, oldrb);
    gl_bind_rb(GL_RENDERBUFFER, (GLuint) prev_rb == oldrb[0] || (GLuint) prev_rb == oldrb[1] ||
                                    (GLuint) prev_rb == oldrb[2] ? 0 : (GLuint) prev_rb);
    c->apple_ok = 0;
    if (!ok)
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
/* ---- the extensions an app can use (nvggl_ext.h): NVIDIA's list less those whose entry points macOS does not give ----
 * One list per NVIDIA profile, made the first time an app asks, from that context's served slots and OpenGL.framework's
 * exports (what the app's dlsym finds). */
_Static_assert(SLOTS >= NVGGL_MEMBERS, "mine[] covers every member");
static struct nvggl_ext_list g_ext[2];  /* [0] core, [1] compatibility */
static int g_ext_made[2];
static pthread_mutex_t g_ext_lock = PTHREAD_MUTEX_INITIALIZER;
static void *g_ogl;
/* NVIDIA's entry points OpenGL.framework does not export (nvggl_extra.h); NVGGL_EXTRA=0 keeps them out */
static struct nvggl_extra g_extra;   /* g_ext_lock */
__attribute__((visibility("hidden"))) void *nvggl_extra_fp[NVGGL_EXTRA_MAX];
extern __attribute__((visibility("hidden"))) char nvggl_extra_stubs[];
__attribute__((visibility("hidden"))) void nvggl_extra_enter(void);
void nvggl_extra_enter(void) { NVGGL_THUNK_ENTER(0); }
static void *(*p_dlsym)(void *, const char *);   /* NULL: extras off */
static void *(*p_cfb_fp)(CFBundleRef, CFStringRef);
static void *extra_lookup(const char *name)
{
    pthread_mutex_lock(&g_ext_lock);
    const int i = nvggl_extra_find(&g_extra, name);
    pthread_mutex_unlock(&g_ext_lock);
    return i < 0 ? NULL : nvggl_extra_stubs + 16 * i;
}
static void *extra_wrap(const char *name, void *real);   /* ours in front of NVIDIA's, for the names that need it */
/* g_ext_lock held (ext_list) */
static int extra_offer(const char *name)
{
    void *f = p_dlsym ? extra_wrap(name, (void *) nvg_egl_resolve(name)) : NULL;
    const int i = f ? nvggl_extra_add(&g_extra, name) : -1;
    if (i >= 0)
        nvggl_extra_fp[i] = f;
    return i >= 0;
}
static void *w_cfb_fp(CFBundleRef b, CFStringRef n)
{
    void *r = p_cfb_fp(b, n);
    char k[128];
    CFStringRef id = !r && b && n ? CFBundleGetIdentifier(b) : NULL;
    if (id && CFEqual(id, CFSTR("com.apple.opengl")) && CFStringGetCString(n, k, sizeof k, kCFStringEncodingASCII))
        r = extra_lookup(k);
    return r;
}
static void *w_dlsym(void *h, const char *n)
{
    if ((intptr_t) h <= 0 || !n)   /* RTLD_NEXT/SELF/... depend on who calls: keep the caller */
        __attribute__((musttail)) return p_dlsym(h, n);
    void *r = p_dlsym(h, n);
    if (r && r == (void *) p_cfb_fp && !strcmp(n, "CFBundleGetFunctionPointerForName"))
        return (void *) w_cfb_fp;   /* LWJGL looks CFBundle's function up and calls it itself */
    if (!r && n[0] == 'g' && n[1] == 'l' && g_ogl && p_dlsym(h, "glGetString") == p_dlsym(g_ogl, "glGetString"))
        r = extra_lookup(n);
    return r;
}
static int ogl_exported(const char *name, size_t len)
{
    char k[128];
    if (len >= sizeof k)
        return 0;
    memcpy(k, name, len);
    k[len] = 0;
    return dlsym(g_ogl, k) != NULL || extra_offer(k);
}
static const struct nvggl_ext_list *ext_list(const struct nv_ctx *c)
{
    const int p = c->legacy != 0;
    pthread_mutex_lock(&g_ext_lock);
    if (!g_ext_made[p]) {
        g_ext_made[p] = 1;
        GLint n = 0, k = 0;
        gl_get_integerv(GL_NUM_EXTENSIONS, &n);
        const char **in = calloc((size_t) (n > 0 ? n : 1), sizeof *in);
        for (GLint i = 0; in && i < n; i++) {
            const char *e = (const char *) gl_get_stringi(GL_EXTENSIONS, (GLuint) i);
            if (e)
                in[k++] = e;
        }
        if (!g_ogl)
            g_ogl = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY | RTLD_NOLOAD);
        if (in && g_ogl && !nvggl_ext_build(&g_ext[p], in, k, nvggl_member_gl, NVGGL_MEMBERS, c->mine, ogl_exported))
            LOG("NVGGL NVIDIA %s extensions: %d of %d listed, %d left out for an entry point the app cannot get, %d unknown "
                "to gl.xml; e.g. %s", p ? "compatibility" : "core", g_ext[p].n, k, g_ext[p].dropped, g_ext[p].unknown,
                g_ext[p].why);
        else
            LOG("NVGGL NVIDIA FAIL %s extension list (%s): NVIDIA's own", p ? "compatibility" : "core",
                g_ogl ? "no memory" : "OpenGL.framework not loaded");
        free(in);
    }
    pthread_mutex_unlock(&g_ext_lock);
    return g_ext[p].all ? &g_ext[p] : NULL;
}
static const GLubyte *w_get_string(GLIContext ctx, GLenum name)
{
    NVGGL_THUNK_ENTER(ctx);
    const struct nv_ctx *c = t_cur;
    const struct nvggl_ext_list *L;
    if (name == GL_EXTENSIONS && c && c->legacy && (L = ext_list(c)))   /* a core context has no such string */
        return (const GLubyte *) L->all;
    return gl_get_string(name);
}
static const GLubyte *w_get_stringi(GLIContext ctx, GLenum name, GLuint i)
{
    NVGGL_THUNK_ENTER(ctx);
    const struct nv_ctx *c = t_cur;
    const struct nvggl_ext_list *L;
    if (name == GL_EXTENSIONS && c && (L = ext_list(c)))
        return i < (GLuint) L->n ? (const GLubyte *) L->v[i] : gl_get_stringi(name, 0xffffffffu);   /* NVIDIA's INVALID_VALUE */
    return gl_get_stringi(name, i);
}
static void w_get_integerv(GLIContext ctx, GLenum pname, GLint *v)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_get_integerv(pname, v);
    struct nv_ctx *c = t_cur;
    if (!c || !v)
        return;
    const struct nvggl_ext_list *L;
    if (pname == GL_NUM_EXTENSIONS && (L = ext_list(c))) {
        v[0] = L->n;
        return;
    }
    if ((pname == GL_DRAW_FRAMEBUFFER_BINDING || pname == GL_READ_FRAMEBUFFER_BINDING) && (GLuint) v[0] == c->fbo)
        v[0] = 0;
    else if ((pname == GL_DRAW_BUFFER || pname == GL_DRAW_BUFFER0) && c->draw_default && v[0] == GL_COLOR_ATTACHMENT0)
        v[0] = GL_BACK;
    else if (pname == GL_READ_BUFFER && c->read_default && v[0] == GL_COLOR_ATTACHMENT0)
        v[0] = GL_BACK;
}

static GLuint resolve_source(struct nv_ctx *c, GLbitfield mask);
/* the buffers a glReadPixels format reads */
static GLbitfield read_mask(GLenum format)
{
    switch (format) {
    case GL_DEPTH_COMPONENT:
        return GL_DEPTH_BUFFER_BIT;
    case GL_STENCIL_INDEX:
        return GL_STENCIL_BUFFER_BIT;
    case GL_DEPTH_STENCIL:
        return GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
    default:
        return GL_COLOR_BUFFER_BIT;
    }
}
static void w_read_pixels(GLIContext ctx, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *px)
{
    NVGGL_THUNK_ENTER(ctx);
    struct nv_ctx *c = t_cur;
    GLint rf = 0;
    if (c && c->samples > 1 && c->fbo) {   /* a multisampled framebuffer 0 reads resolved (color, depth or stencil) */
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &rf);
        GLuint src;
        if ((GLuint) rf == c->fbo && (src = resolve_source(c, read_mask(format)))) {
            gl_bind_fb(GL_READ_FRAMEBUFFER, src);
            gl_read_pixels(x, y, w, h, format, type, px);
            gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) rf);
            return;
        }
    }
    gl_read_pixels(x, y, w, h, format, type, px);
}

/* ---- IOSurface textures (CGLTexImageIOSurface2D) in NVIDIA's contexts ----
 * Firefox's WebGL, Chromium-style compositors and most offscreen GL hand frames around as IOSurfaces bound to rectangle
 * or 2D textures. NVIDIA's GL samples and renders only optimally tiled images (GL-E2), so such a texture is an NVIDIA
 * texture of the surface's size plus a pixel buffer over the surface's video memory (vram_fd -> glImportMemoryFdEXT ->
 * glBufferStorageMemEXT, as the present does): the surface's pixels are copied in when it is defined and whenever
 * someone else changed it (its seed moved) before a bind, and copied out (then marked dirty for the kernel) at every
 * glFlush, glFinish and swap of a context that may have rendered into it (it was attached to a framebuffer). */
struct nv_iost {
    GLuint tex, mem, pbo;
    IOSurfaceRef surf;
    uint32_t id, plane, block, seed;
    GLenum target, fmt, type;
    int w, h, bpp, attached;
    size_t row;
    uint64_t bytes;
};
#define NVGGL_MAX_IOST 65536   /* IOSurface textures at once: no cap of our own; loops stop at g_niost */
static struct nv_iost g_iost[NVGGL_MAX_IOST];
static int g_niost;
static CGLError (*p_cgl_tex_iosurface)(CGLContextObj, GLenum, GLenum, GLsizei, GLsizei, GLenum, GLenum, IOSurfaceRef, GLuint);

static struct nv_iost *iost_find(GLuint tex)
{
    for (int i = 0; i < g_niost; i++)
        if (g_iost[i].tex == tex && g_iost[i].surf)
            return &g_iost[i];
    return NULL;
}
static void iost_drop(struct nv_iost *t)
{
    if (t->pbo)
        gl_delete_buffers(1, &t->pbo);
    if (t->mem)
        gl_delete_mem(1, &t->mem);
    if (t->surf)
        CFRelease(t->surf);
    memset(t, 0, sizeof *t);
}
/* the sized format NVIDIA stores, and bytes per pixel of the surface, for the (internal, format, type) CGL got */
static GLenum iost_sized(GLenum internal, GLenum format, GLenum type, int *bpp)
{
    if (format == GL_BGRA && (type == GL_UNSIGNED_INT_8_8_8_8_REV || type == GL_UNSIGNED_BYTE) &&
        (internal == GL_RGBA || internal == GL_RGBA8 || internal == GL_RGB || internal == GL_RGB8 || internal == GL_SRGB8_ALPHA8))
        return *bpp = 4, internal == GL_SRGB8_ALPHA8 ? GL_SRGB8_ALPHA8 : GL_RGBA8;
    if (format == GL_RGBA && type == GL_UNSIGNED_BYTE && (internal == GL_RGBA || internal == GL_RGBA8))
        return *bpp = 4, GL_RGBA8;
    if (format == GL_BGRA && type == GL_UNSIGNED_INT_2_10_10_10_REV && (internal == GL_RGB10_A2 || internal == GL_RGBA))
        return *bpp = 4, GL_RGB10_A2;
    if (format == GL_RGBA && type == GL_HALF_FLOAT && (internal == GL_RGBA16F || internal == GL_RGBA))
        return *bpp = 8, GL_RGBA16F;
    if (format == GL_RGBA && type == GL_FLOAT && (internal == GL_RGBA32F || internal == GL_RGBA))
        return *bpp = 16, GL_RGBA32F;
    if (format == GL_RED && type == GL_UNSIGNED_BYTE && (internal == GL_R8 || internal == GL_RED))
        return *bpp = 1, GL_R8;
    if (format == GL_RG && type == GL_UNSIGNED_BYTE && (internal == GL_RG8 || internal == GL_RG))
        return *bpp = 2, GL_RG8;
    if (format == GL_RED && type == GL_UNSIGNED_SHORT && (internal == GL_R16 || internal == GL_RED))
        return *bpp = 2, GL_R16;
    if (format == GL_RG && type == GL_UNSIGNED_SHORT && (internal == GL_RG16 || internal == GL_RG))
        return *bpp = 4, GL_RG16;
    return 0;
}
static GLenum binding_of(GLenum target)
{
    return target == GL_TEXTURE_RECTANGLE ? GL_TEXTURE_BINDING_RECTANGLE : GL_TEXTURE_BINDING_2D;
}
/* Our own pixel transfers (present, IOSurface textures) run in the app's NVIDIA context, so the app's pixel store and,
 * in a compatibility profile, its pixel transfer state apply to them: an app's GL_PACK_SWAP_BYTES, skip or alignment,
 * a bound pack/unpack buffer or a scale/bias/map would rewrite or misplace the frame, and pushes NVIDIA's pixel path
 * off the GPU copy (K1 15-dic: Chess crashed in eglcore's memcpy of the whole present buffer from address 0). Each
 * transfer runs with GL's defaults plus its own row length and buffer, and puts the app's state back. */
#ifndef GL_MAP_COLOR
#define GL_MAP_COLOR 0x0D10
#endif
struct px_state {
    int pack, legacy;
    GLint buf, v[8], map;
    GLfloat sb[8];
};
static const GLenum px_pack[8] = { GL_PACK_ROW_LENGTH, GL_PACK_ALIGNMENT, GL_PACK_SKIP_PIXELS, GL_PACK_SKIP_ROWS,
                                   GL_PACK_SWAP_BYTES, GL_PACK_LSB_FIRST, GL_PACK_IMAGE_HEIGHT, GL_PACK_SKIP_IMAGES };
static const GLenum px_unpack[8] = { GL_UNPACK_ROW_LENGTH, GL_UNPACK_ALIGNMENT, GL_UNPACK_SKIP_PIXELS,
                                     GL_UNPACK_SKIP_ROWS, GL_UNPACK_SWAP_BYTES, GL_UNPACK_LSB_FIRST,
                                     GL_UNPACK_IMAGE_HEIGHT, GL_UNPACK_SKIP_IMAGES };
static const GLint px_default[8] = { 0, 4, 0, 0, 0, 0, 0, 0 };
static const GLenum px_scale_bias[8] = { 0x0D14, 0x0D15, 0x0D18, 0x0D19, 0x0D1A, 0x0D1B, 0x0D1C, 0x0D1D };
static void px_begin(struct px_state *s, int pack, GLuint buf, GLint row_length)
{
    const GLenum *n = pack ? px_pack : px_unpack;
    s->pack = pack;
    s->legacy = t_cur && t_cur->legacy && gl_pixel_transferf && gl_pixel_transferi && gl_get_floatv;
    gl_get_integerv(pack ? GL_PIXEL_PACK_BUFFER_BINDING : GL_PIXEL_UNPACK_BUFFER_BINDING, &s->buf);
    for (int i = 0; i < 8; i++) {
        gl_get_integerv(n[i], &s->v[i]);
        const GLint want = i ? px_default[i] : row_length;
        if (s->v[i] != want)
            gl_pixel_storei(n[i], want);
    }
    gl_bind_buffer(pack ? GL_PIXEL_PACK_BUFFER : GL_PIXEL_UNPACK_BUFFER, buf);
    if (!s->legacy)
        return;
    gl_get_integerv(GL_MAP_COLOR, &s->map);
    if (s->map)
        gl_pixel_transferi(GL_MAP_COLOR, 0);
    for (int i = 0; i < 8; i++) {
        gl_get_floatv(px_scale_bias[i], &s->sb[i]);
        const GLfloat want = i & 1 ? 0.0f : 1.0f;   /* scale 1, bias 0 */
        if (s->sb[i] != want)
            gl_pixel_transferf(px_scale_bias[i], want);
    }
}
static void px_end(const struct px_state *s, GLint row_length)
{
    const GLenum *n = s->pack ? px_pack : px_unpack;
    for (int i = 0; i < 8; i++)
        if (s->v[i] != (i ? px_default[i] : row_length))
            gl_pixel_storei(n[i], s->v[i]);
    gl_bind_buffer(s->pack ? GL_PIXEL_PACK_BUFFER : GL_PIXEL_UNPACK_BUFFER, (GLuint) s->buf);
    if (!s->legacy)
        return;
    if (s->map)
        gl_pixel_transferi(GL_MAP_COLOR, s->map);
    for (int i = 0; i < 8; i++)
        if (s->sb[i] != (i & 1 ? 0.0f : 1.0f))
            gl_pixel_transferf(px_scale_bias[i], s->sb[i]);
}

/* surface -> texture (bound to t->target); NVIDIA's context current */
static int iost_copy_in(struct nv_iost *t)
{
    uint32_t st = UINT32_MAX;
    if (g_se.refresh(t->id, t->plane, t->bytes, &st, &t->block) || st)
        return 0;
    struct px_state ps;
    const GLint rl = (GLint) (t->row / (size_t) t->bpp);
    px_begin(&ps, 0, t->pbo, rl);
    gl_pixel_storei(GL_UNPACK_ALIGNMENT, 1);
    gl_tex_sub_image2d(t->target, 0, 0, 0, t->w, t->h, t->fmt, t->type, NULL);
    gl_pixel_storei(GL_UNPACK_ALIGNMENT, 4);
    px_end(&ps, rl);
    t->seed = IOSurfaceGetSeed(t->surf);
    return 1;
}
/* texture -> surface for every attached IOSurface texture (c's context current), then one glFinish and the kernel's
 * dirty marks; returns how many were written */
static int iost_copy_out(struct nv_ctx *c, const char *why)
{
    int n = 0, any = 0;
    for (int i = 0; i < g_niost; i++)
        any |= g_iost[i].surf && g_iost[i].attached;
    if (!any)
        return 0;
    GLint rf = 0;
    struct px_state ps;
    gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &rf);
    px_begin(&ps, 1, 0, 0);
    if (!c->cfbo)
        gl_gen_fb(1, &c->cfbo);
    gl_bind_fb(GL_READ_FRAMEBUFFER, c->cfbo);
    gl_pixel_storei(GL_PACK_ALIGNMENT, 1);
    for (int i = 0; i < g_niost; i++) {
        struct nv_iost *t = &g_iost[i];
        if (!t->surf || !t->attached)
            continue;
        if (IOSurfaceGetSeed(t->surf) != t->seed) {   /* someone else wrote it since: theirs wins, read it in */
            GLint bound = 0;
            gl_get_integerv(binding_of(t->target), &bound);
            gl_bind_texture(t->target, t->tex);
            iost_copy_in(t);
            gl_bind_texture(t->target, (GLuint) bound);
            continue;
        }
        gl_fb_tex2d(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t->target, t->tex, 0);
        if (gl_check_fb(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            continue;
        gl_bind_buffer(GL_PIXEL_PACK_BUFFER, t->pbo);
        gl_pixel_storei(GL_PACK_ROW_LENGTH, (GLint) (t->row / (size_t) t->bpp));
        gl_read_pixels(0, 0, t->w, t->h, t->fmt, t->type, NULL);
        t->attached = 2;   /* written now: marked dirty after the finish */
        n++;
    }
    gl_fb_tex2d(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    gl_pixel_storei(GL_PACK_ROW_LENGTH, 0);
    gl_pixel_storei(GL_PACK_ALIGNMENT, 4);
    px_end(&ps, 0);
    gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) rf);
    if (!n)
        return 0;
    gl_finish();
    GLenum e = gl_get_error();
    static int logged;
    for (int i = 0; i < g_niost; i++) {
        struct nv_iost *t = &g_iost[i];
        if (t->attached != 2)
            continue;
        uint32_t st = UINT32_MAX;
        int r = g_se.dirty(t->id, t->plane, t->block, &st);
        t->attached = 1;
        t->seed = IOSurfaceGetSeed(t->surf);
        if ((r || st || e) && logged++ < 8)
            LOG("NVGGL NVIDIA IOSurface %u out at %s: error 0x%x, kernel %d/%u", t->id, why, e, r, st);
    }
    return n;
}
/* CGLTexImageIOSurface2D, rebound in the app's images (iost_rebind): Apple's for Apple's contexts */

/* NVGA 0.6.43 (ABI 1.6): the row pitch of an IOSurface plane's video memory. NVGA gives a plane whose rows are not a
 * multiple of 128 bytes (IOSurface aligns them to 64) video memory of the driver's rows, rounded up to 128, and converts
 * them at each copy; the pixel buffer over that memory then has those rows. Asked of NVGA's SURF_STATE on this
 * process's own NVGA_UC_CONTROL connection (opened once and never closed: a close revokes the task's grants); a kext
 * before 1.6 (it refuses the 64-byte record) keeps the IOSurface's rows. */
static size_t gl_vram_row(uint32_t surface, uint32_t plane, size_t row)
{
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static io_connect_t conn;
    static int state;   /* 0 not tried, 1 open, -1 none or a kext before ABI 1.6 */
    pthread_mutex_lock(&mu);
    if (!state) {
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        state = s && IOServiceOpen(s, mach_task_self(), NVGA_UC_CONTROL, &conn) == KERN_SUCCESS ? 1 : -1;
        if (s) IOObjectRelease(s);
    }
    struct nvga_surf_state st;
    memset(&st, 0, sizeof st);
    st.surface = surface; st.plane = plane; st.status = UINT32_MAX;
    size_t n = sizeof st;
    if (state == 1 && IOConnectCallStructMethod(conn, NVGA_SEL_SURF_STATE, &st, sizeof st, &st, &n) != KERN_SUCCESS)
        state = -1;
    pthread_mutex_unlock(&mu);
    if (state == 1 && n == sizeof st && (st.status == NVGA_ST_OK || st.status == NVGA_ST_NO_SURFACE) && st.pitch_valid &&
        st.pitch >= row && st.pitch - row < 128u)
        return st.pitch;
    return row;
}

static CGLError w_tex_iosurface(CGLContextObj ctx, GLenum target, GLenum internal, GLsizei w, GLsizei h, GLenum format,
                                GLenum type, IOSurfaceRef surf, GLuint plane)
{
    struct nv_ctx *c = NULL;
    if (!t_busy) {
        pthread_mutex_lock(&g_lock);
        c = ctx ? find(ctx) : NULL;
        if (c && (c->failed || c->rend != ctx->rend))
            c = NULL;
        pthread_mutex_unlock(&g_lock);
    }
    if (!c)
        return p_cgl_tex_iosurface ? p_cgl_tex_iosurface(ctx, target, internal, w, h, format, type, surf, plane) : kCGLBadContext;
    static int logged;
    int bpp = 0;
    GLenum sized = iost_sized(internal, format, type, &bpp);
    const char *why = NULL;
    CGLError ret = kCGLNoError;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    if (!g_have_se)
        why = "no surface entry", ret = kCGLBadState;
    else if (!surf || w <= 0 || h <= 0 || (target != GL_TEXTURE_RECTANGLE && target != GL_TEXTURE_2D))
        why = "target or size", ret = kCGLBadValue;
    else if (!sized)
        why = "format", ret = kCGLBadValue;
    else if (t_cur != c && !current(c))
        why = "make current", ret = kCGLBadContext;
    GLint tex = 0;
    if (!why) {
        gl_get_integerv(binding_of(target), &tex);
        if (!tex)
            why = "no texture bound", ret = kCGLBadState;
    }
    struct nv_iost *t = NULL;
    int fd = -1;
    if (!why) {
        if ((t = iost_find((GLuint) tex)))
            iost_drop(t);
        else {
            for (int i = 0; i < g_niost && !t; i++)
                if (!g_iost[i].surf)
                    t = &g_iost[i];
            if (!t && g_niost < NVGGL_MAX_IOST)
                t = &g_iost[g_niost++];
        }
        if (!t)
            why = "too many IOSurface textures", ret = kCGLBadAlloc;
    }
    if (!why) {
        memset(t, 0, sizeof *t);
        t->tex = (GLuint) tex, t->target = target, t->fmt = format, t->type = type, t->w = w, t->h = h, t->bpp = bpp;
        t->plane = plane, t->id = IOSurfaceGetID(surf);
        t->row = IOSurfaceGetPlaneCount(surf) ? IOSurfaceGetBytesPerRowOfPlane(surf, plane) : IOSurfaceGetBytesPerRow(surf);
        t->row = gl_vram_row(t->id, plane, t->row);   /* NVGA 0.6.43: the rows of the plane's video memory */
        t->bytes = ((uint64_t) t->row * (uint64_t) h + 4095) & ~(uint64_t) 4095;
        if (!t->row || t->row % (size_t) bpp || t->row / (size_t) bpp < (size_t) w)
            why = "row pitch", ret = kCGLBadValue;
        else if ((fd = g_se.vram_fd(t->id, plane, t->bytes)) < 0)
            why = "vram_fd", ret = kCGLBadAlloc;
    }
    if (!why) {
        while (gl_get_error())
            ;
        gl_create_mem(1, &t->mem);
        gl_import_fd(t->mem, t->bytes, 0x9586 /* HANDLE_TYPE_OPAQUE_FD */, fd);   /* GL owns fd from here */
        GLint prev = 0;
        gl_get_integerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prev);
        gl_gen_buffers(1, &t->pbo);
        gl_bind_buffer(GL_PIXEL_UNPACK_BUFFER, t->pbo);
        gl_buffer_storage_mem(GL_PIXEL_UNPACK_BUFFER, (ptrdiff_t) t->bytes, t->mem, 0);
        gl_bind_buffer(GL_PIXEL_UNPACK_BUFFER, (GLuint) prev);
        gl_tex_image2d(target, 0, (GLint) sized, w, h, 0, format, type, NULL);
        GLenum e = gl_get_error();
        if (e)
            why = "import or storage", ret = kCGLBadAlloc;
        else {
            t->surf = (IOSurfaceRef) CFRetain(surf);
            if (!iost_copy_in(t))
                why = "refresh", ret = kCGLBadAlloc;
        }
        if (why)
            iost_drop(t);
    }
    if (logged++ < 8 || why)
        LOG("NVGGL NVIDIA IOSurface %u plane %u -> texture %d (0x%x) %dx%d fmt 0x%x/0x%x/0x%x: %s", surf ? IOSurfaceGetID(surf) : 0,
            plane, (int) tex, target, w, h, internal, format, type, why ? why : "ok");
    pthread_mutex_unlock(&g_lock);
    t_busy = 0;
    return ret;
}
static void w_bind_texture(GLIContext ctx, GLenum target, GLuint tex)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_bind_texture(target, tex);
    if (!g_niost || !tex)
        return;
    pthread_mutex_lock(&g_lock);
    struct nv_iost *t = iost_find(tex);
    if (t && t->target == target && IOSurfaceGetSeed(t->surf) != t->seed)
        iost_copy_in(t);   /* someone else wrote the surface since we last read or wrote it */
    pthread_mutex_unlock(&g_lock);
}
static void w_delete_textures(GLIContext ctx, GLsizei n, const GLuint *texs)
{
    NVGGL_THUNK_ENTER(ctx);
    pthread_mutex_lock(&g_lock);
    for (GLsizei i = 0; g_niost && texs && i < n; i++) {
        struct nv_iost *t = iost_find(texs[i]);
        if (t)
            iost_drop(t);
    }
    pthread_mutex_unlock(&g_lock);
    gl_delete_textures(n, texs);
}
static void w_fb_tex2d(GLIContext ctx, GLenum target, GLenum att, GLenum textarget, GLuint tex, GLint level)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_fb_tex2d(target, att, textarget, tex, level);
    struct nv_iost *t = g_niost && tex ? iost_find(tex) : NULL;
    if (t)
        t->attached = 1;
}
/* ---- unexported entry points that name framebuffer 0 (ours, c->fbo) or bind textures past w_bind_texture: DSA and
 * multi-bind, reached through nvggl_extra's stubs (NVIDIA's context already current) ---- */
static void (*r_named_draw_buffer)(GLuint, GLenum);
static void (*r_named_draw_buffers)(GLuint, GLsizei, const GLenum *);
static void (*r_named_read_buffer)(GLuint, GLenum);
static void (*r_blit_named)(GLuint, GLuint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static GLenum (*r_check_named)(GLuint, GLenum);
static void (*r_clear_named_iv)(GLuint, GLenum, GLint, const GLint *);
static void (*r_clear_named_uiv)(GLuint, GLenum, GLint, const GLuint *);
static void (*r_clear_named_fv)(GLuint, GLenum, GLint, const GLfloat *);
static void (*r_clear_named_fi)(GLuint, GLenum, GLint, GLfloat, GLint);
static void (*r_invalidate_named)(GLuint, GLsizei, const GLenum *);
static void (*r_invalidate_named_sub)(GLuint, GLsizei, const GLenum *, GLint, GLint, GLsizei, GLsizei);
static void (*r_get_named_att)(GLuint, GLenum, GLenum, GLint *);
static void (*r_get_named_param)(GLuint, GLenum, GLint *);
static void (*r_named_texture)(GLuint, GLenum, GLuint, GLint);
static void (*r_named_texture_layer)(GLuint, GLenum, GLuint, GLint, GLint);
static void (*r_bind_texture_unit)(GLuint, GLuint);
static void (*r_bind_textures)(GLuint, GLsizei, const GLuint *);
/* the app's framebuffer name -> NVIDIA's */
static GLuint named(GLuint fb) { return !fb && t_cur ? t_cur->fbo : fb; }
static void x_named_draw_buffer(GLuint fb, GLenum mode) { r_named_draw_buffer(named(fb), fb ? mode : map_buffer(mode)); }
static void x_named_read_buffer(GLuint fb, GLenum mode) { r_named_read_buffer(named(fb), fb ? mode : map_buffer(mode)); }
static void x_named_draw_buffers(GLuint fb, GLsizei n, const GLenum *bufs)
{
    GLenum m[16];
    if (fb || n <= 0 || n > 16) {
        r_named_draw_buffers(named(fb), n, bufs);
        return;
    }
    for (GLsizei i = 0; i < n; i++)
        m[i] = map_buffer(bufs[i]);
    r_named_draw_buffers(named(fb), n, m);
}
static void x_blit_named(GLuint rd, GLuint dr, GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1,
                         GLint dy1, GLbitfield mask, GLenum filter)
{
    GLuint src = named(rd);
    if (!rd && t_cur && t_cur->samples > 1) {   /* a multisampled framebuffer 0 reads resolved, as w_read_pixels */
        const GLuint res = resolve_source(t_cur, mask);
        if (res)
            src = res;
    }
    r_blit_named(src, named(dr), sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}
static GLenum x_check_named(GLuint fb, GLenum target) { return r_check_named(named(fb), target); }
static void x_clear_named_iv(GLuint fb, GLenum b, GLint i, const GLint *v) { r_clear_named_iv(named(fb), b, i, v); }
static void x_clear_named_uiv(GLuint fb, GLenum b, GLint i, const GLuint *v) { r_clear_named_uiv(named(fb), b, i, v); }
static void x_clear_named_fv(GLuint fb, GLenum b, GLint i, const GLfloat *v) { r_clear_named_fv(named(fb), b, i, v); }
static void x_clear_named_fi(GLuint fb, GLenum b, GLint i, GLfloat d, GLint s) { r_clear_named_fi(named(fb), b, i, d, s); }
/* invalidating framebuffer 0 is a hint, and its attachment names are not an FBO's: nothing to do */
static void x_invalidate_named(GLuint fb, GLsizei n, const GLenum *a)
{
    if (fb)
        r_invalidate_named(fb, n, a);
}
static void x_invalidate_named_sub(GLuint fb, GLsizei n, const GLenum *a, GLint x, GLint y, GLsizei w, GLsizei h)
{
    if (fb)
        r_invalidate_named_sub(fb, n, a, x, y, w, h);
}
static void x_get_named_att(GLuint fb, GLenum att, GLenum pname, GLint *v)
{
    if (!fb)
        att = att == GL_DEPTH ? GL_DEPTH_ATTACHMENT : att == GL_STENCIL ? GL_STENCIL_ATTACHMENT : map_buffer(att);
    r_get_named_att(named(fb), att, pname, v);
}
static void x_get_named_param(GLuint fb, GLenum pname, GLint *v)
{
    if (!fb && pname == GL_DOUBLEBUFFER && v)
        *v = 1;
    else
        r_get_named_param(named(fb), pname, v);
}
/* an IOSurface texture attached by name is copied out at flush and swap, as w_fb_tex2d's */
static void attached(GLuint tex)
{
    struct nv_iost *t = g_niost && tex ? iost_find(tex) : NULL;
    if (t)
        t->attached = 1;
}
static void x_named_texture(GLuint fb, GLenum att, GLuint tex, GLint level)
{
    r_named_texture(fb, att, tex, level);
    attached(tex);
}
static void x_named_texture_layer(GLuint fb, GLenum att, GLuint tex, GLint level, GLint layer)
{
    r_named_texture_layer(fb, att, tex, level, layer);
    attached(tex);
}
/* an IOSurface texture bound by name: read the surface in if someone else wrote it, leaving the active unit's binding */
static void bound_by_name(GLuint tex)
{
    if (!g_niost || !tex)
        return;
    pthread_mutex_lock(&g_lock);
    struct nv_iost *t = iost_find(tex);
    if (t && IOSurfaceGetSeed(t->surf) != t->seed) {
        GLint prev = 0;
        gl_get_integerv(t->target == GL_TEXTURE_RECTANGLE ? GL_TEXTURE_BINDING_RECTANGLE : GL_TEXTURE_BINDING_2D, &prev);
        gl_bind_texture(t->target, tex);
        iost_copy_in(t);
        gl_bind_texture(t->target, (GLuint) prev);
    }
    pthread_mutex_unlock(&g_lock);
}
static void x_bind_texture_unit(GLuint unit, GLuint tex)
{
    bound_by_name(tex);
    r_bind_texture_unit(unit, tex);
}
static void x_bind_textures(GLuint first, GLsizei n, const GLuint *texs)
{
    for (GLsizei i = 0; texs && i < n; i++)
        bound_by_name(texs[i]);
    r_bind_textures(first, n, texs);
}
static void *extra_wrap(const char *name, void *real)
{
    static const struct { const char *name; void *ours; void *real; } w[] = {
        { "glNamedFramebufferDrawBuffer", (void *) x_named_draw_buffer, &r_named_draw_buffer },
        { "glNamedFramebufferDrawBuffers", (void *) x_named_draw_buffers, &r_named_draw_buffers },
        { "glNamedFramebufferReadBuffer", (void *) x_named_read_buffer, &r_named_read_buffer },
        { "glBlitNamedFramebuffer", (void *) x_blit_named, &r_blit_named },
        { "glCheckNamedFramebufferStatus", (void *) x_check_named, &r_check_named },
        { "glClearNamedFramebufferiv", (void *) x_clear_named_iv, &r_clear_named_iv },
        { "glClearNamedFramebufferuiv", (void *) x_clear_named_uiv, &r_clear_named_uiv },
        { "glClearNamedFramebufferfv", (void *) x_clear_named_fv, &r_clear_named_fv },
        { "glClearNamedFramebufferfi", (void *) x_clear_named_fi, &r_clear_named_fi },
        { "glInvalidateNamedFramebufferData", (void *) x_invalidate_named, &r_invalidate_named },
        { "glInvalidateNamedFramebufferSubData", (void *) x_invalidate_named_sub, &r_invalidate_named_sub },
        { "glGetNamedFramebufferAttachmentParameteriv", (void *) x_get_named_att, &r_get_named_att },
        { "glGetNamedFramebufferParameteriv", (void *) x_get_named_param, &r_get_named_param },
        { "glNamedFramebufferTexture", (void *) x_named_texture, &r_named_texture },
        { "glNamedFramebufferTextureLayer", (void *) x_named_texture_layer, &r_named_texture_layer },
        { "glBindTextureUnit", (void *) x_bind_texture_unit, &r_bind_texture_unit },
        { "glBindTextures", (void *) x_bind_textures, &r_bind_textures },
    };
    for (size_t i = 0; real && i < sizeof w / sizeof w[0]; i++)
        if (!strcmp(name, w[i].name)) {
            *(void **) w[i].real = real;
            return w[i].ours;
        }
    return real;
}
static void w_flush(GLIContext ctx)
{
    NVGGL_THUNK_ENTER(ctx);
    if (t_cur && g_niost) {
        pthread_mutex_lock(&g_lock);
        iost_copy_out(t_cur, "glFlush");
        pthread_mutex_unlock(&g_lock);
    }
    gl_flush();
}
static void w_finish(GLIContext ctx)
{
    NVGGL_THUNK_ENTER(ctx);
    if (t_cur && g_niost) {
        pthread_mutex_lock(&g_lock);
        iost_copy_out(t_cur, "glFinish");
        pthread_mutex_unlock(&g_lock);
    }
    gl_finish();
}

/* Point the app's imports of CGLTexImageIOSurface2D at w_tex_iosurface: the symbol pointers (__got, __la_symbol_ptr)
 * of every image outside the shared cache, now and as images load. The shared cache's own (AppKit, WebKit) keep
 * Apple's: their contexts are Apple's. */
/* An app's context must be NVIDIA's from the moment it is first made current: what it creates before (textures,
 * framebuffers, programs, Firefox's whole WebGL backing) would otherwise live in Apple's context, and the first
 * gldUpdateDispatch comes only at the first draw (K1 15-dic, glff: 0x502 and an empty surface). So the app's own
 * CGLSetCurrentContext and -[NSOpenGLContext makeCurrentContext] decide it right after Apple's. */
EXPORT void nvggl_nv_after_update(const char *why_called);
static __thread int t_inner;   /* inside Apple's make current: its hooks decide nothing, the caller's frame will */
static CGLError (*p_cgl_set_current)(CGLContextObj);
static CGLError w_cgl_set_current(CGLContextObj ctx)
{
    t_inner++;
    CGLError r = p_cgl_set_current ? p_cgl_set_current(ctx) : kCGLBadContext;
    t_inner--;
    if (!r && ctx && !t_busy && !t_inner)
        nvggl_nv_after_update("CGLSetCurrentContext");
    return r;
}
static void (*p_nsgl_make_current)(id, SEL);
static void w_nsgl_make_current(id self, SEL cmd)
{
    t_inner++;
    p_nsgl_make_current(self, cmd);
    t_inner--;
    if (!t_busy && !t_inner && CGLGetCurrentContext())
        nvggl_nv_after_update("makeCurrentContext");
}
static void nsgl_swizzle(void)
{
    static int done;
    if (done)
        return;
    Class k = objc_getClass("NSOpenGLContext");
    Method m = k ? class_getInstanceMethod(k, sel_registerName("makeCurrentContext")) : NULL;
    if (!m)
        return;
    done = 1;
    *(IMP *) &p_nsgl_make_current = method_setImplementation(m, (IMP) w_nsgl_make_current);
    LOG("NVGGL NVIDIA -[NSOpenGLContext makeCurrentContext] now goes through NVGGL");
}
static const struct { const char *sym; void *to; void **orig; } g_rebinds[] = {
    { "_CGLTexImageIOSurface2D", (void *) w_tex_iosurface, (void **) &p_cgl_tex_iosurface },
    { "_CGLSetCurrentContext", (void *) w_cgl_set_current, (void **) &p_cgl_set_current },
    { "_dlsym", (void *) w_dlsym, (void **) &p_dlsym },
    { "_CFBundleGetFunctionPointerForName", (void *) w_cfb_fp, (void **) &p_cfb_fp },
};
static void rebind_image(const struct mach_header *mh, intptr_t slide)
{
    nsgl_swizzle();   /* AppKit may load after us */
    nvggl_vsync_install();
    const struct mach_header_64 *h = (const struct mach_header_64 *) mh;
    Dl_info self;
    if (h->magic != MH_MAGIC_64 || (h->flags & 0x80000000u /* MH_DYLIB_IN_CACHE */) ||
        (dladdr((const void *) rebind_image, &self) && self.dli_fbase == (const void *) mh))
        return;   /* the shared cache's images, and ours (our Apple-side calls stay Apple's) */
    const struct segment_command_64 *linkedit = NULL;
    const struct symtab_command *st = NULL;
    const struct dysymtab_command *dst = NULL;
    const struct load_command *lc = (const struct load_command *) (h + 1);
    for (uint32_t i = 0; i < h->ncmds; i++, lc = (const struct load_command *) ((const char *) lc + lc->cmdsize)) {
        if (lc->cmd == LC_SEGMENT_64 && !strcmp(((const struct segment_command_64 *) lc)->segname, "__LINKEDIT"))
            linkedit = (const struct segment_command_64 *) lc;
        else if (lc->cmd == LC_SYMTAB)
            st = (const struct symtab_command *) lc;
        else if (lc->cmd == LC_DYSYMTAB)
            dst = (const struct dysymtab_command *) lc;
    }
    if (!linkedit || !st || !dst || !dst->nindirectsyms)
        return;
    const uintptr_t base = (uintptr_t) slide + linkedit->vmaddr - linkedit->fileoff;
    const struct nlist_64 *syms = (const struct nlist_64 *) (base + st->symoff);
    const char *strs = (const char *) (base + st->stroff);
    const uint32_t *ind = (const uint32_t *) (base + dst->indirectsymoff);
    lc = (const struct load_command *) (h + 1);
    for (uint32_t i = 0; i < h->ncmds; i++, lc = (const struct load_command *) ((const char *) lc + lc->cmdsize)) {
        if (lc->cmd != LC_SEGMENT_64)
            continue;
        const struct segment_command_64 *seg = (const struct segment_command_64 *) lc;
        if (strncmp(seg->segname, "__DATA", 6) && strcmp(seg->segname, "__AUTH_CONST"))
            continue;
        const struct section_64 *sec = (const struct section_64 *) (seg + 1);
        for (uint32_t k = 0; k < seg->nsects; k++, sec++) {
            const uint32_t type = sec->flags & SECTION_TYPE;
            if (type != S_LAZY_SYMBOL_POINTERS && type != S_NON_LAZY_SYMBOL_POINTERS)
                continue;
            void **slots = (void **) ((uintptr_t) slide + sec->addr);
            for (uint64_t j = 0; j < sec->size / sizeof(void *); j++) {
                const uint32_t si = ind[sec->reserved1 + j];
                if (si & (INDIRECT_SYMBOL_ABS | INDIRECT_SYMBOL_LOCAL) || si >= st->nsyms)
                    continue;
                const char *nm = strs + syms[si].n_un.n_strx;
                void *to = NULL;
                for (size_t q = 0; q < sizeof g_rebinds / sizeof g_rebinds[0] && !to; q++)
                    if (!strcmp(nm, g_rebinds[q].sym) && *g_rebinds[q].orig)
                        to = g_rebinds[q].to;
                if (!to || slots[j] == to)
                    continue;
                vm_address_t pg = (vm_address_t) &slots[j] & ~(vm_address_t) (vm_page_size - 1);
                if (vm_protect(mach_task_self(), pg, vm_page_size, 0, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY))
                    continue;
                slots[j] = to;
                if (!strcmp(seg->segname, "__DATA_CONST") || !strcmp(seg->segname, "__AUTH_CONST"))
                    vm_protect(mach_task_self(), pg, vm_page_size, 0, VM_PROT_READ);
                Dl_info di;
                LOG("NVGGL NVIDIA %s of %s now goes through NVGGL", nm + 1, dladdr(mh, &di) && di.dli_fname ? di.dli_fname : "?");
            }
        }
    }
}
static void iost_rebind(void)
{
    *(void **) &p_cgl_tex_iosurface = dlsym(RTLD_DEFAULT, "CGLTexImageIOSurface2D");
    *(void **) &p_cgl_set_current = dlsym(RTLD_DEFAULT, "CGLSetCurrentContext");
    const char *extra = getenv("NVGGL_EXTRA");
    if (!extra || extra[0] != '0')
        p_dlsym = dlsym, p_cfb_fp = (void *(*)(CFBundleRef, CFStringRef)) CFBundleGetFunctionPointerForName;
    if (p_cgl_tex_iosurface || p_cgl_set_current || p_dlsym)
        _dyld_register_func_for_add_image(rebind_image);   /* runs for every image already loaded too */
}

/* ---- Apple's own GL extensions on NVIDIA's GL ----
 * NVIDIA's GL has no *_APPLE entry points, so those slots stayed Apple's and acted on Apple's (unused) context: a legacy
 * Mac app's vertex array objects, fences or element arrays went nowhere. Each is mapped to the NVIDIA (core) feature it
 * is a spelling of; hints are accepted as hints (texture/vertex array range, purgeable: nothing is purged, so every
 * object is retained), and APPLE_flush_buffer_range's explicit flushes are covered by NVIDIA flushing the whole range
 * at unmap (glMapBuffer mappings), which is what the extension's default does. */
static void (*gl_bind_vao)(GLuint);
static void (*gl_gen_vaos)(GLsizei, GLuint *);
static void (*gl_delete_vaos)(GLsizei, const GLuint *);
static GLboolean (*gl_is_vao)(GLuint);
static GLsync (*gl_fence_sync)(GLenum, GLbitfield);
static GLenum (*gl_client_wait)(GLsync, GLbitfield, uint64_t);
static void (*gl_delete_sync)(GLsync);
static void (*gl_draw_elements)(GLenum, GLsizei, GLenum, const void *);
static void (*gl_draw_range_elements)(GLenum, GLuint, GLuint, GLsizei, GLenum, const void *);
static __thread GLenum t_elem_type;
static __thread const char *t_elem_ptr;
/* APPLE fence names -> NVIDIA sync objects (names shared by the process, as its contexts share objects) */
static struct { GLuint name; GLsync sync; } *g_fence;
static int g_nfence, g_cfence;
static GLuint g_next_fence = 1;
static int fence_at(GLuint name)
{
    for (int i = 0; i < g_nfence; i++)
        if (g_fence[i].name == name)
            return i;
    return -1;
}
static void a_gen_fences(GLIContext ctx, GLsizei n, GLuint *f)
{
    NVGGL_THUNK_ENTER(ctx);
    pthread_mutex_lock(&g_lock);
    for (GLsizei i = 0; f && i < n; i++) {
        if (g_nfence == g_cfence) {
            int nc = g_cfence ? g_cfence * 2 : 64;
            void *m = realloc(g_fence, (size_t) nc * sizeof *g_fence);
            if (!m)
                break;
            g_fence = m, g_cfence = nc;
        }
        g_fence[g_nfence].name = g_next_fence++, g_fence[g_nfence].sync = NULL;
        f[i] = g_fence[g_nfence++].name;
    }
    pthread_mutex_unlock(&g_lock);
}
static void a_delete_fences(GLIContext ctx, GLsizei n, const GLuint *f)
{
    NVGGL_THUNK_ENTER(ctx);
    pthread_mutex_lock(&g_lock);
    for (GLsizei i = 0; f && i < n; i++) {
        int k = fence_at(f[i]);
        if (k < 0)
            continue;
        if (g_fence[k].sync)
            gl_delete_sync(g_fence[k].sync);
        g_fence[k] = g_fence[--g_nfence];
    }
    pthread_mutex_unlock(&g_lock);
}
static void a_set_fence(GLIContext ctx, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    pthread_mutex_lock(&g_lock);
    int k = fence_at(name);
    if (k >= 0) {
        if (g_fence[k].sync)
            gl_delete_sync(g_fence[k].sync);
        g_fence[k].sync = gl_fence_sync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    }
    pthread_mutex_unlock(&g_lock);
}
static GLboolean a_is_fence(GLIContext ctx, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    pthread_mutex_lock(&g_lock);
    int k = fence_at(name);
    GLboolean r = k >= 0 && g_fence[k].sync;   /* a name becomes a fence when set */
    pthread_mutex_unlock(&g_lock);
    return r;
}
/* wait 0 (test) or until done (finish); a fence never set counts as done */
static GLboolean fence_wait(GLuint name, int finish)
{
    pthread_mutex_lock(&g_lock);
    int k = fence_at(name);
    GLsync s = k >= 0 ? g_fence[k].sync : NULL;
    pthread_mutex_unlock(&g_lock);
    if (!s)
        return GL_TRUE;
    GLenum r = gl_client_wait(s, GL_SYNC_FLUSH_COMMANDS_BIT, finish ? UINT64_MAX : 0);
    return r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED;
}
static GLboolean a_test_fence(GLIContext ctx, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    return fence_wait(name, 0);
}
static void a_finish_fence(GLIContext ctx, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    (void) fence_wait(name, 1);
}
#define NVGGL_FENCE_APPLE 0x8A0B
static GLboolean a_test_object(GLIContext ctx, GLenum object, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    if (object == NVGGL_FENCE_APPLE)
        return fence_wait(name, 0);
    gl_finish();   /* a texture's, buffer's, ... pending commands: all of them done is the exact answer */
    return GL_TRUE;
}
static void a_finish_object(GLIContext ctx, GLenum object, GLuint name)
{
    NVGGL_THUNK_ENTER(ctx);
    if (object == NVGGL_FENCE_APPLE)
        (void) fence_wait(name, 1);
    else
        gl_finish();
}
static void a_bind_vao(GLIContext ctx, GLuint id)
{
    NVGGL_THUNK_ENTER(ctx);
    if (id && !gl_is_vao(id)) {   /* APPLE_vertex_array_object creates on first bind; NVIDIA needs a generated name */
        static int logged;
        if (logged++ < 4)
            LOG("NVGGL NVIDIA glBindVertexArrayAPPLE(%u): name never generated, binding anyway (GL error if refused)", id);
    }
    gl_bind_vao(id);
}
static void a_gen_vaos(GLIContext ctx, GLsizei n, GLuint *ids)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_gen_vaos(n, ids);
}
static void a_delete_vaos(GLIContext ctx, GLsizei n, const GLuint *ids)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_delete_vaos(n, ids);
}
static GLboolean a_is_vao(GLIContext ctx, GLuint id)
{
    NVGGL_THUNK_ENTER(ctx);
    return gl_is_vao(id);
}
static void a_element_pointer(GLIContext ctx, GLenum type, const GLvoid *ptr)
{
    NVGGL_THUNK_ENTER(ctx);
    t_elem_type = type, t_elem_ptr = ptr;
}
static const void *elem_at(GLint first)
{
    const size_t sz = t_elem_type == GL_UNSIGNED_BYTE ? 1 : t_elem_type == GL_UNSIGNED_SHORT ? 2 : 4;
    return (const void *) ((uintptr_t) t_elem_ptr + (uintptr_t) ((ptrdiff_t) first * (ptrdiff_t) sz));   /* offset if a buffer */
}
static void a_draw_element_array(GLIContext ctx, GLenum mode, GLint first, GLsizei count)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_draw_elements(mode, count, t_elem_type, elem_at(first));
}
static void a_draw_range_element_array(GLIContext ctx, GLenum mode, GLuint start, GLuint end, GLint first, GLsizei count)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_draw_range_elements(mode, start, end, count, t_elem_type, elem_at(first));
}
static void a_multi_draw_element_array(GLIContext ctx, GLenum mode, const GLint *first, const GLsizei *count, GLsizei n)
{
    NVGGL_THUNK_ENTER(ctx);
    for (GLsizei i = 0; first && count && i < n; i++)
        gl_draw_elements(mode, count[i], t_elem_type, elem_at(first[i]));
}
static void a_multi_draw_range_element_array(GLIContext ctx, GLenum mode, GLuint start, GLuint end, const GLint *first,
                                             const GLsizei *count, GLsizei n)
{
    NVGGL_THUNK_ENTER(ctx);
    for (GLsizei i = 0; first && count && i < n; i++)
        gl_draw_range_elements(mode, start, end, count[i], t_elem_type, elem_at(first[i]));
}
static void a_flush_render(GLIContext ctx)
{
    w_flush(ctx);
}
static void a_finish_render(GLIContext ctx)
{
    w_finish(ctx);
}
static void a_hint_range(GLIContext ctx, GLsizei count, const GLvoid *p)
{
    (void) ctx, (void) count, (void) p;   /* vertex array range: client memory is read at draw time as always */
}
static void a_texture_range(GLIContext ctx, GLenum target, GLsizei length, const GLvoid *p)
{
    (void) ctx, (void) target, (void) length, (void) p;   /* a storage hint */
}
static void a_vertex_array_parameteri(GLIContext ctx, GLenum pname, GLint param)
{
    (void) ctx, (void) pname, (void) param;   /* storage hint of the vertex array range */
}
static void a_buffer_parameteri(GLIContext ctx, GLenum target, GLenum pname, GLint param)
{
    (void) ctx, (void) target, (void) pname, (void) param;   /* FLUSHING_UNMAP off: NVIDIA's unmap flushes it all */
}
static void a_flush_mapped(GLIContext ctx, GLenum target, GLintptr offset, GLsizeiptr size)
{
    (void) ctx, (void) target, (void) offset, (void) size;   /* covered by the whole-range flush at unmap */
}
static GLenum a_purgeable(GLIContext ctx, GLenum type, GLuint name, GLenum option)
{
    (void) ctx, (void) type, (void) name;
    return option;   /* GL_VOLATILE_APPLE / GL_RELEASED_APPLE as asked: nothing is ever purged */
}
static GLenum a_unpurgeable(GLIContext ctx, GLenum type, GLuint name, GLenum option)
{
    (void) ctx, (void) type, (void) name, (void) option;
    return 0x8A1B;   /* GL_RETAINED_APPLE: the contents are intact */
}
static void a_get_object_parameteriv(GLIContext ctx, GLenum type, GLuint name, GLenum pname, GLint *v)
{
    (void) ctx, (void) type, (void) name;
    if (v && pname == 0x8A1D /* GL_PURGEABLE_APPLE */)
        v[0] = GL_FALSE;
}
/* GL_ATI_separate_stencil: one call sets both faces' functions with one reference and mask (NVIDIA: GL 2.0's) */
static void (*gl_stencil_func_sep)(GLenum, GLenum, GLint, GLuint);
static void a_stencil_func_separate_ati(GLIContext ctx, GLenum frontfunc, GLenum backfunc, GLint ref, GLuint mask)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_stencil_func_sep(GL_FRONT, frontfunc, ref, mask);
    gl_stencil_func_sep(GL_BACK, backfunc, ref, mask);
}
/* GL_EXT_transform_feedback's BindBufferOffset: NVIDIA has it as GL_NV_transform_feedback's, same arguments */
static void (*gl_bind_buffer_offset)(GLenum, GLuint, GLuint, GLintptr);
static void a_bind_buffer_offset(GLIContext ctx, GLenum target, GLuint index, GLuint buffer, GLintptr offset)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_bind_buffer_offset(target, index, buffer, offset);
}
/* GL_EXT_debug_marker on GL_KHR_debug (NVIDIA's): length 0 is a NUL-terminated marker there, negative here; a pop with
 * no group pushed does nothing there, a STACK_UNDERFLOW here, so it pops only a pushed group */
static void (*gl_debug_insert)(GLenum, GLenum, GLuint, GLenum, GLsizei, const GLchar *);
static void (*gl_push_debug)(GLenum, GLuint, GLsizei, const GLchar *);
static void (*gl_pop_debug)(void);
static void a_insert_event_marker(GLIContext ctx, GLsizei length, const GLchar *marker)
{
    NVGGL_THUNK_ENTER(ctx);
    if (marker)
        gl_debug_insert(0x824A /* SOURCE_APPLICATION */, 0x8268 /* TYPE_MARKER */, 0, 0x826B /* SEVERITY_NOTIFICATION */,
                        length > 0 ? length : -1, marker);
}
static void a_push_group_marker(GLIContext ctx, GLsizei length, const GLchar *marker)
{
    NVGGL_THUNK_ENTER(ctx);
    gl_push_debug(0x824A, 0, marker ? (length > 0 ? length : -1) : 0, marker ? marker : "");
}
static void a_pop_group_marker(GLIContext ctx)
{
    NVGGL_THUNK_ENTER(ctx);
    GLint depth = 0;
    gl_get_integerv(0x826D /* DEBUG_GROUP_STACK_DEPTH */, &depth);
    if (depth > 1)
        gl_pop_debug();
}
/* the APPLE slots NVIDIA left to Apple get the adapters; returns how many */
static int apple_ext_fill(GLIFunctionDispatch *d, const GLIFunctionDispatch *apple)
{
    static int resolved;
    if (!resolved) {
        *(void **) &gl_bind_vao = (void *) nvg_egl_resolve("glBindVertexArray");
        *(void **) &gl_gen_vaos = (void *) nvg_egl_resolve("glGenVertexArrays");
        *(void **) &gl_delete_vaos = (void *) nvg_egl_resolve("glDeleteVertexArrays");
        *(void **) &gl_is_vao = (void *) nvg_egl_resolve("glIsVertexArray");
        *(void **) &gl_fence_sync = (void *) nvg_egl_resolve("glFenceSync");
        *(void **) &gl_client_wait = (void *) nvg_egl_resolve("glClientWaitSync");
        *(void **) &gl_delete_sync = (void *) nvg_egl_resolve("glDeleteSync");
        *(void **) &gl_draw_elements = (void *) nvg_egl_resolve("glDrawElements");
        *(void **) &gl_draw_range_elements = (void *) nvg_egl_resolve("glDrawRangeElements");
        *(void **) &gl_stencil_func_sep = (void *) nvg_egl_resolve("glStencilFuncSeparate");
        if (!(*(void **) &gl_bind_buffer_offset = (void *) nvg_egl_resolve("glBindBufferOffsetEXT")))
            *(void **) &gl_bind_buffer_offset = (void *) nvg_egl_resolve("glBindBufferOffsetNV");
        *(void **) &gl_debug_insert = (void *) nvg_egl_resolve("glDebugMessageInsert");
        *(void **) &gl_push_debug = (void *) nvg_egl_resolve("glPushDebugGroup");
        *(void **) &gl_pop_debug = (void *) nvg_egl_resolve("glPopDebugGroup");
        resolved = 1;
    }
    int n = 0;
#define A(slot, fn, need)                                                                                              \
    if ((need) && d->slot == apple->slot)                                                                              \
        d->slot = fn, n++;
    A(gen_fences_APPLE, a_gen_fences, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(delete_fences_APPLE, a_delete_fences, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(set_fence_APPLE, a_set_fence, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(is_fence_APPLE, a_is_fence, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(test_fence_APPLE, a_test_fence, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(finish_fence_APPLE, a_finish_fence, gl_fence_sync && gl_client_wait && gl_delete_sync)
    A(test_object_APPLE, a_test_object, gl_fence_sync && gl_client_wait && gl_delete_sync && gl_finish)
    A(finish_object_APPLE, a_finish_object, gl_fence_sync && gl_client_wait && gl_delete_sync && gl_finish)
    A(bind_vertex_array_EXT, a_bind_vao, gl_bind_vao && gl_is_vao)
    A(gen_vertex_arrays_EXT, a_gen_vaos, gl_gen_vaos)
    A(delete_vertex_arrays_EXT, a_delete_vaos, gl_delete_vaos)
    A(is_vertex_array_EXT, a_is_vao, gl_is_vao)
    A(element_pointer_APPLE, a_element_pointer, gl_draw_elements && gl_draw_range_elements)
    A(draw_element_array_APPLE, a_draw_element_array, gl_draw_elements)
    A(draw_range_element_array_APPLE, a_draw_range_element_array, gl_draw_range_elements)
    A(multi_draw_element_array_APPLE, a_multi_draw_element_array, gl_draw_elements)
    A(multi_draw_range_element_array_APPLE, a_multi_draw_range_element_array, gl_draw_range_elements)
    A(flush_render_APPLE, a_flush_render, gl_flush)
    A(finish_render_APPLE, a_finish_render, gl_finish)
    A(vertex_array_range_EXT, a_hint_range, 1)
    A(flush_vertex_array_range_EXT, a_hint_range, 1)
    A(texture_range_APPLE, a_texture_range, 1)
    A(vertex_array_parameteri_EXT, a_vertex_array_parameteri, 1)
    A(buffer_parameteri_APPLE, a_buffer_parameteri, 1)
    A(flush_mapped_buffer_range_APPLE, a_flush_mapped, 1)
    A(object_purgeable_APPLE, a_purgeable, 1)
    A(object_unpurgeable_APPLE, a_unpurgeable, 1)
    A(get_object_parameteriv_APPLE, a_get_object_parameteriv, 1)
    A(stencil_func_separate_ATI, a_stencil_func_separate_ati, gl_stencil_func_sep)
    A(bind_buffer_offset_EXT, a_bind_buffer_offset, gl_bind_buffer_offset)
    A(insert_event_marker_EXT, a_insert_event_marker, gl_debug_insert)
    A(push_group_marker_EXT, a_push_group_marker, gl_push_debug && gl_pop_debug)
    A(pop_group_marker_EXT, a_pop_group_marker, gl_push_debug && gl_pop_debug)
#undef A
    return n;
}
/* what is still Apple's in an NVIDIA table, once per process (to see what apps could miss) */
static void log_unserved(const GLIFunctionDispatch *d, const GLIFunctionDispatch *apple)
{
    static int done;
    if (done++)
        return;
    char line[1600];
    size_t o = 0;
    int n = 0;
    void *const *a = (void *const *) apple, *const *x = (void *const *) d;
    line[0] = 0;
    for (size_t i = 0; i < SLOTS && i < NVGGL_MEMBERS; i++)
        if (x[i] == a[i] && a[i]) {
            n++;
            if (o < sizeof line - 64)
                o += (size_t) snprintf(line + o, sizeof line - o, " %s", nvggl_member_names[i]);
        }
    LOG("NVGGL NVIDIA %d slots still Apple's:%s", n, line);
}

/* A context first seen without a drawable (gldUpdateDispatch) is the app's offscreen context, NVIDIA's, when the code
 * that made it current is the app's own: the first frame below CGL/GLEngine (and at most a few AppKit/objc frames, as
 * -[NSOpenGLContext makeCurrentContext], which Firefox uses) lies in an image outside the shared cache (the app, its
 * frameworks: libxul, Qt, SDL). No AppKit frame is passed: K1 15-dic, Chess's window went grey once AppKit's own surface
 * context (made current from AppKit code that Chess's flushBuffer called) counted as the app's; -[NSOpenGLContext
 * makeCurrentContext] is decided from its own caller instead (w_nsgl_make_current). A system framework's context (AppKit's layer surface, which composites a layer-backed
 * NSOpenGLView at flush; CoreImage, WebKit, AVFoundation) stays Apple's. The first decisions are logged with stacks. */
static int in_cache(const void *base)
{
    return base && ((const struct mach_header_64 *) base)->magic == MH_MAGIC_64 &&
           (((const struct mach_header_64 *) base)->flags & 0x80000000u);
}
static int gl_image(const char *f)
{
    static const char *const gl[] = { "/OpenGL.framework/", "/GLEngine", "/libGL.dylib", "/libGLU.dylib", "/libGLImage.dylib",
                                      "/AppleMetalOpenGLRenderer", "NVGGL", "libnvggl_nv", "/libdyld.dylib",
                                      "/libsystem_", "/libdispatch.dylib" };
    for (size_t i = 0; i < sizeof gl / sizeof gl[0]; i++)
        if (strstr(f, gl[i]))
            return 1;
    return 0;
}
static int apps_offscreen_context(int log)
{
    void *fr[48];
    int n = backtrace(fr, 48), app = 0, passed = 0, decided = 0;
    const char *by = "no caller";
    char line[1000];
    size_t o = 0;
    line[0] = 0;
    for (int i = 1; i < n; i++) {
        Dl_info di;
        if (!dladdr(fr[i], &di) || !di.dli_fname)
            continue;
        const char *img = strrchr(di.dli_fname, '/');
        img = img ? img + 1 : di.dli_fname;
        if (log && o < sizeof line - 96)
            o += (size_t) snprintf(line + o, sizeof line - o, " | %s`%s+%ld%s", img, di.dli_sname ? di.dli_sname : "",
                                   (long) ((const char *) fr[i] - (const char *) (di.dli_saddr ? di.dli_saddr : di.dli_fbase)),
                                   in_cache(di.dli_fbase) ? "" : "*");
        if (decided || gl_image(di.dli_fname))
            continue;
        if (!in_cache(di.dli_fbase))
            app = 1, decided = 1, by = di.dli_fname;
        else if (strstr(di.dli_fname, "/libobjc") && passed < 2)   /* objc_msgSend into our makeCurrentContext */
            passed++;
        else
            decided = 1, by = di.dli_fname;
    }
    if (log)
        LOG("NVGGL NVIDIA context without drawable is %s (%s); stack (* = outside the shared cache)%s",
            app ? "the app's: NVIDIA's" : "a system framework's: Apple's", by, line);
    return app;
}

/* Apple's contexts decided once (by GLEngine context: a CGL address can be reused) */
#define NVGGL_MAX_APPLE 4096
static struct { CGLContextObj cgl; GLIContext rend; } g_apple[NVGGL_MAX_APPLE];
static int g_napple, g_decisions;
static int known_apple(CGLContextObj cgl)
{
    for (int i = 0; i < g_napple; i++)
        if (g_apple[i].cgl == cgl)
            return g_apple[i].rend == cgl->rend ? 1 : (g_apple[i] = g_apple[--g_napple], 0);
    return 0;
}
static void remember_apple(CGLContextObj cgl)
{
    if (g_napple < NVGGL_MAX_APPLE)
        g_apple[g_napple].cgl = cgl, g_apple[g_napple].rend = cgl->rend, g_napple++;
}

/* ---- PC3 (docs/PC3-PRESENTAR-SIN-BLIT.md), off unless NVGGL_LAYER=1: the window shows our IOSurface in a sublayer of
 * the view, without Apple's blit. Anything out of the simple case keeps the blit. ---- */
#define MSG(ret, ...) ((ret (*)(id, SEL, ##__VA_ARGS__)) objc_msgSend)
static id msg0(id o, const char *sel) { return MSG(id)(o, sel_registerName(sel)); }
static void msg1(id o, const char *sel, id a) { MSG(void, id)(o, sel_registerName(sel), a); }

static int layer_wanted(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("NVGGL_LAYER");
        on = e && e[0] == '1';
    }
    return on;
}

static void tx_begin(void)
{
    const id t = (id) objc_getClass("CATransaction");
    msg0(t, "begin");
    MSG(void, BOOL)(t, sel_registerName("setDisableActions:"), YES);
}
static void tx_commit(void)
{
    const id t = (id) objc_getClass("CATransaction");
    msg0(t, "commit");
    if (!pthread_main_np())
        msg0(t, "flush");   /* a thread without a run loop commits nothing by itself */
}

static void layer_off(struct nv_ctx *c, const char *why)
{
    if (c->layer) {
        tx_begin();
        msg0(c->layer, "removeFromSuperlayer");
        tx_commit();
        msg0(c->layer, "release");
        msg0(c->view, "release");
        c->layer = c->view = nil;
        LOG("NVGGL NVIDIA %p: layer present off (%s): Apple's blit", (void *) c->cgl, why);
    }
    c->layer_state = -1;
}

/* the view of the current NSOpenGLContext, if it is this CGL context's and a layer can safely cover it: AppKit is only
 * asked on the main thread */
static id plain_view(struct nv_ctx *c, id *under)
{
    const Class k = objc_getClass("NSOpenGLContext");
    const id cur = k ? msg0((id) k, "currentContext") : nil;
    if (!cur || MSG(void *)(cur, sel_registerName("CGLContextObj")) != (void *) c->cgl)
        return nil;
    const id view = msg0(cur, "view");
    if (!view || MSG(unsigned long)(msg0(view, "subviews"), sel_registerName("count")))
        return nil;
    *under = msg0(view, "layer");
    return *under ? view : nil;
}

/* 1: the layer is up and this present goes to it */
static int layer_ready(struct nv_ctx *c)
{
    if (!layer_wanted() || c->layer_state < 0)
        return 0;
    if (!pthread_main_np())
        return c->layer != nil;   /* setting contents is CoreAnimation's and thread safe; the view is not asked */
    id under = nil;
    const id view = plain_view(c, &under);
    if (c->layer) {
        if (view == c->view)
            return 1;
        layer_off(c, "the view changed or has subviews");
        return 0;
    }
    if (!view)
        return 0;   /* not an NSOpenGLView-like present (yet) */
    const id subs = msg0(under, "sublayers");
    if (subs && MSG(unsigned long)(subs, sel_registerName("count"))) {
        layer_off(c, "the view's layer has sublayers");
        return 0;
    }
    const id l = msg0((id) objc_getClass("CALayer"), "new");
    if (!l) {
        layer_off(c, "no CALayer");
        return 0;
    }
    CGRect r;
    ((void (*)(CGRect *, id, SEL)) objc_msgSend_stret)(&r, under, sel_registerName("bounds"));
    const CGAffineTransform flip = { 1, 0, 0, -1, 0, 0 };   /* GL's first row is the bottom one */
    tx_begin();
    MSG(void, BOOL)(l, sel_registerName("setOpaque:"), YES);   /* the app's alpha is not the window's */
    MSG(void, CGRect)(l, sel_registerName("setFrame:"), r);
    MSG(void, unsigned)(l, sel_registerName("setAutoresizingMask:"), 2u | 16u);   /* width, height */
    MSG(void, CGAffineTransform)(l, sel_registerName("setAffineTransform:"), flip);
    msg1(under, "addSublayer:", l);
    tx_commit();
    c->layer = l, c->view = msg0(view, "retain"), c->layer_state = 1;
    LOG("NVGGL NVIDIA %p: presenting through a CALayer over the view (%gx%g)", (void *) c->cgl, r.size.width,
        r.size.height);
    return 1;
}

/* the next surface of the ring becomes the one zc_setup and zc_write work on */
static void layer_rotate(struct nv_ctx *c)
{
    const struct zc_slot now = { c->surf, c->block, c->pbo, c->mem, c->rtex, c->rfbo, c->zc, c->zw, c->zh, c->zrow };
    const struct zc_slot n = c->ring[c->ring_i];
    c->ring[c->ring_i] = now;
    c->ring_i = (c->ring_i + 1) % 2;
    c->surf = n.surf, c->block = n.block, c->pbo = n.pbo, c->mem = n.mem, c->rtex = n.rtex, c->rfbo = n.rfbo;
    c->zc = n.zc, c->zw = n.zw, c->zh = n.zh, c->zrow = n.zrow;
}

/* a CGL context we had was destroyed and its address reused: let NVIDIA's go (its table is gone with the old one) */
static void drop_ctx(struct nv_ctx *c)
{
    LOG("NVGGL NVIDIA %p: GLEngine context %p replaced by %p, NVIDIA's context released", (void *) c->cgl, (void *) c->rend,
        (void *) c->cgl->rend);
    if (t_cur == c)
        nvg_egl_make_current(g_e, g_dpy, NULL, NULL, NULL), t_cur = NULL, t_cgl = NULL;
    if (c->ctx && c->ctx != g_share)   /* the share root keeps the process's shared objects alive */
        p_destroy_ctx(g_dpy, c->ctx);
    if (c->pb)
        p_destroy_surface(g_dpy, c->pb);
    if (c->surf)
        CFRelease(c->surf);
    layer_off(c, "context gone");
    for (int i = 0; i < 2; i++)
        if (c->ring[i].surf)
            CFRelease(c->ring[i].surf);
    free(c->px);
    memset(c, 0, sizeof *c);
}

/* ---- called by the NVGGL renderer bundle (nvggl.c) ---- */

EXPORT void nvggl_nv_init(void (*log)(const char *fmt, ...), int present)
{
    g_log = log, g_present = present;
    iost_rebind();
}

/* after Apple's gldAttachDrawable / gldUpdateDispatch: take or refresh the current CGL context's GL table */
EXPORT void nvggl_nv_after_update(const char *why_called)
{
    if (t_busy)
        return;
    t_busy = 1;
    pthread_mutex_lock(&g_lock);
    /* NVIDIA's runtime opens only for a context we would take (a drawable attached, or an app's offscreen context):
     * an app that loads the renderer for system frameworks' contexts alone never starts it */
    const int attach = !strcmp(why_called, "gldAttachDrawable");
    CGLContextObj cgl = g_state >= 0 ? CGLGetCurrentContext() : NULL;
    struct nv_ctx *c = cgl ? find(cgl) : NULL;
    if (c && c->rend != cgl->rend)
        drop_ctx(c), c = NULL;
    if (!c && cgl && !attach && t_inner) {   /* Apple's make current under ours: decided right after it returns */
        pthread_mutex_unlock(&g_lock);
        t_busy = 0;
        return;
    }
    if (!c && cgl && !attach && (known_apple(cgl) || !apps_offscreen_context(g_decisions++ < 8))) {
        if (!known_apple(cgl))
            remember_apple(cgl);
        pthread_mutex_unlock(&g_lock);
        t_busy = 0;
        return;
    }
    if (!g_state)
        g_state = nv_open() ? 1 : -1;
    if (g_state < 0)
        cgl = NULL, c = NULL;
    if (g_hooks++ < 16)
        LOG("NVGGL NVIDIA hook %s on thread %u: current CGL %p rend %p, %s", why_called,
            (unsigned) pthread_mach_thread_np(pthread_self()), (void *) cgl, cgl ? (void *) cgl->rend : NULL,
            !c ? "new" : c->failed ? "failed before" : "ours");
    char why[300], from[64];
    int w = 0, h = 0;
    if (!cgl || (c && c->failed))
        goto out;
    if (!c) {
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
        c->rend = cgl->rend;
        c->apple = cgl->disp;
        c->offscreen = !attach;
        GLint ns = 0;
        CGLPixelFormatObj pf = CGLGetPixelFormat(cgl);
        if (pf && !CGLDescribePixelFormat(pf, 0, kCGLPFASamples, &ns) && ns > 1)
            c->samples = ns > 16 ? 16 : ns;
        drawable_size(c, &w, &h, from, sizeof from);
        if (w <= 0 || h <= 0)
            w = h = 64, snprintf(from, sizeof from, "no drawable yet");
        /* Apple's context is current here: its version says which profile the app's pixel format asked for */
        const char *av = (const char *) c->apple.get_string(cgl->rend, GL_VERSION);
        const int legacy = av && av[0] && av[0] < '3';
        LOG("NVGGL NVIDIA %p: Apple's context is \"%s\", NVIDIA's %s profile", (void *) cgl, av ? av : "",
            legacy ? "compatibility" : "core");
        c->legacy = legacy;
        if (!make_context(c, legacy) || (!c->offscreen && !size_fbo(c, w, h, from))) {
            LOG("NVGGL NVIDIA FAIL %p %dx%d: stays Apple's", (void *) cgl, w, h);
            c->failed = 1;
            goto out;
        }
        unsigned char served[NVGGL_MEMBERS];
        int n = nvggl_fill_dispatch(&cgl->disp, nvg_egl_resolve, served);
        n += apple_ext_fill(&cgl->disp, &c->apple);
        cgl->disp.bind_framebuffer_EXT = w_bind_framebuffer;
        cgl->disp.draw_buffer = w_draw_buffer;
        cgl->disp.read_buffer = w_read_buffer;
        cgl->disp.draw_buffers_ARB = w_draw_buffers;
        cgl->disp.get_integerv = w_get_integerv;
        cgl->disp.get_string = w_get_string;
        cgl->disp.get_stringi = w_get_stringi;
        cgl->disp.read_pixels = w_read_pixels;
        cgl->disp.bind_texture = w_bind_texture;
        cgl->disp.delete_textures = w_delete_textures;
        cgl->disp.framebuffer_texture2D_EXT = w_fb_tex2d;
        cgl->disp.flush = w_flush;
        cgl->disp.finish = w_finish;
        if (cgl->disp.swap_APPLE)
            cgl->disp.swap_APPLE = w_swap;
        c->ours = cgl->disp;
        log_unserved(&c->ours, &c->apple);
        for (size_t i = 0; i < SLOTS; i++)
            c->mine[i] = ((void **) &c->ours)[i] != ((void **) &c->apple)[i];
        (void) ext_list(c);   /* before the app looks entry points up: the list also names the unexported ones */
        const char *ren = (const char *) glGetString(GL_RENDERER), *ver = (const char *) glGetString(GL_VERSION);
        LOG("NVGGL NVIDIA took %p at %s: %d of %d GL entries, %s %dx%d%s, renderer \"%s\" version \"%s\" (%s)",
            (void *) cgl, why_called, n, NVGGL_MEMBERS, c->offscreen ? "offscreen, framebuffer 0 at attach;" : "framebuffer 0",
            c->w, c->h, c->depth ? " with depth/stencil" : "", ren ? ren : "", ver ? ver : "", why);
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
    if (attach && c->offscreen) {   /* an offscreen context that now has a drawable: framebuffer 0 from here on */
        c->offscreen = 0;
        LOG("NVGGL NVIDIA %p: drawable attached, framebuffer 0 is ours now", (void *) cgl);
    }
    /* a make current only switches: the drawable's size is followed at attach, update and present */
    if (!c->offscreen && (attach || !strcmp(why_called, "gldUpdateDispatch"))) {
        drawable_size(c, &w, &h, from, sizeof from);
        if (w > 0 && h > 0)
            size_fbo(c, w, h, from);
    }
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
    static int off = -1;   /* NVGGL_ZC=0: the CPU copy for every present (diagnosis, and a way out while zc is broken) */
    if (off < 0) {
        const char *e = getenv("NVGGL_ZC");
        off = e && e[0] == '0';
        if (off)
            LOG("NVGGL NVIDIA NVGGL_ZC=0: presents by CPU copy");
    }
    if (off || !g_have_se || c->zc < 0)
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
    /* NVGGL_ZC_REFRESH_FIRST=1 (diagnosis, K1 15-dic Chess crash): the kernel's grant before the import, so the import
     * names video memory that already holds the plane */
    static int refresh_first = -1;
    if (refresh_first < 0) {
        const char *e = getenv("NVGGL_ZC_REFRESH_FIRST");
        refresh_first = e && e[0] == '1';
    }
    if (refresh_first) {
        step = "refresh_first";
        if (g_se.refresh(id, 0, bytes, &st, &c->block) || st || !c->block) {
            err = (int) st;
            goto fail;
        }
    }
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

/* the framebuffer to read framebuffer 0's `mask` buffers from: framebuffer 0 itself, or its single-sample resolve (scissor
 * off: it would clip the blit). Depth and stencil resolve too: reinicio14, Chess picks squares with glReadPixels of
 * GL_DEPTH_COMPONENT on its 4-sample framebuffer 0, which read the color-only resolve and raised 0x502 ("Drawable does
 * not have depth buffer") on every click; Apple's GL resolves depth for such a read. 0 when the depth resolve could not
 * be made (the caller reads framebuffer 0 and NVIDIA says why). */
static GLuint resolve_source(struct nv_ctx *c, GLbitfield mask)
{
    if (c->samples <= 1)
        return c->fbo;
    GLint rf = 0, df = 0;
    gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &rf);
    gl_get_integerv(GL_DRAW_FRAMEBUFFER_BINDING, &df);
    if ((mask & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) && !c->depth)
        return 0;   /* framebuffer 0 has no depth/stencil: let caller read c->fbo so NVIDIA reports why */
    if ((mask & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT)) && !c->rs_depth) {
        GLint prb = 0;
        gl_get_integerv(GL_RENDERBUFFER_BINDING, &prb);
        while (gl_get_error())
            ;
        gl_gen_rb(1, &c->rs_depth);
        gl_bind_rb(GL_RENDERBUFFER, c->rs_depth);
        gl_rb_storage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, c->w, c->h);   /* framebuffer 0's depth format */
        gl_bind_fb(GL_DRAW_FRAMEBUFFER, c->rsfbo);
        gl_fb_rb(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->rs_depth);
        GLenum e = gl_get_error(), st = gl_check_fb(GL_DRAW_FRAMEBUFFER);
        gl_bind_rb(GL_RENDERBUFFER, (GLuint) prb);
        LOG("NVGGL NVIDIA %p: depth/stencil resolve of framebuffer 0 %dx%d (%d samples): error 0x%x, status 0x%x",
            (void *) c->cgl, c->w, c->h, c->samples, e, st);
        if (e || st != GL_FRAMEBUFFER_COMPLETE) {
            gl_fb_rb(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
            gl_delete_rbs(1, &c->rs_depth);
            c->rs_depth = 0;
            gl_bind_fb(GL_DRAW_FRAMEBUFFER, (GLuint) df);
            return 0;
        }
    }
    const GLboolean sc = gl_is_enabled(GL_SCISSOR_TEST);
    if (sc)
        gl_disable(GL_SCISSOR_TEST);
    gl_bind_fb(GL_READ_FRAMEBUFFER, c->fbo);
    gl_bind_fb(GL_DRAW_FRAMEBUFFER, c->rsfbo);
    gl_blit_fb(0, 0, c->w, c->h, 0, 0, c->w, c->h, mask, GL_NEAREST);
    if (sc)
        gl_enable(GL_SCISSOR_TEST);
    gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) rf);
    gl_bind_fb(GL_DRAW_FRAMEBUFFER, (GLuint) df);
    return c->rsfbo;
}
static GLuint frame_source(struct nv_ctx *c)
{
    return resolve_source(c, GL_COLOR_BUFFER_BIT);
}

/* NVIDIA's frame into the surface: the GPU copies framebuffer 0 into the pack buffer over its video memory. Returns the
 * first GL error of these steps (each step checked: reinicio14, Chess's presents from the 3rd on gave 0x502 with no step
 * named), or 0x1NNNN when the kernel did not take the GPU's copy. */
static GLenum zc_write(struct nv_ctx *c)
{
    GLint fb = 0;
    struct px_state ps;
    /* the first present at each size says each step (K1 15-dic: Chess died inside NVIDIA's GL on its first zero-copy
     * present, in a memcpy of the whole surface from 0, with no frame to tell which call) */
    const int tr = c->presents == 0;
    GLenum first = 0;
    const char *where = "";
#define ZC_STEP(n) do { GLenum e_ = gl_get_error(); if (e_ && !first) first = e_, where = n; \
                        if (tr) LOG("NVGGL NVIDIA zc %p step %s (%dx%d, pbo %u, mem %u, fbo %u)", (void *) c->cgl, n, \
                                    c->w, c->h, c->pbo, c->mem, c->fbo); } while (0)
    gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &fb);
    gl_bind_fb(GL_READ_FRAMEBUFFER, frame_source(c));
    ZC_STEP("source");
    px_begin(&ps, 1, c->pbo, (GLint) (c->zrow / 4));
    ZC_STEP("pack state");
    gl_read_pixels(0, 0, c->w, c->h, GL_BGRA, GL_UNSIGNED_BYTE, NULL);
    ZC_STEP("read_pixels");
    px_end(&ps, (GLint) (c->zrow / 4));
    gl_bind_fb(GL_READ_FRAMEBUFFER, (GLuint) fb);
    ZC_STEP("restore");
    gl_finish();
    ZC_STEP("finish");
#undef ZC_STEP
    if (first && c->err_logs < 3) {
        c->err_logs++;
        GLint rf = 0, pb = 0, rb = 0;
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &rf);
        gl_get_integerv(GL_PIXEL_PACK_BUFFER_BINDING, &pb);
        gl_get_integerv(GL_READ_BUFFER, &rb);
        while (gl_get_error())
            ;
        LOG("NVGGL NVIDIA zc %p present #%d: error 0x%x at %s (%dx%d, pbo %u, mem %u, fbo %u, resolve %u, samples %d; "
            "now read fb %d, pack buffer %d, read buffer 0x%x)", (void *) c->cgl, c->presents + 1, first, where, c->w, c->h,
            c->pbo, c->mem, c->fbo, c->rsfbo, c->samples, rf, pb, rb);
    }
    uint32_t st = UINT32_MAX;
    if (!first && (g_se.dirty(IOSurfaceGetID(c->surf), 0, c->block, &st) || st))
        first = 0x10000 | (st & 0xffff);   /* the kernel did not take the GPU's copy */
    return first;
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
    if (c->size_age++ % 8 == 0) {   /* a WindowServer round trip: every 8th frame (resizes also come through the hooks) */
        drawable_size(c, &dw, &dh, from, sizeof from);
        if (dw > 0 && dh > 0)
            size_fbo(c, dw, dh, from);
    }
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
    debug_off_when_done(c);
    /* the app's own errors are not the present's: drained and said apart (the first 3 per context) */
    GLenum app_e = gl_get_error();
    if (app_e) {
        while (gl_get_error())
            ;
        if (c->err_logs < 3) {
            c->err_logs++;
            LOG("NVGGL NVIDIA %p present #%d: the app's GL error 0x%x was pending (its own call failed, not the present)",
                (void *) cgl, c->presents + 1, app_e);
        }
    }
    int layer = c->zc >= 0 && layer_ready(c);
    if (layer)
        layer_rotate(c);
    int zc = zc_setup(c, r);
    if (layer && !zc) {
        layer_off(c, "no present surface");
        layer = 0;
    }
    if (zc) {
        ne = zc_write(c);
        if (c->presents == 0)
            LOG("NVGGL NVIDIA zc %p written (0x%x): Apple's blit next", (void *) cgl, ne);
        a->bind_framebuffer_EXT(r, GL_READ_FRAMEBUFFER, c->rfbo);
    } else {
        GLint fb = 0;
        gl_get_integerv(GL_READ_FRAMEBUFFER_BINDING, &fb);
        struct px_state ps;
        gl_bind_fb(GL_READ_FRAMEBUFFER, frame_source(c));
        px_begin(&ps, 1, 0, 0);
        gl_read_pixels(0, 0, c->w, c->h, GL_RGBA, GL_UNSIGNED_BYTE, c->px);
        px_end(&ps, 0);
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
    if (layer) {
        if (!ne) {
            tx_begin();
            msg1(c->layer, "setContents:", (id) c->surf);
            tx_commit();
            c->t_sum += mach_absolute_time() - t0, c->t_n++, c->presents++;
            goto timing;
        }
        layer_off(c, "the surface was not written");
    }
    a->bind_framebuffer_EXT(r, GL_DRAW_FRAMEBUFFER, 0);
    GLenum ds = GL_FRAMEBUFFER_COMPLETE, rs = GL_FRAMEBUFFER_COMPLETE;
    if (c->apple_ok != 1 + zc) {   /* once per size and route: Apple validates on every status query */
        ds = a->check_framebuffer_status_EXT(r, GL_DRAW_FRAMEBUFFER);
        rs = a->check_framebuffer_status_EXT(r, GL_READ_FRAMEBUFFER);
    }
    GLenum pe = a->get_error(r);
    c->apple_ok = ds == GL_FRAMEBUFFER_COMPLETE && rs == GL_FRAMEBUFFER_COMPLETE && !pe ? 1 + zc : 0;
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
    const uint64_t tb0 = mach_absolute_time();
    a->blit_framebuffer_EXT(r, 0, 0, c->w, c->h, 0, 0, c->w, c->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    GLenum ae = a->get_error(r);
    c->t_blit += mach_absolute_time() - tb0;
    if (ae)
        c->apple_ok = 0;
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
timing:
    if (c->t_n == 120) {
        mach_timebase_info_data_t tb;
        mach_timebase_info(&tb);
        LOG("NVGGL NVIDIA present %p %dx%d: %.3f ms per frame over 120 (%s), Apple's blit %.3f ms of it", (void *) cgl,
            c->w, c->h, (double) c->t_sum * tb.numer / tb.denom / 1e6 / 120.0,
            c->layer ? "layer" : zc ? "IOSurface" : "CPU copy",
            (double) c->t_blit * tb.numer / tb.denom / 1e6 / 120.0);
        c->t_sum = c->t_n = c->t_blit = 0;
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
        nvg_present_tick(ctx);   /* limit and frame times, before the lock */
        pthread_mutex_lock(&g_lock);
        struct nv_ctx *c = NULL;
        for (int i = 0; i < g_nctx && !c; i++)
            if (g_ctx[i].cgl && g_ctx[i].cgl->rend == ctx)
                c = &g_ctx[i];
        if (c) {
            apple_swap = c->apple.swap_APPLE;
            if (g_niost && (t_cur == c || current(c)))
                iost_copy_out(c, "swap");
            if (g_present && !c->offscreen)
                present_locked(c, "swap");
        }
        pthread_mutex_unlock(&g_lock);
        t_busy = 0;
    }
    if (!apple_swap) {   /* not one of ours (or re-entered): whatever Apple's table of the current context has */
        CGLContextObj cc = CGLGetCurrentContext();
        struct nv_ctx *k = NULL;
        for (int i = 0; i < g_nctx && !k; i++)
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
