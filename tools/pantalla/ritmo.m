// Ritmo de entrega a la pantalla: intervalos entre cuadros de la app y, en la misma ventana de tiempo, cuántos llegan.
//   ritmo gl|metal|metal0|ca|quieta [seg=5]      (gl respeta NVGGL_APPLE=1; metal0 = displaySyncEnabled=NO)
// Contadores: nvga-present (pipe-transactions, nvgfb-flips) y nvgfb-flips (vblanks, submitted), por IORegistry.
#import <Cocoa/Cocoa.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <OpenGL/OpenGL.h>
#import <OpenGL/gl3.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <objc/runtime.h>

#define MAX_CUADROS 100000
static double g_t[MAX_CUADROS];

// el valor mayor de dict[key] entre los servicios de esa clase
static long long contador(const char *cls, NSString *dict, NSString *key)
{
    long long best = -1;
    io_iterator_t it = 0;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, IOServiceMatching(cls), &it))
        return -1;
    for (io_service_t s; (s = IOIteratorNext(it)); IOObjectRelease(s)) {
        NSDictionary *d = CFBridgingRelease(IORegistryEntryCreateCFProperty(s, (__bridge CFStringRef) dict, NULL, 0));
        if (d[key] && [d[key] longLongValue] > best)
            best = [d[key] longLongValue];
    }
    IOObjectRelease(it);
    return best;
}

typedef struct { double t; long long pipe, flips, vbl, sub; } foto_t;
static foto_t foto(void)
{
    foto_t f = { CACurrentMediaTime(), contador("NVGAccelerator", @"nvga-present", @"pipe-transactions"),
                 contador("NVGAccelerator", @"nvga-present", @"nvgfb-flips"),
                 contador("NVGFramebuffer", @"nvgfb-flips", @"vblanks"),
                 contador("NVGFramebuffer", @"nvgfb-flips", @"submitted") };
    return f;
}

/* RITMO_VBL=1: qué ve -[NSCGLSurface synchronize] de AppKit en cada flush, y los vblanks de CVDisplayLink a la vez.
 * AppKit duerme hasta la primera hora de CAImageQueueGetVBLInfo que no haya pasado, si hay imágenes sin consumir. */
