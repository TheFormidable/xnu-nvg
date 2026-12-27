/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGGL EGL host: NVIDIA's own EGL + GL (libEGL_nvidia + libnvidia-eglcore, from the process's ELF runtime) with
 * NVGGL standing in for glvnd's libEGL. One vendor, no dispatch patching, no other driver. */
#ifndef NVG_EGL_H
#define NVG_EGL_H
#include "nvg_eglabi.h"

typedef struct nvg_egl nvg_egl;
/* Calls the vendor's __egl_Main. 0, or -1 with why[] set. */
int nvg_egl_open(nvg_egl_main_fn egl_main, nvg_egl **out, char *why, unsigned why_len);
void nvg_egl_close(nvg_egl *e);
const nvg_egl_api_imports *nvg_egl_imports(const nvg_egl *e);
/* The vendor's own EGL or GL entry point (getProcAddress), or NULL. */
void *nvg_egl_proc(const nvg_egl *e, const char *name);
/* The open vendor's entry point by name, or NULL when none is open: the resolver of gl/gld's generated dispatch table
 * (nvggl_fill_dispatch), so the CGL dispatch slots call NVIDIA's GL directly. NVIDIA's GL entry points find their
 * context through the vendor's own current state, so one table serves every context of the process. */
void (*nvg_egl_resolve(const char *name))(void);
/* eglMakeCurrent through the vendor, then this thread's current state as glvnd's libEGL would keep it. */
EGLBoolean nvg_egl_make_current(nvg_egl *e, EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx);
EGLBoolean nvg_egl_bind_api(nvg_egl *e, EGLenum api);
/* Last error set through setEGLError (0x3000 EGL_SUCCESS when none). */
EGLint nvg_egl_host_error(void);
#endif
