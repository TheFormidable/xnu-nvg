/* SPDX-License-Identifier: Apache-2.0
 *
 * NVGGL GL-E1 probe: NVIDIA's own OpenGL (libEGL_nvidia + libnvidia-eglcore) from the process's ELF runtime, with no
 * window system: EGL device platform, a pbuffer config, a GL context, a triangle drawn into a framebuffer object and
 * read back by the CPU. Prints EGL_PROBE <step> ... PASS|FAIL and exits 0 only when every step passes. */
#include "nvg_egl.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EGL_TRUE 1
#define EGL_NONE 0x3038
#define EGL_PLATFORM_DEVICE_EXT 0x313F
#define EGL_SURFACE_TYPE 0x3033
#define EGL_PBUFFER_BIT 0x0001
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_BIT 0x0008
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_ALPHA_SIZE 0x3021
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_OPENGL_API 0x30A2
#define EGL_VENDOR 0x3053
#define EGL_VERSION 0x3054
#define EGL_EXTENSIONS 0x3055
#define EGL_CONTEXT_MAJOR_VERSION 0x3098
#define EGL_CONTEXT_MINOR_VERSION 0x30FB
#define EGL_CONTEXT_OPENGL_PROFILE_MASK 0x30FD
#define EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT 0x1

#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_TRIANGLES 0x0004
#define GL_RGBA 0x1908
#define GL_RGBA8 0x8058
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_NO_ERROR 0

#define W 64
#define H 64

typedef unsigned int GLuint, GLenum, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef char GLchar;

static int fails;
static void step(const char *name, int ok, const char *detail) {
    printf("EGL_PROBE %s %s%s%s\n", name, ok ? "PASS" : "FAIL", detail ? " " : "", detail ? detail : "");
    if (!ok) fails++;
}
#define P(R, n, A) R (*n)A = (R (*)A)nvg_egl_proc(e, #n); if (!n) { printf("EGL_PROBE proc FAIL %s\n", #n); return 1; }

static const char *VS = "#version 330 core\n"
    "void main(){ vec2 p[3]=vec2[3](vec2(-0.8,-0.8),vec2(0.8,-0.8),vec2(0.0,0.8));"
    " gl_Position=vec4(p[gl_VertexID],0.0,1.0); }\n";
