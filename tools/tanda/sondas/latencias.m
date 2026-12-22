// latencias (Brave a 15 fps con GPU, 22-dic): how long NVGMetal takes to tell the app about a command buffer.
// usage: latencias BUNDLE|system empty|surface N
// Each frame: one command buffer (empty: a 256 KiB fillBuffer; surface: a render pass clearing a 1280x900 BGRA texture
// over an IOSurface, as a compositor frame), encodeSignalEvent on an MTLSharedEvent, commit. Measured from commit:
// the scheduled handler, the completed handler, the MTLSharedEventListener block (its own dispatch queue, as Chrome's),
// and waitUntilScheduled. Two passes: "chain" (next frame only after the listener fired, as a compositor waiting for
// its ack: gives frames/s) and "paced" (one frame every 10 ms). Prints p50/p90/max in ms. LATENCIAS PASS when every
// handler ran; the numbers are the result. "system" uses MTLCreateSystemDefaultDevice (the installed bundle).
// build: clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit -framework IOSurface latencias.m -o latencias
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurface.h>
#include <mach/mach_time.h>
#include <stdatomic.h>

static double now_ms(void) { static mach_timebase_info_data_t tb; if (!tb.denom) mach_timebase_info(&tb);
    return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6; }
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static void stat(const char *what, double *v, int n) {
    qsort(v, n, sizeof *v, cmpd);
    printf("  %-26s p50 %7.3f  p90 %7.3f  max %7.3f ms  (n %d)\n", what, v[n / 2], v[n * 9 / 10], v[n - 1], n);
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 4) { printf("usage: latencias BUNDLE|system empty|surface N\nLATENCIAS FAIL usage\n"); return 2; }
    id<MTLDevice> d = nil;
    if (!strcmp(argv[1], "system")) d = MTLCreateSystemDefaultDevice();
    else {
        NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
        if (![bu loadAndReturnError:&e]) { printf("LATENCIAS FAIL bundle\n"); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    }
    if (!d) { printf("LATENCIAS FAIL no device\n"); return 1; }
    const int surface = !strcmp(argv[2], "surface"), N = atoi(argv[3]) > 0 ? atoi(argv[3]) : 200;
    printf("LATENCIAS device %s, %s, %d frames per pass\n", d.name.UTF8String, surface ? "IOSurface render pass" : "fillBuffer", N);
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLBuffer> buf = [d newBufferWithLength:256 * 1024 options:MTLResourceStorageModePrivate];
    id<MTLTexture> tex = nil;
    if (surface) {
        NSDictionary *p = @{ (id)kIOSurfaceWidth: @1280, (id)kIOSurfaceHeight: @900, (id)kIOSurfaceBytesPerElement: @4,
                             (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA') };
        IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)p);
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1280 height:900 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeManaged;
        tex = s ? [d newTextureWithDescriptor:td iosurface:s plane:0] : nil;
        if (!tex) { printf("LATENCIAS FAIL IOSurface texture\n"); return 1; }
    }
    id<MTLSharedEvent> ev = [d newSharedEvent];
    MTLSharedEventListener *li = [[MTLSharedEventListener alloc] initWithDispatchQueue:dispatch_queue_create("latencias.listener", DISPATCH_QUEUE_SERIAL)];
    if (!q || !buf || !ev || !li) { printf("LATENCIAS FAIL objects\n"); return 1; }
    __block uint64_t value = 0; int fail = 0;
    for (int pass = 0; pass < 2; pass++) {
        double *sch = calloc(N, sizeof(double)), *cmp = calloc(N, sizeof(double)), *lis = calloc(N, sizeof(double)), *wus = calloc(N, sizeof(double));
        __block _Atomic int ns = 0, nc = 0, nl = 0;
        dispatch_semaphore_t gate = dispatch_semaphore_create(0);
        const double t_pass = now_ms();
        for (int i = 0; i < N; i++) {
            id<MTLCommandBuffer> cb = [q commandBuffer];
            if (surface) {
                MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture = tex; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
                rp.colorAttachments[0].storeAction = MTLStoreActionStore;
                rp.colorAttachments[0].clearColor = MTLClearColorMake((i & 1), 0.5, 0.25, 1);
                [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
            } else {
                id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
                [bl fillBuffer:buf range:NSMakeRange(0, buf.length) value:(uint8_t)i]; [bl endEncoding];
            }
            const uint64_t v = ++value; const int k = i;
            [cb encodeSignalEvent:ev value:v];
            __block double t0 = 0;
            [cb addScheduledHandler:^(id<MTLCommandBuffer> c) { (void)c; sch[k] = now_ms() - t0; atomic_fetch_add(&ns, 1); }];
            [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; cmp[k] = now_ms() - t0; atomic_fetch_add(&nc, 1); }];
            [ev notifyListener:li atValue:v block:^(id<MTLSharedEvent> e, uint64_t val) { (void)e; (void)val;
                lis[k] = now_ms() - t0; atomic_fetch_add(&nl, 1); dispatch_semaphore_signal(gate); }];
            t0 = now_ms();
            [cb commit];
            [cb waitUntilScheduled]; wus[k] = now_ms() - t0;
            if (pass == 0) {   /* chain: the next frame after the ack */
                if (dispatch_semaphore_wait(gate, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC))) { printf("  listener never fired (frame %d)\n", i); fail = 1; break; }
            } else {
                usleep(10000);
            }
        }
        const double dt = now_ms() - t_pass;
        [[q commandBuffer] commit];
        usleep(300000);
        const int n = atomic_load(&nl) < N ? atomic_load(&nl) : N;
        printf("LATENCIAS %s: %d frames in %.0f ms = %.1f frames/s; scheduled %d completed %d listener %d\n", pass ? "paced 10 ms" : "chain",
               N, dt, N * 1000.0 / dt, atomic_load(&ns), atomic_load(&nc), atomic_load(&nl));
        if (atomic_load(&ns) < N || atomic_load(&nc) < N || atomic_load(&nl) < N) fail = 1;
        if (n > 1) { stat("commit -> scheduled", sch, n); stat("commit -> completed", cmp, n); stat("commit -> listener", lis, n);
                     stat("waitUntilScheduled", wus, n); }
        free(sch); free(cmp); free(lis); free(wus);
    }
    printf("LATENCIAS %s\n", fail ? "FAIL" : "PASS");
    return fail;
}}
