/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGGL E3a probe (macOS): can a CGL context's dispatch table (struct _CGLContextObject.disp, public in the SDK's
 * CGLContext.h) be served by NVIDIA's GL? A CGL context on Apple's software renderer (no GPU work by Apple), an EGL
 * context of NVIDIA's GL made current next to it, the table refilled with gl/gld's generated thunks resolved through
 * nvg_egl_resolve, then plain gl* calls through OpenGL.framework: GL_RENDERER must name NVIDIA, and a triangle drawn
 * into an FBO and read back must be NVIDIA's work. Prints CGL_PROBE <step> PASS|FAIL; exit 0 only if all pass. */
#define GL_SILENCE_DEPRECATION 1
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLContext.h>
#include <OpenGL/gl3.h>
#include <stdio.h>
#include <string.h>
#include "nvg_egl.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"
#include "nvggl_dispatch.inc"

static int fails;
static void step(const char *n, int ok, const char *d) { printf("CGL_PROBE %s %s%s%s\n", n, ok ? "PASS" : "FAIL", d ? " " : "", d ? d : ""); if (!ok) fails++; }
#define EGLP(R, n, A) R (*n)A = (R (*)A)nvg_egl_proc(e, #n); if (!n) { step("egl_proc", 0, #n); return 1; }

static const char *VS = "#version 330 core\nvoid main(){ vec2 p[3]=vec2[3](vec2(-0.8,-0.8),vec2(0.8,-0.8),vec2(0.0,0.8));"
                        " gl_Position=vec4(p[gl_VertexID],0.0,1.0); }\n";
static const char *FS = "#version 330 core\nout vec4 c; void main(){ c=vec4(1.0,0.5,0.0,1.0); }\n";

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    char why[256];
    /* 1. Apple's CGL context, software renderer: its own strings first */
    CGLPixelFormatAttribute pa[] = { kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core,
                                     kCGLPFARendererID, (CGLPixelFormatAttribute)kCGLRendererGenericFloatID, 0 };
    CGLPixelFormatObj pf = NULL; GLint npf = 0; CGLContextObj cgl = NULL;
    CGLError ce = CGLChoosePixelFormat(pa, &pf, &npf);
    if (!ce && pf) ce = CGLCreateContext(pf, NULL, &cgl);
    snprintf(why, sizeof why, "err=%d", ce);
    step("cgl_context", !ce && cgl, why);
    if (ce || !cgl) return 1;
    CGLSetCurrentContext(cgl);
    printf("CGL_PROBE info before renderer=\"%s\"\n", (const char *)glGetString(GL_RENDERER));

    /* 2. NVIDIA's GL: runtime, EGL vendor, device display, pbuffer, GL 3.3 core context, current */
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvggl-cgl" };
    nvg_runtime *rt = NULL; nvg_egl_entry ee = { { NVG_STRUCT_EGL_ENTRY, sizeof ee }, 0 }; nvg_egl *e = NULL;
    int ok = nvg_runtime_open(&oi, &rt) == NVG_OK && nvg_runtime_egl(rt, &ee) == NVG_OK &&
             nvg_egl_open((nvg_egl_main_fn)ee.egl_main, &e, why, sizeof why) == 0;
    step("egl_open", ok, ok ? NULL : (rt ? nvg_runtime_error(rt) : nvg_runtime_error(NULL)));
    if (!ok) return 1;
    EGLP(EGLBoolean, eglQueryDevicesEXT, (EGLint, EGLDeviceEXT *, EGLint *))
    EGLP(EGLBoolean, eglInitialize, (EGLDisplay, EGLint *, EGLint *))
    EGLP(EGLBoolean, eglChooseConfig, (EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *))
    EGLP(EGLSurface, eglCreatePbufferSurface, (EGLDisplay, EGLConfig, const EGLint *))
    EGLP(EGLContext, eglCreateContext, (EGLDisplay, EGLConfig, EGLContext, const EGLint *))
    EGLDeviceEXT dev; EGLint nd = 0, ma, mi, nc = 0; EGLConfig cfg;
    const EGLint ca[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    const EGLint sa[] = { 0x3057, 64, 0x3056, 64, 0x3038 };
    const EGLint xa[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 };
    EGLDisplay dpy = eglQueryDevicesEXT(1, &dev, &nd) && nd ? nvg_egl_imports(e)->getPlatformDisplay(0x313F, dev, NULL) : NULL;
    ok = dpy && eglInitialize(dpy, &ma, &mi) && nvg_egl_bind_api(e, 0x30A2) && eglChooseConfig(dpy, ca, &cfg, 1, &nc) && nc == 1;
    EGLSurface pb = ok ? eglCreatePbufferSurface(dpy, cfg, sa) : NULL;
    EGLContext ctx = pb ? eglCreateContext(dpy, cfg, NULL, xa) : NULL;
    ok = ctx && nvg_egl_make_current(e, dpy, pb, pb, ctx);
    step("egl_context", ok, NULL);
    if (!ok) return 1;

    /* 3. the takeover: Apple's table, NVIDIA's entries */
    unsigned char served[NVGGL_MEMBERS];
    int n = nvggl_fill_dispatch(&cgl->disp, nvg_egl_resolve, served);
    snprintf(why, sizeof why, "served=%d of %d", n, NVGGL_MEMBERS);
    step("fill_dispatch", n > 0, why);
    const char *ren = (const char *)glGetString(GL_RENDERER), *ver = (const char *)glGetString(GL_VERSION);
    printf("CGL_PROBE info after renderer=\"%s\" version=\"%s\"\n", ren ? ren : "", ver ? ver : "");
    step("renderer_is_nvidia", ren && strstr(ren, "NVIDIA"), NULL);

    /* 4. a triangle through plain gl* calls, read back */
    GLuint fbo, rb, vao, prog = glCreateProgram(); GLint st;
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    step("fbo", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, NULL);
    const char *src[2] = { VS, FS }; const GLenum ty[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    for (int i = 0; i < 2; i++) {
        GLuint s = glCreateShader(ty[i]); glShaderSource(s, 1, &src[i], NULL); glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &st); step(i ? "compile_fs" : "compile_vs", st, NULL); glAttachShader(prog, s);
    }
    glLinkProgram(prog); glGetProgramiv(prog, GL_LINK_STATUS, &st); step("link", st, NULL);
    glViewport(0, 0, 64, 64); glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog); glGenVertexArrays(1, &vao); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, 3);
    static unsigned char px[64 * 64 * 4];
    glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, px); glFinish();
    unsigned tri = 0, bg = 0;
    for (int i = 0; i < 64 * 64; i++) {
        const unsigned char *p = px + 4 * i;
        if (p[0] == 255 && p[1] >= 127 && p[1] <= 128 && !p[2] && p[3] == 255) tri++;
        else if (!p[0] && !p[1] && p[2] == 255 && p[3] == 255) bg++;
    }
    snprintf(why, sizeof why, "triangle=%u background=%u glError=0x%x", tri, bg, glGetError());
    step("draw_readback", tri == 1352 && tri + bg == 64 * 64, why);
    printf("CGL_PROBE %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
