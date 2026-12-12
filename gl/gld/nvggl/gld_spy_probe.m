// SPDX-License-Identifier: Apache-2.0
// NVGGL E4b-0: an ordinary accelerated OpenGL app (NSOpenGLView, 4.1 core, no software fallback) whose renderer
// bundle is whatever NVGAccelerator publishes in IOGLBundleName. It draws an orange triangle on blue for 120 frames,
// reads the back buffer before each flush, and says which renderer drew and whether NVGGL.bundle is mapped in it.
// With NVGGL published (sudo nvga_ctl publish nvgl), the GLD calls it causes are in the unified log (nvggl.c).
//   gl/gld/nvggl/build/gld_spy_probe
#import <Cocoa/Cocoa.h>
#include <OpenGL/gl3.h>
#include <mach-o/dyld.h>
#include <string.h>

static const char *vs = "#version 410 core\nlayout(location=0) in vec2 p;\nvoid main(){gl_Position=vec4(p,0,1);}\n";
static const char *fs = "#version 410 core\nout vec4 c;\nvoid main(){c=vec4(1.0,0.5,0.0,1.0);}\n";

static GLuint shader(GLenum t, const char *src)
{
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        printf("GLD_SPY_PROBE step=compile FAIL %s\n", log);
    }
    return s;
}

static int nvggl_mapped(void)
{
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const char *n = _dyld_get_image_name(i);
        if (n && strstr(n, "/NVGGL.bundle/"))
            return 1;
    }
    return 0;
}

int main(void)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSOpenGLPixelFormatAttribute at[] = { NSOpenGLPFAAccelerated, NSOpenGLPFANoRecovery, NSOpenGLPFADoubleBuffer,
                                              NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion4_1Core,
                                              NSOpenGLPFAColorSize, 24, NSOpenGLPFAAlphaSize, 8, 0 };
        NSOpenGLPixelFormat *pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:at];
        if (!pf) {
            printf("GLD_SPY_PROBE step=pixel_format FAIL (no accelerated 4.1 core renderer) nvggl=%d\n", nvggl_mapped());
            return 1;
        }
        NSRect r = NSMakeRect(200, 200, 256, 256);
        NSWindow *w = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled
                                                    backing:NSBackingStoreBuffered defer:NO];
        w.title = @"NVGGL gld_spy_probe";
        NSOpenGLView *v = [[NSOpenGLView alloc] initWithFrame:NSMakeRect(0, 0, 256, 256) pixelFormat:pf];
        v.wantsBestResolutionOpenGLSurface = NO;
        w.contentView = v;
        [w makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        NSOpenGLContext *ctx = v.openGLContext;
        [ctx makeCurrentContext];
        printf("GLD_SPY_PROBE renderer=\"%s\" version=\"%s\" nvggl=%d\n", (const char *) glGetString(GL_RENDERER),
               (const char *) glGetString(GL_VERSION), nvggl_mapped());
        GLuint p = glCreateProgram();
        glAttachShader(p, shader(GL_VERTEX_SHADER, vs));
        glAttachShader(p, shader(GL_FRAGMENT_SHADER, fs));
        glLinkProgram(p);
        GLuint vao, vbo;
        const float tri[] = { -0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f };
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glEnableVertexAttribArray(0);
        int good = 0, frames = 120;
        GLint vp[4];
        for (int f = 0; f < frames; f++) {
            NSEvent *ev;
            while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]))
                [NSApp sendEvent:ev];
            [ctx update];
            glGetIntegerv(GL_VIEWPORT, vp);
            glClearColor(0.0f, 0.2f, 0.8f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(p);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            unsigned char c[4] = { 0 }, k[4] = { 0 };
            glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
            glReadPixels(1, vp[3] - 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, k);
            good += c[0] == 255 && c[1] >= 126 && c[1] <= 129 && c[2] == 0 && k[0] == 0 && k[2] >= 203 && k[2] <= 205;
            [ctx flushBuffer];
            usleep(16000);
        }
        GLenum e = glGetError();
        printf("GLD_SPY_PROBE frames=%d good=%d glerror=0x%x viewport=%dx%d nvggl=%d\n", frames, good, e, vp[2], vp[3],
               nvggl_mapped());
        printf("GLD_SPY_PROBE %s\n", good == frames && !e ? "PASS" : "FAIL");
        return good == frames && !e ? 0 : 1;
    }
}