static const char *FS = "#version 330 core\nout vec4 c; void main(){ c=vec4(1.0,0.5,0.0,1.0); }\n";

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    char why[256];
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvggl-egl" };
    nvg_runtime *rt = NULL;
    nvg_result r = nvg_runtime_open(&oi, &rt);
    snprintf(why, sizeof why, "%d %s", r, r ? nvg_runtime_error(NULL) : "");
    step("runtime", r == NVG_OK, r ? why : NULL);
    if (r) return 1;
    nvg_egl_entry ee = { { NVG_STRUCT_EGL_ENTRY, sizeof ee }, 0 };
    r = nvg_runtime_egl(rt, &ee);
    step("egl_entry", r == NVG_OK, r ? nvg_runtime_error(rt) : NULL);
    if (r) return 1;
    nvg_egl *e = NULL;
    int rc = nvg_egl_open((nvg_egl_main_fn)ee.egl_main, &e, why, sizeof why);
    step("egl_main", rc == 0, rc ? why : NULL);
    if (rc) return 1;

    P(EGLBoolean, eglInitialize, (EGLDisplay, EGLint *, EGLint *))
    P(const char *, eglQueryString, (EGLDisplay, EGLint))
    P(EGLint, eglGetError, (void))
    P(EGLBoolean, eglChooseConfig, (EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *))
    P(EGLSurface, eglCreatePbufferSurface, (EGLDisplay, EGLConfig, const EGLint *))
    P(EGLContext, eglCreateContext, (EGLDisplay, EGLConfig, EGLContext, const EGLint *))
    P(EGLBoolean, eglDestroyContext, (EGLDisplay, EGLContext))
    P(EGLBoolean, eglDestroySurface, (EGLDisplay, EGLSurface))
    P(EGLBoolean, eglTerminate, (EGLDisplay))
    P(EGLBoolean, eglQueryDevicesEXT, (EGLint, EGLDeviceEXT *, EGLint *))

    EGLDeviceEXT devs[4]; EGLint ndev = 0;
    EGLBoolean ok = eglQueryDevicesEXT(4, devs, &ndev);
    snprintf(why, sizeof why, "devices=%d err=0x%x", ndev, ok ? 0 : eglGetError());
    step("devices", ok && ndev >= 1, why);
    if (!ok || ndev < 1) return 1;
    EGLDisplay dpy = nvg_egl_imports(e)->getPlatformDisplay(EGL_PLATFORM_DEVICE_EXT, devs[0], NULL);
    EGLint maj = 0, min = 0;
    ok = dpy && eglInitialize(dpy, &maj, &min);
    snprintf(why, sizeof why, "EGL %d.%d err=0x%x", maj, min, ok ? 0 : eglGetError());
    step("initialize", ok, why);
    if (!ok) return 1;
    printf("EGL_PROBE info vendor=\"%s\" version=\"%s\"\n", eglQueryString(dpy, EGL_VENDOR), eglQueryString(dpy, EGL_VERSION));
    const char *xs = eglQueryString(dpy, EGL_EXTENSIONS);
    printf("EGL_PROBE info extensions=\"%s\"\n", xs ? xs : "");

    ok = nvg_egl_bind_api(e, EGL_OPENGL_API);
    step("bind_api", ok, NULL);
    if (!ok) return 1;
    const EGLint ca[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8,
                          EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    EGLConfig cfg = NULL; EGLint ncfg = 0;
    ok = eglChooseConfig(dpy, ca, &cfg, 1, &ncfg) && ncfg == 1;
    step("config", ok, NULL);
    if (!ok) return 1;
    const EGLint sa[] = { EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE };
    EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, sa);
    snprintf(why, sizeof why, "err=0x%x", pb ? 0 : eglGetError());
    step("pbuffer", pb != NULL, why);
    if (!pb) return 1;
    const EGLint xa[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
                          EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, cfg, NULL, xa);
    snprintf(why, sizeof why, "err=0x%x", ctx ? 0 : eglGetError());
    step("context", ctx != NULL, why);
    if (!ctx) return 1;
    ok = nvg_egl_make_current(e, dpy, pb, pb, ctx);
    snprintf(why, sizeof why, "err=0x%x", ok ? 0 : eglGetError());
    step("make_current", ok, why);
    if (!ok) return 1;

    P(const char *, glGetString, (GLenum))
    P(GLenum, glGetError, (void))
    P(void, glGenFramebuffers, (GLsizei, GLuint *))
    P(void, glBindFramebuffer, (GLenum, GLuint))
    P(void, glGenRenderbuffers, (GLsizei, GLuint *))
    P(void, glBindRenderbuffer, (GLenum, GLuint))
    P(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei))
    P(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))
    P(GLenum, glCheckFramebufferStatus, (GLenum))
    P(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
    P(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat))
    P(void, glClear, (GLbitfield))
    P(GLuint, glCreateShader, (GLenum))
    P(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))
    P(void, glCompileShader, (GLuint))
    P(void, glGetShaderiv, (GLuint, GLenum, GLint *))
    P(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *))
    P(GLuint, glCreateProgram, (void))
    P(void, glAttachShader, (GLuint, GLuint))
    P(void, glLinkProgram, (GLuint))
    P(void, glGetProgramiv, (GLuint, GLenum, GLint *))
    P(void, glUseProgram, (GLuint))
    P(void, glGenVertexArrays, (GLsizei, GLuint *))
    P(void, glBindVertexArray, (GLuint))
    P(void, glDrawArrays, (GLenum, GLint, GLsizei))
    P(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))
    P(void, glFinish, (void))

    const char *ren = glGetString(GL_RENDERER), *ver = glGetString(GL_VERSION);
    printf("EGL_PROBE info gl_vendor=\"%s\" renderer=\"%s\" version=\"%s\" glsl=\"%s\"\n", glGetString(GL_VENDOR),
           ren ? ren : "", ver ? ver : "", glGetString(GL_SHADING_LANGUAGE_VERSION));
    step("gl_strings", ren && ver, NULL);

    GLuint fbo = 0, rb = 0, vao = 0;
    glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    step("fbo", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, NULL);

    GLuint sh[2], prog = glCreateProgram(); GLint st = 0; char log[512];
    const char *src[2] = { VS, FS }; const GLenum ty[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    for (int i = 0; i < 2; i++) {
        sh[i] = glCreateShader(ty[i]); glShaderSource(sh[i], 1, &src[i], NULL); glCompileShader(sh[i]);
        glGetShaderiv(sh[i], GL_COMPILE_STATUS, &st);
        log[0] = 0; if (!st) glGetShaderInfoLog(sh[i], sizeof log, NULL, log);
        step(i ? "compile_fs" : "compile_vs", st != 0, st ? NULL : log);
        glAttachShader(prog, sh[i]);
    }
    glLinkProgram(prog); glGetProgramiv(prog, GL_LINK_STATUS, &st);
    step("link", st != 0, NULL);

    glViewport(0, 0, W, H);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    static unsigned char px[W * H * 4];
    memset(px, 0x5a, sizeof px);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glFinish();
    GLenum ge = glGetError();
    /* Expected coverage, computed on the CPU from the same triangle: pixel centres inside the edges. */
    unsigned tri = 0, bg = 0, bad = 0, expect_tri = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            double fx = (x + 0.5) / W * 2 - 1, fy = (y + 0.5) / H * 2 - 1;
            double l = (fy + 0.8) / 1.6;            /* 0 at the base, 1 at the apex */
            int inside = fy > -0.8 && fy < 0.8 && fx > -0.8 * (1 - l) && fx < 0.8 * (1 - l);
            int edge = !inside && (fy > -0.85 && fy < 0.85 && fx > -0.85 * (1 - l) - 0.05 && fx < 0.85 * (1 - l) + 0.05);
            const unsigned char *p = px + 4 * (y * W + x);
            int orange = p[0] == 255 && p[1] >= 127 && p[1] <= 128 && p[2] == 0 && p[3] == 255;
            int blue = p[0] == 0 && p[1] == 0 && p[2] == 255 && p[3] == 255;
            expect_tri += inside;
            if (orange) tri++; else if (blue) bg++;
            if ((inside && !orange) || (!inside && !edge && !blue) || (!orange && !blue)) bad++;
        }
    snprintf(why, sizeof why, "triangle=%u expected~%u background=%u wrong=%u glError=0x%x", tri, expect_tri, bg, bad, ge);
    step("draw_readback", ge == GL_NO_ERROR && bad == 0 && tri > 0 && tri + bg == W * H, why);

    nvg_egl_make_current(e, dpy, NULL, NULL, NULL);
    eglDestroyContext(dpy, ctx); eglDestroySurface(dpy, pb); eglTerminate(dpy);
    nvg_egl_close(e);
    printf("EGL_PROBE %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
