// SPDX-License-Identifier: GPL-3.0-only
// NVGGL E4b-0: an ordinary accelerated OpenGL app (NSOpenGLView, 4.1 core, no software fallback) whose renderer
// bundle is whatever NVGAccelerator publishes in IOGLBundleName. It draws an orange triangle on blue for 120 frames (resized to 384x320 half way),
// reads the back buffer before each flush, and says which renderer drew and whether NVGGL.bundle is mapped in it.
// With NVGGL published (sudo nvga_ctl publish nvgl), the GLD calls it causes are in the unified log (nvggl.c).
//   gl/gld/nvggl/build/gld_spy_probe
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <mach-o/dyld.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>

/* options from argv[2] on (argv[2] may also be the WxH size; K1 15-dic, Chess crashed on its first zero-copy present while this probe did not; one variable each):
 *   legacy  a legacy (2.1) pixel format drawn with fixed function, as Chess: NVIDIA's compatibility profile
 *   second  an offscreen CGL context made current from here first (Chess has two: NVIDIA's objects shared)
 *   depth   a 24-bit depth buffer in the pixel format, as Chess
 *   metal   a Metal device and a buffer before any GL (Chess maps NVGMetal; ronda 11: the probe did not)
 *   msaa    a 4-sample pixel format: the resolved edge must have mixed pixels; with depth, framebuffer 0's depth is
 *           read back as Chess picks (glReadPixels GL_DEPTH_COMPONENT/GL_FLOAT under the cursor): reinicio14, 0x502
 *   retina  wantsBestResolutionOpenGLSurface: the viewport must be the backing size
 *   big     the window starts at the WxH size */
static int has_opt(int argc, char **argv, const char *o)
{
    for (int i = 2; i < argc; i++)   /* an option can follow the frame count directly: "120 msaa" */
        if (!strcmp(argv[i], o))
            return 1;
    return 0;
}
static void (*p_begin)(GLenum), (*p_end)(void), (*p_color3f)(GLfloat, GLfloat, GLfloat), (*p_vertex2f)(GLfloat, GLfloat);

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
        if (n && (strstr(n, "/NVGGL.bundle/") || strstr(n, "/GPUBundles/NVGGL")))
            return 1;
    }
    return 0;
}

