// SPDX-License-Identifier: GPL-3.0-only
// ¿Vuelven cuadros viejos a la ventana con OpenGL? Cada cuadro pinta su número en 16 casillas; otro hilo captura la
// propia ventana (no pide permiso de Grabación de pantalla) y comprueba que el número nunca baja.
//   gl_orden [seg=6] [w=1280] [h=720] [mc] [full] [fds=N] [vsync=0] [carga=0] [apple] [zc0] [capa]
// apple: GL de Apple (control); zc0: present por copia en CPU; capa: NVGGL_LAYER=1; carga: vueltas del shader por píxel.
#import <Cocoa/Cocoa.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <stdatomic.h>

typedef CGImageRef (*capture_fn)(CGRect, uint32_t, uint32_t, uint32_t);
static capture_fn capture;
static atomic_uint submitted;
static atomic_int done;
static uint32_t wid;
static struct { unsigned caps, frames, back, maxback, torn, bad, maxlag; } r;

static int W = 1280, H = 720;   /* w= h= (Minecraft: 1920x1080) */
enum { BITS = 16 };

static void *watch(void *unused)
{
    (void) unused;
    uint8_t *px = calloc((size_t) W * H, 4);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef bm = CGBitmapContextCreate(px, W, H, 8, W * 4, cs, (uint32_t) kCGImageAlphaPremultipliedLast);
    unsigned last = 0;
    while (!atomic_load(&done)) {
        CGImageRef im = capture(CGRectNull, 1u << 3 /* IncludingWindow */, wid, 1u | 16u /* no frame, 1x */);
        if (!im)
            continue;
        CGContextDrawImage(bm, CGRectMake(0, 0, W, H), im);
        CGImageRelease(im);
        unsigned n[3] = { 0, 0, 0 };
        int ok = 1;
        for (int row = 0; row < 3; row++) {
            const int y = H * (row + 1) / 4;
            const uint8_t *m = px + (y * W + W / (2 * (BITS + 1))) * 4;   /* casilla 0: roja fija */
            ok &= m[0] > 150 && m[1] < 100;
            for (int b = 0; b < BITS; b++) {
                const int x = (2 * b + 3) * W / (2 * (BITS + 1));
                n[row] |= (unsigned) (px[(y * W + x) * 4 + 1] > 128) << b;
            }
        }
        r.caps++;
        if (!ok) { r.bad++; continue; }
        if (n[0] != n[1] || n[1] != n[2]) { r.torn++; continue; }
        const unsigned s = atomic_load(&submitted);
        if (n[0] < last) {
            r.back++;
            if (last - n[0] > r.maxback) r.maxback = last - n[0];
            if (r.back <= 5) printf("  retroceso: visto %u después de %u (enviado %u)\n", n[0], last, s);
        } else {
            if (n[0] != last) r.frames++;
            last = n[0];
        }
        if (s > n[0] && s - n[0] > r.maxlag) r.maxlag = s - n[0];
    }
    CGContextRelease(bm);
    free(px);
    CGColorSpaceRelease(cs);
    return NULL;
}

