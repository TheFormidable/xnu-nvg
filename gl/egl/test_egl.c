/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of the NVGGL EGL host (nvg_egl.c) against a fake vendor that checks the ABI the way a vendor would. */
#include "nvg_egl.h"
#include <stdio.h>
#include <string.h>
#include <pthread.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); fails++; } } while (0)

static const nvg_egl_api_exports *gx; static nvg_egl_vendor *gv; static uint32_t want = NVG_EGL_VENDOR_ABI_VERSION;
static int mc_calls, refuse_mc;
static EGLDisplay f_gpd(EGLenum p, void *n, const EGLAttrib *a) { (void)a; return p == 0x313F ? n : NULL; }
static EGLBoolean f_api(EGLenum api) { return api == 0x30A2 || api == 0x30A0; }
static EGLBoolean f_bind(EGLenum api) { (void)api; return 1; }
static EGLBoolean f_mc(EGLDisplay d, EGLSurface a, EGLSurface b, EGLContext c) {
    (void)d; (void)a; (void)b; (void)c; mc_calls++;
    if (refuse_mc) { gx->setEGLError(0x3006); return 0; }
    return 1;
}
static void *f_gpa(const char *n) {
    if (!strcmp(n, "eglMakeCurrent")) return (void *)f_mc;
    if (!strcmp(n, "eglBindAPI")) return (void *)f_bind;
    return NULL;
}
static EGLenum g_other_api;
static void *other_thread(void *a) { (void)a; g_other_api = gx->getCurrentApi(); return NULL; }
static EGLBoolean fake_main(uint32_t v, const nvg_egl_api_exports *x, nvg_egl_vendor *vendor, nvg_egl_api_imports *imp) {
    if (v >> 16 != want >> 16 || (v & 0xffff) < (want & 0xffff) || !x || !vendor || !imp) return 0;
    gx = x; gv = vendor;
    imp->getPlatformDisplay = f_gpd; imp->getSupportsAPI = f_api; imp->getProcAddress = f_gpa;
    return 1;
}

int main(void) {
    char why[128]; nvg_egl *e = NULL, *e2 = NULL;
    CHECK(nvg_egl_open(NULL, &e, why, sizeof why) == -1 && strstr(why, "__egl_Main"), "no entry refused");
    want = 1u << 16;
    CHECK(nvg_egl_open(fake_main, &e, why, sizeof why) == -1 && strstr(why, "refused ABI 0.2"), "vendor refusing the ABI");
    want = NVG_EGL_VENDOR_ABI_VERSION;
    CHECK(nvg_egl_open(fake_main, &e, why, sizeof why) == 0 && e, "open");
    CHECK(nvg_egl_open(fake_main, &e2, why, sizeof why) == -1 && !e2, "one vendor per process");
    CHECK(gx->getCurrentApi() == 0x30A0, "EGL starts with OpenGL ES bound");
    CHECK(nvg_egl_bind_api(e, 0x30A2) && gx->getCurrentApi() == 0x30A2, "bind OpenGL");
    CHECK(!nvg_egl_bind_api(e, 0x30A1), "OpenVG not supported by the vendor");
    {   /* the bound API is per thread: another thread starts with OpenGL ES again (why NVGGL binds on each thread) */
        pthread_t t; void *api = NULL;
        CHECK(!pthread_create(&t, NULL, other_thread, NULL) && !pthread_join(t, &api) && g_other_api == 0x30A0 &&
              gx->getCurrentApi() == 0x30A2, "bound API per thread");
    }
    void *dpy = (void *)0x10, *ctx = (void *)0x20, *surf = (void *)0x30;
    CHECK(gx->getVendorFromDisplay(dpy) == gv && !gx->getVendorFromDisplay(NULL), "vendor from display");
    CHECK(gx->getVendorFromDevice(dpy) == gv && gx->setVendorForDevice(dpy, gv), "vendor from device");
    CHECK(nvg_egl_imports(e)->getPlatformDisplay(0x313F, dpy, NULL) == dpy, "device platform display");
    CHECK(!gx->getCurrentVendor() && !gx->getCurrentContext(), "nothing current");
    CHECK(nvg_egl_make_current(e, dpy, surf, surf, ctx), "make current");
    CHECK(gx->getCurrentVendor() == gv && gx->getCurrentContext() == ctx && gx->getCurrentDisplay() == dpy &&
          gx->getCurrentSurface(0x3059) == surf && gx->getCurrentSurface(0x305A) == surf, "current state");
    refuse_mc = 1;
    CHECK(!nvg_egl_make_current(e, dpy, NULL, NULL, NULL) && gx->getCurrentContext() == ctx, "refused make current keeps state");
    CHECK(nvg_egl_host_error() == 0x3006 && nvg_egl_host_error() == 0x3000, "error set by the vendor, then cleared");
    refuse_mc = 0;
    CHECK(nvg_egl_make_current(e, dpy, NULL, NULL, NULL) && !gx->getCurrentContext() && !gx->getCurrentVendor(), "release");
    CHECK(!gx->fetchDispatchEntry(gv, 0), "no dispatch stubs handed out");
    CHECK(mc_calls == 3 && nvg_egl_proc(e, "eglMakeCurrent") == (void *)f_mc, "vendor procs");
    CHECK(nvg_egl_resolve("eglBindAPI") == (void (*)(void))f_bind && !nvg_egl_resolve("glNotThere"), "dispatch resolver");
    nvg_egl_close(e);
    CHECK(!nvg_egl_resolve("eglBindAPI"), "no resolver once closed");
    CHECK(nvg_egl_open(fake_main, &e, why, sizeof why) == 0, "reopen after close");
    nvg_egl_close(e);
    printf("nvg_egl: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