/* every renderer CGL knows for all displays, and the GL renderer images mapped so far */
static void list_renderers(void)
{
    CGLRendererInfoObj ri;
    GLint n = 0;
    CGLError e = CGLQueryRendererInfo(0xffffffff, &ri, &n);
    printf("GLD_SPY_PROBE renderers=%d err=%d\n", (int) n, (int) e);
    for (GLint i = 0; !e && i < n; i++) {
        GLint id = 0, acc = 0, online = 0, mask = 0, ver = 0, vram = 0;
        CGLDescribeRenderer(ri, i, kCGLRPRendererID, &id);
        CGLDescribeRenderer(ri, i, kCGLRPAccelerated, &acc);
        CGLDescribeRenderer(ri, i, kCGLRPOnline, &online);
        CGLDescribeRenderer(ri, i, kCGLRPDisplayMask, &mask);
        CGLDescribeRenderer(ri, i, kCGLRPMajorGLVersion, &ver);
        CGLDescribeRenderer(ri, i, kCGLRPVideoMemoryMegabytes, &vram);
        printf("GLD_SPY_PROBE renderer[%d] id=0x%08x accelerated=%d online=%d displays=0x%x gl_major=%d vram_mb=%d\n",
               (int) i, (unsigned) id, (int) acc, (int) online, (unsigned) mask, (int) ver, (int) vram);
    }
    if (!e)
        CGLDestroyRendererInfo(ri);
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const char *m = _dyld_get_image_name(i);
        if (m && (strstr(m, "Renderer") || strstr(m, "NVGGL") || strstr(m, "GLEngine") || strstr(m, "GLDriver")))
            printf("GLD_SPY_PROBE image %s\n", m);
    }
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        list_renderers();
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        const int legacy = has_opt(argc, argv, "legacy"), second = has_opt(argc, argv, "second"), depth = has_opt(argc, argv, "depth");
        const int metal = has_opt(argc, argv, "metal");
        /* msaa: a 4-sample pixel format (framebuffer 0 multisampled, resolved at present and glReadPixels), checked by a
         * slanted edge that must have mixed pixels; retina: wantsBestResolutionOpenGLSurface, the viewport must be the
         * backing size (view points x backingScaleFactor) */
        const int msaa = has_opt(argc, argv, "msaa"), retina = has_opt(argc, argv, "retina");
        printf("GLD_SPY_PROBE options legacy=%d second=%d depth=%d metal=%d msaa=%d retina=%d\n", legacy, second, depth, metal,
               msaa, retina);
        if (metal) {
            id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
            id<MTLBuffer> mb = [dev newBufferWithLength:4 << 20 options:MTLResourceStorageModeShared];
            id<MTLCommandQueue> q = [dev newCommandQueue];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl fillBuffer:mb range:NSMakeRange(0, 4 << 20) value:7];
            [bl endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            printf("GLD_SPY_PROBE metal device \"%s\" buffer %s status %d\n", dev ? dev.name.UTF8String : "none",
                   mb ? "ok" : "nil", (int) cb.status);
        }
        NSOpenGLPixelFormatAttribute at[24] = { NSOpenGLPFAAccelerated, NSOpenGLPFANoRecovery, NSOpenGLPFADoubleBuffer,
                                                NSOpenGLPFAColorSize, 24, NSOpenGLPFAAlphaSize, 8 };
        int na = 7;
        if (!legacy)
            at[na++] = NSOpenGLPFAOpenGLProfile, at[na++] = NSOpenGLProfileVersion4_1Core;
        if (depth)
            at[na++] = NSOpenGLPFADepthSize, at[na++] = 24;
        if (msaa)
            at[na++] = NSOpenGLPFAMultisample, at[na++] = NSOpenGLPFASampleBuffers, at[na++] = 1, at[na++] = NSOpenGLPFASamples,
            at[na++] = 4;
        at[na] = 0;
        if (legacy) {
            void *gl = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY);
            *(void **) &p_begin = dlsym(gl, "glBegin");
            *(void **) &p_end = dlsym(gl, "glEnd");
            *(void **) &p_color3f = dlsym(gl, "glColor3f");
            *(void **) &p_vertex2f = dlsym(gl, "glVertex2f");
        }
        if (second) {   /* offscreen, current before the window's, from this image */
            CGLPixelFormatAttribute ca[] = { kCGLPFAAccelerated, kCGLPFANoRecovery, kCGLPFAColorSize, 24,
                                             legacy ? 0 : kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute) kCGLOGLPVersion_GL4_Core, 0 };
            CGLPixelFormatObj cpf = NULL;
            CGLContextObj off = NULL;
            GLint cn = 0;
            if (!CGLChoosePixelFormat(ca, &cpf, &cn) && cpf && !CGLCreateContext(cpf, NULL, &off) && !CGLSetCurrentContext(off)) {
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                glFlush();
                printf("GLD_SPY_PROBE second context %p version=\"%s\"\n", (void *) off, (const char *) glGetString(GL_VERSION));
            } else
                printf("GLD_SPY_PROBE second context FAIL\n");
        }
        NSOpenGLPixelFormat *pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:at];
        if (!pf) {
            printf("GLD_SPY_PROBE step=pixel_format FAIL (no accelerated 4.1 core renderer) nvggl=%d\n", nvggl_mapped());
            return 1;
        }
        /* "big": the window starts at argv[2]'s size, so the first zero-copy surface is the large one (Chess's
         * first surface is 1081x828; here it was 256x256, then 1081x828) */
        int bw = 256, bh = 256;
        if (has_opt(argc, argv, "big") && argc > 2 && sscanf(argv[2], "%dx%d", &bw, &bh) != 2)
            bw = bh = 256;
        printf("GLD_SPY_PROBE initial size %dx%d\n", bw, bh);
        NSRect r = NSMakeRect(100, 100, bw, bh);
        NSWindow *w = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled
                                                    backing:NSBackingStoreBuffered defer:NO];
        w.title = @"NVGGL gld_spy_probe";
        NSOpenGLView *v = [[NSOpenGLView alloc] initWithFrame:NSMakeRect(0, 0, bw, bh) pixelFormat:pf];
        v.wantsBestResolutionOpenGLSurface = retina ? YES : NO;
        w.contentView = v;
        [w makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        NSOpenGLContext *ctx = v.openGLContext;
        [ctx makeCurrentContext];
        /* as an NSOpenGLView subclass would in prepareOpenGL: the drawable is attached before the app's GL objects */
        for (int i = 0; i < 3; i++) {
            NSEvent *ev;
            while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]))
                [NSApp sendEvent:ev];
            [ctx setView:v];
            [ctx update];
            usleep(16000);
        }
        printf("GLD_SPY_PROBE cgl %p (NSOpenGLContext CGL %p)\n", (void *) CGLGetCurrentContext(), (void *) ctx.CGLContextObj);
        printf("GLD_SPY_PROBE renderer=\"%s\" version=\"%s\" nvggl=%d\n", (const char *) glGetString(GL_RENDERER),
               (const char *) glGetString(GL_VERSION), nvggl_mapped());
        GLuint p = 0;
        GLint linked = 1;
        if (!legacy) {
        p = glCreateProgram();
        glAttachShader(p, shader(GL_VERTEX_SHADER, vs));
        glAttachShader(p, shader(GL_FRAGMENT_SHADER, fs));
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &linked);
        }
        if (!linked) {
            char log[512];
            glGetProgramInfoLog(p, sizeof log, NULL, log);
            printf("GLD_SPY_PROBE step=link FAIL %s\n", log);
        }
        GLuint vao, vbo;
        const float tri[] = { -0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f };
        if (!legacy) {
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glEnableVertexAttribArray(0);
        }
        int good = 0, frames = argc > 1 ? atoi(argv[1]) : 120;   /* show.sh: 600 (10 s at 60 Hz) */
        if (frames < 2) frames = 2;
        int rw = 384, rh = 320;   /* argv[2] "WxH": the size of the resize half way (K1 15-dic: Chess crashed at 1081x828) */
        if (argc > 2 && sscanf(argv[2], "%dx%d", &rw, &rh) != 2)
            rw = 384, rh = 320;
        GLint vp[4];
        for (int f = 0; f < frames; f++) {
            NSEvent *ev;
            while ((ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]))
                [NSApp sendEvent:ev];
            if (f == frames / 2) {   /* a window resize half way, as an app's reshape handles it */
                [w setContentSize:NSMakeSize(rw, rh)];
                [ctx update];
                glViewport(0, 0, rw, rh);
                printf("GLD_SPY_PROBE resize at frame %d to %dx%d\n", f, rw, rh);
            }
            [ctx update];
            glGetIntegerv(GL_VIEWPORT, vp);
            glClearColor(0.0f, 0.2f, 0.8f, 1.0f);
            if (msaa && depth) {   /* the triangle at z 0 (depth 0.5) over a depth of 1 */
                glClearDepth(1.0);
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LESS);
            }
            glClear(GL_COLOR_BUFFER_BIT | (msaa && depth ? GL_DEPTH_BUFFER_BIT : 0));
            if (legacy && p_begin) {
                p_color3f(1.0f, 0.5f, 0.0f);
                p_begin(GL_TRIANGLES);
                for (int i = 0; i < 3; i++)
                    p_vertex2f(tri[2 * i], tri[2 * i + 1]);
                p_end();
            } else {
                glUseProgram(p);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            unsigned char c[4] = { 0 }, k[4] = { 0 };
            glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
            glReadPixels(1, vp[3] - 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, k);
            if (f == 0)
                printf("GLD_SPY_PROBE frame 0 cgl %p glerror 0x%x viewport %d,%d,%d,%d\n", (void *) CGLGetCurrentContext(),
                       glGetError(), vp[0], vp[1], vp[2], vp[3]);
            if (f == 0 || f == frames / 2 || f == frames - 1)
                printf("GLD_SPY_PROBE frame %d centre %u,%u,%u,%u corner %u,%u,%u,%u\n", f, c[0], c[1], c[2], c[3], k[0], k[1],
                       k[2], k[3]);
            good += c[0] == 255 && c[1] >= 126 && c[1] <= 129 && c[2] == 0 && k[0] == 0 && k[2] >= 203 && k[2] <= 205;
            [ctx flushBuffer];
            usleep(16000);
        }
        int extra_ok = 1;
        if (msaa || retina) {   /* one more frame, read before its flush */
            [ctx update];
            const NSSize bk = [v convertSizeToBacking:v.bounds.size];
            if (retina)
                glViewport(0, 0, (GLsizei) bk.width, (GLsizei) bk.height);
            glGetIntegerv(GL_VIEWPORT, vp);
            glClearColor(0.0f, 0.2f, 0.8f, 1.0f);
            if (msaa && depth) {   /* the triangle at z 0 (depth 0.5) over a depth of 1 */
                glClearDepth(1.0);
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LESS);
            }
            glClear(GL_COLOR_BUFFER_BIT | (msaa && depth ? GL_DEPTH_BUFFER_BIT : 0));
            if (legacy && p_begin) {
                p_color3f(1.0f, 0.5f, 0.0f);
                p_begin(GL_TRIANGLES);
                for (int i = 0; i < 3; i++)
                    p_vertex2f(tri[2 * i], tri[2 * i + 1]);
                p_end();
            } else {
                glUseProgram(p);
                glDrawArrays(GL_TRIANGLES, 0, 3);
            }
            if (msaa) {
                GLint sb = 0, sn = 0;
                glGetIntegerv(GL_SAMPLE_BUFFERS, &sb);
                glGetIntegerv(GL_SAMPLES, &sn);
                int mixed = 0, rows = 0;
                unsigned char *row = malloc((size_t) vp[2] * 4);
                for (int y = vp[3] / 4; row && y < vp[3] * 3 / 4; y += 7, rows++) {   /* the two slanted edges cross these rows */
                    glReadPixels(0, y, vp[2], 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
                    for (int x = 0; x < vp[2]; x++)
                        mixed += row[4 * x] > 8 && row[4 * x] < 247;
                }
                free(row);
                printf("GLD_SPY_PROBE msaa sample_buffers=%d samples=%d mixed_edge_pixels=%d in %d rows\n", sb, sn, mixed, rows);
                extra_ok &= sb == 1 && sn >= 4 && mixed >= rows;   /* at least one antialiased pixel per edge row */
                if (depth) {
                    while (glGetError())
                        ;
                    GLfloat zc = -1, zk = -1;
                    glReadPixels(vp[2] / 2, vp[3] / 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &zc);
                    glReadPixels(1, vp[3] - 2, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &zk);
                    const GLenum ze = glGetError();
                    printf("GLD_SPY_PROBE msaa depth readback centre %.4f corner %.4f glerror 0x%x\n", zc, zk, ze);
                    extra_ok &= !ze && zc > 0.45f && zc < 0.55f && zk > 0.999f;
                    glDisable(GL_DEPTH_TEST);
                }
            }
            if (retina) {
                printf("GLD_SPY_PROBE retina scale=%g view=%gx%g backing=%gx%g viewport=%dx%d\n", w.backingScaleFactor,
                       v.bounds.size.width, v.bounds.size.height, bk.width, bk.height, vp[2], vp[3]);
                unsigned char c[4] = { 0 };   /* the far corner of the backing is inside the drawable: blue */
                glReadPixels((GLint) bk.width - 2, (GLint) bk.height - 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
                printf("GLD_SPY_PROBE retina far corner %u,%u,%u,%u\n", c[0], c[1], c[2], c[3]);
                extra_ok &= vp[2] == (int) bk.width && vp[3] == (int) bk.height && c[0] == 0 && c[2] >= 203 && c[2] <= 205;
            }
            [ctx flushBuffer];
        }
        GLenum e = glGetError();
        printf("GLD_SPY_PROBE frames=%d good=%d glerror=0x%x viewport=%dx%d nvggl=%d\n", frames, good, e, vp[2], vp[3],
               nvggl_mapped());
        const int ok = good == frames && !e && extra_ok;
        printf("GLD_SPY_PROBE %s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }
}
