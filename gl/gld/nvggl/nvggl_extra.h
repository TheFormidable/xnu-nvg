/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGGL: NVIDIA's entry points that macOS's OpenGL.framework does not export (glMultiDrawElementsIndirect,
 * glBufferStorage, ...), given to the app when it looks them up by name (dlsym / CFBundleGetFunctionPointerForName on the
 * framework). Minecraft batches its chunks only with GL_ARB_multi_draw_indirect and GL_ARB_base_instance (28-dic: 98 FPS
 * without them, 550 on Vulkan). Plain C: the host test builds it on Linux. */
#ifndef NVGGL_EXTRA_H
#define NVGGL_EXTRA_H
#include <stdlib.h>
#include <string.h>

#define NVGGL_EXTRA_MAX 2048   /* the stubs in nvggl_extra.S */

struct nvggl_extra { int n; char *name[NVGGL_EXTRA_MAX]; };

/* ARB_direct_state_access's framebuffer entry points: nvggl_nvidia.c puts our framebuffer in place of 0 (the last two
 * refuse framebuffer 0 as GL does, so NVIDIA's own serve) */
static const char *const nvggl_extra_fbo[] = { "glNamedFramebufferDrawBuffer", "glNamedFramebufferDrawBuffers",
    "glNamedFramebufferReadBuffer", "glBlitNamedFramebuffer", "glCheckNamedFramebufferStatus",
    "glClearNamedFramebufferiv", "glClearNamedFramebufferuiv", "glClearNamedFramebufferfv", "glClearNamedFramebufferfi",
    "glInvalidateNamedFramebufferData", "glInvalidateNamedFramebufferSubData",
    "glGetNamedFramebufferAttachmentParameteriv", "glGetNamedFramebufferParameteriv", "glNamedFramebufferTexture",
    "glNamedFramebufferTextureLayer", "glNamedFramebufferRenderbuffer", "glNamedFramebufferParameteri" };

/* not deliverable as NVIDIA's own pointer: names a framebuffer or the default one (framebuffer 0 is our FBO), takes a
 * Linux fd or another API's handle, or calls the app back from a driver thread */
static int nvggl_extra_refused(const char *name)
{
    static const char *const part[] = { "NamedFramebuffer", "InvalidateFramebuffer", "InvalidateSubFramebuffer",
        "FramebufferDrawBuffer", "FramebufferReadBuffer", "StateCapture", "MemoryFd", "SemaphoreFd", "Win32", "VDPAU",
        "CLevent", "DebugMessageCallback" };
    for (size_t i = 0; i < sizeof nvggl_extra_fbo / sizeof *nvggl_extra_fbo; i++)
        if (!strcmp(name, nvggl_extra_fbo[i]))
            return 0;
    for (size_t i = 0; i < sizeof part / sizeof *part; i++)
        if (strstr(name, part[i]))
            return 1;
    return 0;
}
static int nvggl_extra_find(const struct nvggl_extra *x, const char *name)
{
    for (int i = 0; i < x->n; i++)
        if (!strcmp(x->name[i], name))
            return i;
    return -1;
}
/* the slot of name, added if new; -1 when refused or full */
static int nvggl_extra_add(struct nvggl_extra *x, const char *name)
{
    int i = nvggl_extra_find(x, name);
    if (i >= 0 || nvggl_extra_refused(name) || x->n == NVGGL_EXTRA_MAX || !(x->name[x->n] = strdup(name)))
        return i;
    return x->n++;
}
#endif
