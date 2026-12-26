/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGGL E4a probe (macOS): NVIDIA's GL on screen in an ordinary window, with no Apple GL at all. NVIDIA's EGL context
 * (pbuffer) draws a rotating triangle into an FBO; the GPU copies each frame into one of two IOSurfaces whose own video
 * memory GL imported (GL_EXT_memory_object_fd, as in GL-E2); SURF_DIRTY tells the kernel the GPU wrote it; the window's
 * layer shows that IOSurface (WindowServer composites it like any app's). Every 30th frame the CPU reads the surface
 * back and checks the triangle's centre colour. Prints GLWIN_PROBE <step> PASS|FAIL and the frame rate. */
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <IOSurface/IOSurface.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "nvg_egl.h"
#include "nvg_api.h"
#include "nvg_binding_abi.h"

#define W 512
#define H 512
#define ROW (W * 4)
#define BYTES ((uint64_t)ROW * H)
#define FRAMES 300

typedef unsigned int GLuint, GLenum; typedef int GLint, GLsizei; typedef float GLfloat; typedef char GLchar;
static int fails;
static void step(const char *n, int ok, const char *d) { printf("GLWIN_PROBE %s %s%s%s\n", n, ok ? "PASS" : "FAIL", d ? " " : "", d ? d : ""); if (!ok) fails++; }
#define P(R, n, A) R (*n)A = (R (*)A)nvg_egl_proc(e, #n); if (!n) { step("proc", 0, #n); return 1; }

static const char *VS = "#version 330 core\nuniform float a;\n"
    "void main(){ vec2 p[3]=vec2[3](vec2(-0.8,-0.6),vec2(0.8,-0.6),vec2(0.0,0.8)); vec2 q=p[gl_VertexID]*0.9;"
    " float c=cos(a), s=sin(a); gl_Position=vec4(c*q.x-s*q.y, s*q.x+c*q.y, 0.0, 1.0); }\n";
static const char *FS = "#version 330 core\nout vec4 o; void main(){ o=vec4(1.0,0.5,0.0,1.0); }\n";

static IOSurfaceRef make_surface(void) {
    int v[5] = { W, H, 4, ROW, 'BGRA' };
    const CFStringRef k[5] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow, kIOSurfacePixelFormat };
    CFNumberRef n[5]; for (int i = 0; i < 5; i++) n[i] = CFNumberCreate(NULL, kCFNumberIntType, &v[i]);
    CFDictionaryRef d = CFDictionaryCreate(NULL, (const void **)k, (const void **)n, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOSurfaceRef s = IOSurfaceCreate(d);
    CFRelease(d); for (int i = 0; i < 5; i++) CFRelease(n[i]);
    return s;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

int main(void) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    char why[256];
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, W, H)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    win.title = @"NVGGL: GL de NVIDIA";
    NSView *view = win.contentView; view.wantsLayer = YES;
    CALayer *layer = view.layer;
    layer.contentsGravity = kCAGravityResize;
    layer.affineTransform = CGAffineTransformMakeScale(1, -1);   /* GL's rows go bottom-up */
    [win makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; [NSApp finishLaunching];

    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvggl-window" };
    nvg_runtime *rt = NULL; nvg_egl_entry ee = { { NVG_STRUCT_EGL_ENTRY, sizeof ee }, 0 }; nvg_egl *e = NULL;
    nvg_surface_entry se = { { NVG_STRUCT_SURFACE_ENTRY, sizeof se }, 0, 0, 0, 0, 0 };
    int ok = nvg_runtime_open(&oi, &rt) == NVG_OK && nvg_runtime_egl(rt, &ee) == NVG_OK && nvg_runtime_surface(rt, &se) == NVG_OK &&
             nvg_egl_open((nvg_egl_main_fn)ee.egl_main, &e, why, sizeof why) == 0;
    step("runtime", ok, ok ? NULL : (rt ? nvg_runtime_error(rt) : nvg_runtime_error(NULL)));
    if (!ok) return 1;
    P(EGLBoolean, eglQueryDevicesEXT, (EGLint, EGLDeviceEXT *, EGLint *))
    P(EGLBoolean, eglInitialize, (EGLDisplay, EGLint *, EGLint *))
    P(EGLBoolean, eglChooseConfig, (EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *))
    P(EGLSurface, eglCreatePbufferSurface, (EGLDisplay, EGLConfig, const EGLint *))
    P(EGLContext, eglCreateContext, (EGLDisplay, EGLConfig, EGLContext, const EGLint *))
    EGLDeviceEXT dev; EGLint nd = 0, ma, mi, nc = 0; EGLConfig cfg;
    const EGLint ca[] = { 0x3033, 1, 0x3040, 8, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    const EGLint sa[] = { 0x3057, 16, 0x3056, 16, 0x3038 };
    const EGLint xa[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 };
    EGLDisplay dpy = eglQueryDevicesEXT(1, &dev, &nd) && nd ? nvg_egl_imports(e)->getPlatformDisplay(0x313F, dev, NULL) : NULL;
    ok = dpy && eglInitialize(dpy, &ma, &mi) && nvg_egl_bind_api(e, 0x30A2) && eglChooseConfig(dpy, ca, &cfg, 1, &nc) && nc == 1;
    EGLSurface pb = ok ? eglCreatePbufferSurface(dpy, cfg, sa) : NULL;
    EGLContext ctx = pb ? eglCreateContext(dpy, cfg, NULL, xa) : NULL;
    ok = ctx && nvg_egl_make_current(e, dpy, pb, pb, ctx);
    step("egl_context", ok, NULL);
    if (!ok) return 1;

    P(GLenum, glGetError, (void)) P(void, glGenFramebuffers, (GLsizei, GLuint *)) P(void, glBindFramebuffer, (GLenum, GLuint))
    P(void, glGenRenderbuffers, (GLsizei, GLuint *)) P(void, glBindRenderbuffer, (GLenum, GLuint))
    P(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) P(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))
    P(GLenum, glCheckFramebufferStatus, (GLenum)) P(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
    P(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) P(void, glClear, (GLuint))
    P(GLuint, glCreateShader, (GLenum)) P(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))
    P(void, glCompileShader, (GLuint)) P(GLuint, glCreateProgram, (void)) P(void, glAttachShader, (GLuint, GLuint))
    P(void, glLinkProgram, (GLuint)) P(void, glGetProgramiv, (GLuint, GLenum, GLint *)) P(void, glUseProgram, (GLuint))
    P(GLint, glGetUniformLocation, (GLuint, const GLchar *)) P(void, glUniform1f, (GLint, GLfloat))
    P(void, glGenVertexArrays, (GLsizei, GLuint *)) P(void, glBindVertexArray, (GLuint)) P(void, glDrawArrays, (GLenum, GLint, GLsizei))
    P(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) P(void, glFinish, (void))
    P(void, glCreateMemoryObjectsEXT, (GLsizei, GLuint *)) P(void, glImportMemoryFdEXT, (GLuint, uint64_t, GLenum, GLint))
    P(void, glGenBuffers, (GLsizei, GLuint *)) P(void, glBindBuffer, (GLenum, GLuint))
    P(void, glBufferStorageMemEXT, (GLenum, ptrdiff_t, GLuint, uint64_t)) P(void, glPixelStorei, (GLenum, GLint))

    /* two surfaces, each a GL buffer over its own video memory */
    IOSurfaceRef surf[2]; GLuint pbo[2]; uint32_t block[2];
    for (int i = 0; i < 2; i++) {
        surf[i] = make_surface();
        const uint32_t id = surf[i] ? IOSurfaceGetID(surf[i]) : 0;
        const int fd = id ? se.vram_fd(id, 0, BYTES) : -1;
        GLuint mem = 0; uint32_t st = UINT32_MAX; block[i] = 0;
        if (fd >= 0) { glCreateMemoryObjectsEXT(1, &mem); glImportMemoryFdEXT(mem, BYTES, 0x9586, fd); }
        ok = fd >= 0 && glGetError() == 0 && !se.refresh(id, 0, BYTES, &st, &block[i]) && !st && block[i];
        if (ok) { glGenBuffers(1, &pbo[i]); glBindBuffer(0x88EB, pbo[i]); glBufferStorageMemEXT(0x88EB, (ptrdiff_t)BYTES, mem, 0); ok = glGetError() == 0; glBindBuffer(0x88EB, 0); }
        snprintf(why, sizeof why, "surface=%u errno=%d block=0x%x", id, fd < 0 ? se.error() : 0, block[i]);
        step(i ? "surface_b" : "surface_a", ok, why);
        if (!ok) return 1;
    }
    GLuint fbo, rb, vao, prog = glCreateProgram(); GLint st = 0;
    glGenFramebuffers(1, &fbo); glBindFramebuffer(0x8D40, fbo); glGenRenderbuffers(1, &rb); glBindRenderbuffer(0x8D41, rb);
    glRenderbufferStorage(0x8D41, 0x8058, W, H); glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, rb);
    step("fbo", glCheckFramebufferStatus(0x8D40) == 0x8CD5, NULL);
    const char *src[2] = { VS, FS }; const GLenum ty[2] = { 0x8B31, 0x8B30 };
    for (int i = 0; i < 2; i++) { GLuint s = glCreateShader(ty[i]); glShaderSource(s, 1, &src[i], NULL); glCompileShader(s); glAttachShader(prog, s); }
    glLinkProgram(prog); glGetProgramiv(prog, 0x8B82, &st); step("link", st, NULL);
    const GLint ua = glGetUniformLocation(prog, "a");
    glUseProgram(prog); glGenVertexArrays(1, &vao); glBindVertexArray(vao); glViewport(0, 0, W, H);

    unsigned checked = 0, good = 0; double t0 = now(), gpu = 0;
    for (int f = 0; f < FRAMES && win.isVisible; f++) {
        const int i = f & 1; const double t1 = now();
        glClearColor(0.05f, 0.1f, 0.3f, 1); glClear(0x4000);
        glUniform1f(ua, (float)f * 0.03f); glDrawArrays(4, 0, 3);
        glBindBuffer(0x88EB, pbo[i]); glPixelStorei(0x0D02, W);
        glReadPixels(0, 0, W, H, 0x80E1, 0x1401, NULL); glBindBuffer(0x88EB, 0); glFinish();
        uint32_t dst = UINT32_MAX;
        const int de = se.dirty(IOSurfaceGetID(surf[i]), 0, block[i], &dst);
        gpu += now() - t1;
        if (de || dst) { snprintf(why, sizeof why, "frame=%d rc=%d status=0x%x", f, de, dst); step("dirty", 0, why); break; }
        if (f % 30 == 0) {   /* the centre is inside the triangle at every angle: orange, BGRA */
            checked++;
            if (!IOSurfaceLock(surf[i], kIOSurfaceLockReadOnly, NULL)) {
                const unsigned char *p = (const unsigned char *)IOSurfaceGetBaseAddress(surf[i]) + (H / 2) * ROW + (W / 2) * 4;
                good += p[0] == 0 && p[1] >= 127 && p[1] <= 128 && p[2] == 255 && p[3] == 255;
                IOSurfaceUnlock(surf[i], kIOSurfaceLockReadOnly, NULL);
            }
        }
        [CATransaction begin]; [CATransaction setDisableActions:YES];
        layer.contents = (__bridge id)surf[i];
        [CATransaction commit]; [CATransaction flush];
        NSEvent *ev; while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES])) [NSApp sendEvent:ev];
        const double left = t0 + (f + 1) / 60.0 - now();   /* paced: the window stays up ~5 s, long enough to be seen */
        if (left > 0) [NSThread sleepForTimeInterval:left];
    }
    const double secs = now() - t0;
    snprintf(why, sizeof why, "frames=%d seconds=%.2f fps=%.1f gl_ms_per_frame=%.2f", FRAMES, secs, FRAMES / secs, gpu * 1000 / FRAMES);
    step("frames", !fails, why);
    snprintf(why, sizeof why, "checked=%u good=%u", checked, good);
    step("cpu_check", checked && good == checked, why);
    printf("GLWIN_PROBE %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
} }
