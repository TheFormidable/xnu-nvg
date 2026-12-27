/* SPDX-License-Identifier: GPL-3.0-only
 * NVGGL EGL host (nvg_egl.h): the libEGL side of the EGL vendor ABI, for NVIDIA's vendor library only. */
#include "nvg_egl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EGL_SUCCESS 0x3000
#define EGL_OPENGL_ES_API 0x30A0
#define EGL_DRAW 0x3059

struct nvg_egl_vendor { int unused; };
struct nvg_egl {
    nvg_egl_vendor vendor;                 /* the handle the vendor gets back from getVendorFrom* */
    nvg_egl_api_imports imp;
    EGLBoolean (*make_current)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
    EGLBoolean (*bind_api)(EGLenum);
};

/* This thread's state, as glvnd's libEGL keeps it (EGL 1.5 §3.7: the bound API starts as OpenGL ES). */
static _Thread_local struct { EGLenum api; nvg_egl *cur; EGLDisplay dpy; EGLContext ctx; EGLSurface draw, read; EGLint err; }
    T = { EGL_OPENGL_ES_API, 0, 0, 0, 0, 0, EGL_SUCCESS };
static nvg_egl *g_one;                     /* the one vendor of the process */

static void x_thread_init(void) {}
static EGLenum x_current_api(void) { return T.api; }
static nvg_egl_vendor *x_current_vendor(void) { return T.ctx && T.cur ? &T.cur->vendor : NULL; }
static EGLContext x_current_context(void) { return T.ctx; }
static EGLDisplay x_current_display(void) { return T.dpy; }
static EGLSurface x_current_surface(EGLint which) { return which == EGL_DRAW ? T.draw : T.read; }
/* NVGGL never hands out dispatch stubs (it calls getProcAddress), so no index is ever assigned. */
static nvg_egl_fn x_fetch_dispatch(nvg_egl_vendor *v, int index) { (void)v; (void)index; return NULL; }
static void x_set_error(EGLint e) { T.err = e; }
static EGLBoolean x_set_last_vendor(nvg_egl_vendor *v) { return v != NULL; }
static nvg_egl_vendor *x_vendor_from_display(EGLDisplay d) { return d && g_one ? &g_one->vendor : NULL; }
static nvg_egl_vendor *x_vendor_from_device(EGLDeviceEXT d) { return d && g_one ? &g_one->vendor : NULL; }
static EGLBoolean x_set_vendor_for_device(EGLDeviceEXT d, nvg_egl_vendor *v) { return d && g_one && v == &g_one->vendor; }

static const nvg_egl_api_exports X = {
    x_thread_init, x_current_api, x_current_vendor, x_current_context, x_current_display, x_current_surface,
    x_fetch_dispatch, x_set_error, x_set_last_vendor, x_vendor_from_display, x_vendor_from_device, x_set_vendor_for_device
};

int nvg_egl_open(nvg_egl_main_fn egl_main, nvg_egl **out, char *why, unsigned why_len) {
    char tmp[8];
    if (!why || !why_len) { why = tmp; why_len = sizeof tmp; }
    why[0] = 0;
    if (!out) return -1;
    *out = NULL;
    if (!egl_main) { snprintf(why, why_len, "no __egl_Main"); return -1; }
    if (g_one) { snprintf(why, why_len, "the vendor is already open in this process"); return -1; }
    nvg_egl *e = calloc(1, sizeof *e);
    if (!e) { snprintf(why, why_len, "out of memory"); return -1; }
    g_one = e;
    if (!egl_main(NVG_EGL_VENDOR_ABI_VERSION, &X, &e->vendor, &e->imp)) {
        snprintf(why, why_len, "__egl_Main refused ABI %u.%u", NVG_EGL_VENDOR_ABI_VERSION >> 16, NVG_EGL_VENDOR_ABI_VERSION & 0xffff);
        g_one = NULL; free(e); return -1;
    }
    if (!e->imp.getPlatformDisplay || !e->imp.getSupportsAPI || !e->imp.getProcAddress) {
        snprintf(why, why_len, "the vendor left a required import empty");
        g_one = NULL; free(e); return -1;
    }
    e->make_current = (EGLBoolean (*)(EGLDisplay, EGLSurface, EGLSurface, EGLContext))e->imp.getProcAddress("eglMakeCurrent");
    e->bind_api = (EGLBoolean (*)(EGLenum))e->imp.getProcAddress("eglBindAPI");
    if (!e->make_current || !e->bind_api) {
        snprintf(why, why_len, "the vendor has no eglMakeCurrent/eglBindAPI");
        g_one = NULL; free(e); return -1;
    }
    *out = e;
    return 0;
}

void nvg_egl_close(nvg_egl *e) {
    if (!e) return;
    if (T.cur == e) { T.cur = NULL; T.dpy = T.ctx = T.draw = T.read = NULL; }
    if (g_one == e) g_one = NULL;
    free(e);                                /* the vendor library stays mapped: the ELF runtime owns it */
}

const nvg_egl_api_imports *nvg_egl_imports(const nvg_egl *e) { return e ? &e->imp : NULL; }
void *nvg_egl_proc(const nvg_egl *e, const char *name) { return e && name ? e->imp.getProcAddress(name) : NULL; }

EGLBoolean nvg_egl_bind_api(nvg_egl *e, EGLenum api) {
    if (!e || !e->imp.getSupportsAPI(api) || !e->bind_api(api)) return 0;
    T.api = api;
    return 1;
}

EGLBoolean nvg_egl_make_current(nvg_egl *e, EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    if (!e || !e->make_current(dpy, draw, read, ctx)) return 0;
    if (ctx) { T.cur = e; T.dpy = dpy; T.ctx = ctx; T.draw = draw; T.read = read; }
    else { T.cur = NULL; T.dpy = NULL; T.ctx = T.draw = T.read = NULL; }
    return 1;
}

void (*nvg_egl_resolve(const char *name))(void) { return (void (*)(void))nvg_egl_proc(g_one, name); }

EGLint nvg_egl_host_error(void) { EGLint r = T.err; T.err = EGL_SUCCESS; return r; }