static GLuint shader(GLenum t, const char *src)
{
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

int main(int argc, char **argv)
{
    int secs = 6, vsync = 0, load = 0, mc = 0, full = 0, fds = 0;
    for (int i = 1; i < argc; i++) {
        if (!strncmp(argv[i], "seg=", 4)) secs = atoi(argv[i] + 4);
        else if (!strcmp(argv[i], "mc")) mc = 1;
        else if (!strcmp(argv[i], "full")) full = 1;
        else if (!strncmp(argv[i], "fds=", 4)) fds = atoi(argv[i] + 4);
        else if (!strncmp(argv[i], "w=", 2)) W = atoi(argv[i] + 2);
        else if (!strncmp(argv[i], "h=", 2)) H = atoi(argv[i] + 2);
        else if (!strncmp(argv[i], "vsync=", 6)) vsync = atoi(argv[i] + 6);
        else if (!strncmp(argv[i], "carga=", 6)) load = atoi(argv[i] + 6);
        else if (!strcmp(argv[i], "apple")) setenv("NVGGL_APPLE", "1", 1);
        else if (!strcmp(argv[i], "zc0")) setenv("NVGGL_ZC", "0", 1);
        else if (!strcmp(argv[i], "capa")) setenv("NVGGL_LAYER", "1", 1);
    }
    if (fds) {   /* como la JVM: muchos archivos abiertos antes del contexto */
        struct rlimit rl = { (rlim_t) fds + 512, (rlim_t) fds + 512 };
        setrlimit(RLIMIT_NOFILE, &rl);
        for (int i = 0; i < fds; i++)
            if (open("/dev/null", O_RDONLY) < 0) { puts("GL_ORDEN FAIL open"); return 1; }
    }
    @autoreleasepool {
        capture = (capture_fn) dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
        if (!capture) { puts("GL_ORDEN FAIL sin CGWindowListCreateImage"); return 1; }
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSOpenGLPixelFormatAttribute at[] = { NSOpenGLPFAAccelerated, NSOpenGLPFANoRecovery, NSOpenGLPFADoubleBuffer,
            NSOpenGLPFAColorSize, 24, NSOpenGLPFAAlphaSize, 8, NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion4_1Core, 0 };
        NSOpenGLView *v = [[NSOpenGLView alloc] initWithFrame:NSMakeRect(0, 0, W, H)
                                                  pixelFormat:[[NSOpenGLPixelFormat alloc] initWithAttributes:at]];
        v.wantsBestResolutionOpenGLSurface = NO;
        NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, W, H) styleMask:full ? NSWindowStyleMaskTitled | NSWindowStyleMaskResizable : NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered defer:NO];
        w.contentView = v;
        if (full) {   /* pantalla completa nativa, como SDL/Minecraft: la ventana toma el tamaño de la pantalla */
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            w.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
            [w makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            [w toggleFullScreen:nil];
            for (CFTimeInterval e0 = CACurrentMediaTime(); CACurrentMediaTime() - e0 < 3; ) {
                NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.05]
                                                   inMode:NSDefaultRunLoopMode dequeue:YES];
                if (e) [NSApp sendEvent:e];
            }
            W = (int) v.bounds.size.width, H = (int) v.bounds.size.height;
            printf("  pantalla completa %dx%d\n", W, H);
        } else {
            w.level = NSFloatingWindowLevel;
            [w orderFrontRegardless];
        }
        wid = (uint32_t) w.windowNumber;
        [v.openGLContext makeCurrentContext];
        GLint iv = vsync;
        [v.openGLContext setValues:&iv forParameter:NSOpenGLContextParameterSwapInterval];
        const GLuint p = glCreateProgram();
        glAttachShader(p, shader(GL_VERTEX_SHADER, "#version 410 core\nvoid main(){gl_Position=vec4("
                                 "gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0,1);}"));
        glAttachShader(p, shader(GL_FRAGMENT_SHADER, "#version 410 core\nuniform int it;out vec4 c;void main(){"
                                 "float a=gl_FragCoord.x*.001;for(int i=0;i<it;i++)a=fract(a*1.37+.11);"
                                 "c=vec4(0,0,a,1);}"));
        /* mc: como Minecraft sin buffer_storage: número en un UBO en anillo de 3 (mapa UNSYNCHRONIZED + fence), dibujo
         * a un FBO propio y blit al framebuffer 0 */
        glLinkProgram(p);
        GLuint mp = glCreateProgram(), ubo[3], fbo = 0, rb = 0;
        GLsync sync[3] = { 0, 0, 0 };
        if (mc) {
            glAttachShader(mp, shader(GL_VERTEX_SHADER, "#version 410 core\nvoid main(){gl_Position=vec4("
                                      "gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0,1);}"));
            glAttachShader(mp, shader(GL_FRAGMENT_SHADER, "#version 410 core\nuniform int it;uniform float w;"
                "layout(std140)uniform B{uvec4 n;};out vec4 c;void main(){float a=gl_FragCoord.x*.001;"
                "for(int i=0;i<it;i++)a=fract(a*1.37+.11);int k=int(gl_FragCoord.x*17./w);"
                "float o=k>0?float((n.x>>uint(k-1))&1u):0.;c=vec4(k==0?1.:o,o,o+a*1e-6,1);}"));
            glLinkProgram(mp);
            glGenBuffers(3, ubo);
            for (int i = 0; i < 3; i++) {
                glBindBuffer(GL_UNIFORM_BUFFER, ubo[i]);
                glBufferData(GL_UNIFORM_BUFFER, 16, NULL, GL_DYNAMIC_DRAW);
            }
            glGenFramebuffers(1, &fbo);
            glGenRenderbuffers(1, &rb);
            glBindRenderbuffer(GL_RENDERBUFFER, rb);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        GLuint va;
        glGenVertexArrays(1, &va);
        glBindVertexArray(va);
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "it"), load);
        printf("GL_ORDEN renderer=\"%s\" vsync=%d carga=%d\n", (const char *) glGetString(GL_RENDERER), vsync, load);
        pthread_t th;
        unsigned n = 0;
        const CFTimeInterval t0 = CACurrentMediaTime();
        int started = 0;
        while (CACurrentMediaTime() - t0 < secs) {
            @autoreleasepool {
                NSEvent *e;
                while ((e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:nil inMode:NSDefaultRunLoopMode dequeue:YES]))
                    [NSApp sendEvent:e];
                n = (n + 1) & 0xffff;
                glViewport(0, 0, W, H);
                if (mc) {
                    const int k = n % 3;
                    if (sync[k]) {
                        glClientWaitSync(sync[k], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000u);
                        glDeleteSync(sync[k]);
                    }
                    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo[k]);
                    uint32_t *u = glMapBufferRange(GL_UNIFORM_BUFFER, 0, 16, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
                    u[0] = n;
                    glUnmapBuffer(GL_UNIFORM_BUFFER);
                    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                    glUseProgram(mp);
                    glUniform1i(glGetUniformLocation(mp, "it"), load);
                    glUniform1f(glGetUniformLocation(mp, "w"), (float) W);
                    glDrawArrays(GL_TRIANGLES, 0, 3);
                    sync[k] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
                    glBlitFramebuffer(0, 0, W, H, 0, 0, W, H, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                } else {
                glDisable(GL_SCISSOR_TEST);
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                if (load) glDrawArrays(GL_TRIANGLES, 0, 3);
                glEnable(GL_SCISSOR_TEST);
                for (int i = 0; i <= BITS; i++) {
                    const float on = i && (n >> (i - 1) & 1);
                    glScissor(i * W / (BITS + 1), 0, (i + 1) * W / (BITS + 1) - i * W / (BITS + 1), H);
                    glClearColor(i ? on : 1, on, on, 1);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                }
                atomic_store(&submitted, n);
                [v.openGLContext flushBuffer];
                if (!started && n == 30)
                    started = !pthread_create(&th, NULL, watch, NULL);
            }
        }
        atomic_store(&done, 1);
        if (started) pthread_join(th, NULL);
        const double dt = CACurrentMediaTime() - t0;
        printf("GL_ORDEN %s fps=%.0f capturas=%u nuevos=%u retrocesos=%u max_atras=%u rotos=%u ilegibles=%u atraso_max=%u\n",
               r.back ? "FAIL" : r.frames > 30 ? "PASS" : "SIN-DATOS", n / dt, r.caps, r.frames, r.back, r.maxback,
               r.torn, r.bad, r.maxlag);
    }
    return 0;
}
