// Ritmo de entrega a la pantalla: intervalos entre cuadros de la app y, en la misma ventana de tiempo, cuántos llegan.
//   ritmo gl|metal|metal0|ca|quieta [seg=5]      (gl respeta NVGGL_APPLE=1; metal0 = displaySyncEnabled=NO)
// Contadores: nvga-present (pipe-transactions, nvgfb-flips) y nvgfb-flips (vblanks, submitted), por IORegistry.
#import <Cocoa/Cocoa.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <OpenGL/OpenGL.h>
#import <OpenGL/gl3.h>
#import <QuartzCore/QuartzCore.h>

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