typedef struct { uint64_t t; double d; float f; uint32_t pad; } vbl_t;   /* 0x18 bytes, según QuartzCore */
typedef struct { uint64_t in, out; size_t unc, n; vbl_t v[4]; } reg_t;
#define MAX_REG 4000
static reg_t g_reg[MAX_REG];
static unsigned g_nreg;
static uint64_t g_vb[2000];
static unsigned g_nvb;
static size_t (*q_unc)(void *, int, int), (*q_vbl)(void *, void *, size_t);
static void (*g_sync)(id, SEL);
static void mi_sync(id self, SEL cmd)
{
    reg_t *r = g_nreg < MAX_REG ? &g_reg[g_nreg] : NULL;
    void *q = *(void **) ((char *) (__bridge void *) self + 0x18);   /* la CAImageQueue, como la lee synchronize */
    if (r && q) {
        if (!g_nreg)
            printf("cola: %s\n", ((__bridge NSString *) CFBridgingRetain(CFBridgingRelease(
                   CFCopyTypeIDDescription(CFGetTypeID(q))))).UTF8String);
        r->unc = q_unc(q, 0, 0);
        r->n = q_vbl(q, r->v, 4);
        r->in = mach_absolute_time();
    }
    g_sync(self, cmd);
    if (r && q)
        r->out = mach_absolute_time(), g_nreg++;
}
static CVReturn en_vblank(CVDisplayLinkRef l, const CVTimeStamp *now, const CVTimeStamp *o, CVOptionFlags a,
                          CVOptionFlags *b, void *u)
{
    if (g_nvb < 2000)
        g_vb[g_nvb++] = o->hostTime;
    return kCVReturnSuccess;
}
static double ms(int64_t ticks)
{
    static mach_timebase_info_data_t tb;
    if (!tb.denom)
        mach_timebase_info(&tb);
    return ticks * (double) tb.numer / tb.denom / 1e6;
}
/* hora predicha contra el vblank más cercano de CVDisplayLink, en ms */
static double fase(uint64_t t, double periodo)
{
    double d = ms((int64_t) t - (int64_t) g_vb[0]);
    d -= periodo * floor(d / periodo + 0.5);
    return d;
}
static void informe_vbl(void)
{
    if (g_nvb < 10 || g_nreg < 50) {
        printf("VBL sin datos (%u vblanks, %u flush)\n", g_nvb, g_nreg);
        return;
    }
    double mn = 1e9, mx = 0, suma = 0;
    for (unsigned i = 1; i < g_nvb; i++) {
        const double d = ms(g_vb[i] - g_vb[i - 1]);
        mn = fmin(mn, d), mx = fmax(mx, d), suma += d;
    }
    const double per = suma / (g_nvb - 1);
    printf("CVDisplayLink: %u vblanks, intervalo medio %.3f min %.3f max %.3f ms\n", g_nvb, per, mn, mx);
    /* por fases: "de dos en dos" = esta salida o la siguiente a menos de 5 ms de la anterior */
    for (int par = 0; par < 2; par++) {
        unsigned n = 0, unc[5] = { 0 }, nv[5] = { 0 }, elegida[5] = { 0 }, mostrados = 0;
        double paso = 0, espera = 0, fmn = 1e9, fmx = -1e9, fs = 0, dd = 0, ff = 0;
        for (unsigned i = 2; i + 1 < g_nreg; i++) {
            const reg_t *r = &g_reg[i];
            const int es = ms(r->out - g_reg[i - 1].out) < 5 || ms(g_reg[i + 1].out - r->out) < 5;
            if (es != par)
                continue;
            n++, unc[MIN(r->unc, 4)]++, nv[MIN(r->n, 4)]++;
            int k = 4;
            for (unsigned j = 0; r->unc && j < r->n && j < 4; j++)
                if (r->v[j].t >= r->in) {
                    k = j;
                    break;
                }
            elegida[k]++;
            espera += ms(r->out - r->in);
            if (r->n > 1)
                paso += ms((int64_t) r->v[1].t - (int64_t) r->v[0].t), dd += r->v[0].d, ff += r->v[0].f;
            if (r->n) {
                const double f = fase(r->v[0].t, per);
                fmn = fmin(fmn, f), fmx = fmax(fmx, f), fs += f;
            }
        }
        if (!n)
            continue;
        printf("%s: %u flush; sin consumir 0:%u 1:%u 2:%u 3+:%u; horas dadas 0:%u 1:%u 2:%u 4:%u; espera media %.2f ms;\n"
               "   duerme hasta la hora [0]:%u [1]:%u [2]:%u [3]:%u ninguna:%u\n"
               "   horas: paso [1]-[0] %.3f ms, campo double %.6f, campo float %.6f; fase de [0] frente al vblank "
               "media %.2f (min %.2f, max %.2f) ms\n",
               par ? "DE DOS EN DOS" : "PAREJOS", n, unc[0], unc[1], unc[2], unc[3] + unc[4], nv[0], nv[1], nv[2], nv[4],
               espera / n, elegida[0], elegida[1], elegida[2], elegida[3], elegida[4], paso / n, dd / n, ff / n, fs / n,
               fmn, fmx);
        /* 8 seguidos de un tramo: horas relativas a la entrada */
        for (unsigned i = g_nreg / 4; i + 1 < g_nreg && mostrados < 8; i++) {
            const reg_t *r = &g_reg[i];
            const int es = ms(r->out - g_reg[i - 1].out) < 5 || ms(g_reg[i + 1].out - r->out) < 5;
            if (es != par)
                continue;
            printf("   sin=%zu entra+%.1f horas", r->unc, ms(r->in - g_reg[i - 1].out));
            for (unsigned j = 0; j < r->n && j < 4; j++)
                printf(" %+.1f", ms((int64_t) r->v[j].t - (int64_t) r->in));
            printf(" | sale %+.1f\n", ms(r->out - r->in));
            mostrados++;
        }
    }
}

static void eventos(double secs)
{
    NSEvent *e;
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:secs];
    while ((e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES]))
        [NSApp sendEvent:e];
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        const char *modo = argc > 1 ? argv[1] : "quieta";
        double secs = 5;
        if (argc > 2 && !strncmp(argv[2], "seg=", 4))
            secs = atof(argv[2] + 4);
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSRect r = NSMakeRect(100, 100, 1280, 720);
        NSWindow *win = [[NSWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled
                                                      backing:NSBackingStoreBuffered defer:NO];
        win.level = NSFloatingWindowLevel;
        NSOpenGLView *gl = nil;
        CAMetalLayer *ml = nil;
        id<MTLCommandQueue> q = nil;
        if (!strcmp(modo, "gl")) {
            NSOpenGLPixelFormatAttribute a[] = { NSOpenGLPFAAccelerated, NSOpenGLPFADoubleBuffer,
                                                 NSOpenGLPFAOpenGLProfile, NSOpenGLProfileVersion4_1Core, 0 };
            gl = [[NSOpenGLView alloc] initWithFrame:r pixelFormat:[[NSOpenGLPixelFormat alloc] initWithAttributes:a]];
            gl.wantsBestResolutionOpenGLSurface = NO;
            win.contentView = gl;
        } else {
            NSView *v = [[NSView alloc] initWithFrame:r];
            v.wantsLayer = YES;
            win.contentView = v;
            if (!strncmp(modo, "metal", 5)) {
                ml = [CAMetalLayer layer];
                ml.device = MTLCreateSystemDefaultDevice();
                ml.pixelFormat = MTLPixelFormatBGRA8Unorm;
                ml.drawableSize = CGSizeMake(1280, 720);
                ml.displaySyncEnabled = !!strcmp(modo, "metal0");
                ml.frame = v.layer.bounds;
                [v.layer addSublayer:ml];
                q = [ml.device newCommandQueue];
            } else if (!strcmp(modo, "ca")) {
                CALayer *box = [CALayer layer];
                box.frame = CGRectMake(0, 260, 200, 200);
                box.backgroundColor = NSColor.systemOrangeColor.CGColor;
                [v.layer addSublayer:box];
                CABasicAnimation *an = [CABasicAnimation animationWithKeyPath:@"position.x"];
                an.fromValue = @100, an.toValue = @1180, an.duration = 1, an.repeatCount = HUGE_VALF;
                [box addAnimation:an forKey:@"x"];
            }
        }
        [win makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        /* current before AppKit draws the view: a context AppKit makes current first stays on Apple's GL (NVGGL) */
        [gl.openGLContext makeCurrentContext];
        eventos(0.3);
        if (gl) {
            [gl.openGLContext makeCurrentContext];
            GLint one = 1, si = -1;
            [gl.openGLContext setValues:&one forParameter:NSOpenGLContextParameterSwapInterval];
            CGLGetParameter(CGLGetCurrentContext(), kCGLCPSwapInterval, &si);
            printf("renderer \"%s\" swap_interval=%d\n", (const char *) glGetString(GL_RENDERER), si);
        }
        const char *fix = getenv("RITMO_FIX");   /* libnvggl_nv.dylib recién compilada: su arreglo del vsync, sin instalar */
        if (gl && fix) {
            void *h = dlopen(fix, RTLD_NOW);
            void (*arreglo)(void) = h ? (void (*)(void)) dlsym(h, "nvggl_vsync_install") : NULL;
            if (arreglo)
                arreglo();
            printf("RITMO_FIX %s\n", arreglo ? "puesto" : "NO cargado");
        }
        CVDisplayLinkRef dl = NULL;
        if (gl && getenv("RITMO_VBL")) {
            q_unc = (size_t (*)(void *, int, int)) dlsym(RTLD_DEFAULT, "CAImageQueueGetUnconsumedImageCount");
            q_vbl = (size_t (*)(void *, void *, size_t)) dlsym(RTLD_DEFAULT, "CAImageQueueGetVBLInfo");
            Method m = class_getInstanceMethod(NSClassFromString(@"NSCGLSurface"), sel_registerName("synchronize"));
            if (q_unc && q_vbl && m)
                g_sync = (void (*)(id, SEL)) method_setImplementation(m, (IMP) mi_sync);
            else
                printf("VBL: falta algo (%p %p %p)\n", (void *) q_unc, (void *) q_vbl, (void *) m);
            CVDisplayLinkCreateWithCGDisplay(CGMainDisplayID(), &dl);
            CVDisplayLinkSetOutputCallback(dl, en_vblank, NULL);
            CVDisplayLinkStart(dl);
        }
        const int dibuja = gl || ml;
        const double start = CACurrentMediaTime(), t0 = start + 1.5, t1 = t0 + secs;
        foto_t a = { 0 }, b;
        unsigned n = 0, frame = 0;
        int midiendo = 0;
        while (CACurrentMediaTime() < t1) {
            @autoreleasepool {
                if (!midiendo && CACurrentMediaTime() >= t0)
                    midiendo = 1, a = foto();
                const float g = (frame++ % 64) / 64.f;
                if (gl) {
                    glClearColor(g, 0.2f, 1 - g, 1);
                    glClear(GL_COLOR_BUFFER_BIT);
                    [gl.openGLContext flushBuffer];
                } else if (ml) {
                    id<CAMetalDrawable> d = [ml nextDrawable];
                    if (d) {
                        MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
                        p.colorAttachments[0].texture = d.texture;
                        p.colorAttachments[0].loadAction = MTLLoadActionClear;
                        p.colorAttachments[0].storeAction = MTLStoreActionStore;
                        p.colorAttachments[0].clearColor = MTLClearColorMake(g, 0.2, 1 - g, 1);
                        id<MTLCommandBuffer> cb = [q commandBuffer];
                        [[cb renderCommandEncoderWithDescriptor:p] endEncoding];
                        [cb presentDrawable:d];
                        [cb commit];
                    }
                }
                if (dibuja && midiendo && n < MAX_CUADROS)
                    g_t[n++] = CACurrentMediaTime();
                eventos(dibuja ? 0 : 0.05);
            }
        }
        b = foto();
        if (dl) {
            CVDisplayLinkStop(dl);
            informe_vbl();
        }
        const double dt = b.t - a.t;
        printf("%s: %.2f s, app %.1f fps; pipe-transactions %.1f/s, nvgfb-flips %.1f/s, submitted %.1f/s, vblanks %.1f/s\n",
               modo, dt, n > 1 ? (n - 1) / (g_t[n - 1] - g_t[0]) : 0, (b.pipe - a.pipe) / dt, (b.flips - a.flips) / dt,
               (b.sub - a.sub) / dt, (b.vbl - a.vbl) / dt);
        if (n > 40) {
            /* cuadros/cuántos a menos de 5 ms del anterior, por segundo: dice cuándo entrega de dos en dos */
            printf("   por segundo (cuadros/cortos):");
            for (unsigned i = 1, tot = 0, corto = 0, s = 1; i < n; i++) {
                tot++, corto += (g_t[i] - g_t[i - 1]) < 0.005;
                if (g_t[i] - g_t[0] >= s)
                    printf(" %u/%u", tot, corto), tot = corto = 0, s++;
            }
            printf("\n");
            const double lim[] = { 2, 5, 8, 9.5, 10.5, 12, 18, 22, 1e9 };
            const char *nom[] = { "<2", "2-5", "5-8", "8-9.5", "9.5-10.5", "10.5-12", "12-18", "18-22", ">22" };
            unsigned h[9] = { 0 };
            for (unsigned i = 1; i < n; i++) {
                int k = 0;
                while ((g_t[i] - g_t[i - 1]) * 1000 >= lim[k])
                    k++;
                h[k]++;
            }
            printf("   ms:");
            for (int k = 0; k < 9; k++)
                if (h[k])
                    printf(" %s=%u", nom[k], h[k]);
            printf("\n   20 seguidos:");
            for (unsigned i = n / 2; i < n / 2 + 20; i++)
                printf(" %.1f", (g_t[i] - g_t[i - 1]) * 1000);
            printf("\n");
        }
    }
    return 0;
}
