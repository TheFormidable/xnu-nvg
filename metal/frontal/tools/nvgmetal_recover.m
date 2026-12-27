/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_recover BUNDLE [SERVICE] [--frames N] [--fault-at K | --lose-at K] [--window]: B5's probe of recovery after a GPU fault, as
 * an application (or the compositor) sees it: public Metal, IOSurface and AppKit calls only. Loads NVGMetal.bundle by path
 * (nothing installed) and sets NVG_RECOVER=1 before loading it unless the environment already has a value.
 *
 * Before the loop it makes long-lived objects like an app's: a Shared buffer with a pattern, a Private buffer, two no-copy
 * buffers over vm_allocate pages, 8 textures over BGRA8 IOSurfaces the CPU wrote, a colour target and a depth target, a
 * render pipeline (a quad sampling texture i%8), a compute pipeline reading the buffers, a sampler. --window adds a window
 * whose CAMetalLayer presents every frame.
 * Frame i: one command buffer with the render, the compute and a blit of the target's centre into a read-back buffer;
 * commit, wait (10 s at most). A good frame: status Completed and the bytes expected. ~16 ms between frames. Command buffers
 * go on being made after a failure: the device is rebuilt when one is made.
 * --fault-at K: at frame K, NVGMTLDevice.m's fault test kernel (one write to 0xdead00000000) through public Metal.
 * --lose-at K: at frame K the device is counted as lost with no GPU fault at all (the core's nvg_device_mark_lost, found
 * in the loaded bundle; the one call here that is not public Metal). The rebuild that follows is the real one, of a
 * healthy device: every package's objects made again on a new VkDevice. Same pass as with a fault, except that no
 * frame has to fail, and the device's generation must have gone up by one.
 * Pass with a fault: good frames again in less than 90 s, the 300 after the first all good with the SAME objects, the
 * CPU's bytes of the Shared buffer, the no-copy pages and the IOSurfaces unchanged, and a new write through the old CPU
 * pointers (contents, no-copy pages) reaching the GPU. Without --fault-at every frame must be good (dry run); the
 * write through the old pointers is then made at frame N/2.
 * Last line: NVGMETAL_RECOVER PASS n/n or NVGMETAL_RECOVER FAIL f/n. */
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurfaceRef.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what.UTF8String);
    if (!ok) failed++;
}

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

enum { NTEX = 8, TEXW = 16, DST = 64, NCBYTES = 16384, OUTWORDS = 8, PIXOFF = 256, RBBYTES = 512 };

static NSString *const kSource =
    @"#include <metal_stdlib>\n"
     "using namespace metal;\n"
     "struct V { float4 p [[position]]; float2 uv; };\n"
     "vertex V rv(uint vid [[vertex_id]]) {\n"
     "  float2 q = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);\n"
     "  V o; o.p = float4(q, 0.5, 1); o.uv = q * 0.5 + 0.5; return o; }\n"
     "fragment float4 rf(V i [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
     "  return t.sample(s, i.uv); }\n"
     "kernel void rc(device const uint *sh [[buffer(0)]], device const uint *pr [[buffer(1)]],\n"
     "               device const uint *n0 [[buffer(2)]], device const uint *n1 [[buffer(3)]],\n"
     "               device uint *out [[buffer(4)]], uint id [[thread_position_in_grid]]) {\n"
     "  if (id) return;\n"
     "  out[0] = sh[0]; out[1] = sh[1023]; out[2] = pr[0]; out[3] = pr[1023];\n"
     "  out[4] = n0[0]; out[5] = n0[4095]; out[6] = n1[0]; out[7] = n1[4095]; }\n"
     "kernel void nvg_fault(constant ulong &a [[buffer(0)]]) { *reinterpret_cast<device uint *>(a) = 1; }\n";

struct objs {
    id<MTLDevice> d;
    id<MTLCommandQueue> q;
    id<MTLBuffer> shared, priv, nc[2], rb;
    void *ncpages[2];
    IOSurfaceRef surf[NTEX];
    id<MTLTexture> tex[NTEX], dst, depth;
    id<MTLRenderPipelineState> rps, lps;
    id<MTLComputePipelineState> cps, fps;
    id<MTLSamplerState> smp;
    id<MTLDepthStencilState> dss;
    CAMetalLayer *layer;
    NSWindow *win;
    uint32_t gen;   /* the value the CPU last wrote through the old pointers */
};

static uint32_t tex_colour(int k) { return 0xff000000u | (uint32_t)(0x20 * (k + 1)) << 16 | (uint32_t)(0xe0 - 0x18 * k) << 8 | (uint32_t)(0x11 * k); }

/* the CPU's words: shared[0], shared[1023], nc0[0], nc0[4095], nc1[0], nc1[4095] */
static void cpu_write(struct objs *o, uint32_t gen)
{
    uint32_t *sh = o->shared.contents, *a = o->ncpages[0], *b = o->ncpages[1];
    sh[0] = 0x51000000u | gen; sh[1023] = 0x52000000u | gen;
    a[0] = 0x61000000u | gen; a[4095] = 0x62000000u | gen;
    b[0] = 0x71000000u | gen; b[4095] = 0x72000000u | gen;
    o->gen = gen;
}

static int cpu_same(struct objs *o)
{
    const uint32_t g = o->gen, *sh = o->shared.contents, *a = o->ncpages[0], *b = o->ncpages[1];
    if (sh[0] != (0x51000000u | g) || sh[1023] != (0x52000000u | g)) return 0;
    if (a[0] != (0x61000000u | g) || a[4095] != (0x62000000u | g)) return 0;
    if (b[0] != (0x71000000u | g) || b[4095] != (0x72000000u | g)) return 0;
    if (o->nc[0].contents != o->ncpages[0] || o->nc[1].contents != o->ncpages[1]) return 0;
    return 1;
}

static int surfaces_same(struct objs *o)
{
    for (int k = 0; k < NTEX; k++) {
        IOSurfaceLock(o->surf[k], kIOSurfaceLockReadOnly, NULL);
        const uint8_t *base = IOSurfaceGetBaseAddress(o->surf[k]);
        const size_t row = IOSurfaceGetBytesPerRow(o->surf[k]);
        int ok = 1;
        for (int y = 0; y < TEXW && ok; y++)
            for (int x = 0; x < TEXW; x++)
                if (((const uint32_t *)(base + y * row))[x] != tex_colour(k)) { ok = 0; break; }
        IOSurfaceUnlock(o->surf[k], kIOSurfaceLockReadOnly, NULL);
        if (!ok) return 0;
    }
    return 1;
}

static int make(struct objs *o)
{
    id<MTLDevice> d = o->d;
    o->q = [d newCommandQueue];
    o->shared = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    o->priv = [d newBufferWithLength:4096 options:MTLResourceStorageModePrivate];
    o->rb = [d newBufferWithLength:RBBYTES options:MTLResourceStorageModeShared];
    for (int k = 0; k < 2; k++) {
        vm_address_t a = 0;
        if (vm_allocate(mach_task_self(), &a, NCBYTES, VM_FLAGS_ANYWHERE) != KERN_SUCCESS) { printf("vm_allocate failed\n"); return -1; }
        o->ncpages[k] = (void *)a;
        o->nc[k] = [d newBufferWithBytesNoCopy:o->ncpages[k] length:NCBYTES options:MTLResourceStorageModeShared deallocator:nil];
    }
    if (!o->q || !o->shared || !o->priv || !o->rb || !o->nc[0] || !o->nc[1]) { printf("buffers refused\n"); return -1; }
    cpu_write(o, 1);
    /* the Private buffer: its words through a staging buffer, once */
    id<MTLBuffer> st = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    uint32_t *sw = st.contents;
    sw[0] = 0x81000001u; sw[1023] = 0x82000001u;
    for (int k = 0; k < NTEX; k++) {
        NSDictionary *p = @{ (id)kIOSurfaceWidth: @(TEXW), (id)kIOSurfaceHeight: @(TEXW), (id)kIOSurfaceBytesPerElement: @4,
                             (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA') };
        o->surf[k] = IOSurfaceCreate((__bridge CFDictionaryRef)p);
        if (!o->surf[k]) { printf("IOSurfaceCreate failed\n"); return -1; }
        IOSurfaceLock(o->surf[k], 0, NULL);
        uint8_t *base = IOSurfaceGetBaseAddress(o->surf[k]);
        const size_t row = IOSurfaceGetBytesPerRow(o->surf[k]);
        for (int y = 0; y < TEXW; y++)
            for (int x = 0; x < TEXW; x++) ((uint32_t *)(base + y * row))[x] = tex_colour(k);
        IOSurfaceUnlock(o->surf[k], 0, NULL);
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:TEXW height:TEXW mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        o->tex[k] = [d newTextureWithDescriptor:td iosurface:o->surf[k] plane:0];
        if (!o->tex[k]) { printf("IOSurface texture %d refused\n", k); return -1; }
    }
    MTLTextureDescriptor *dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:DST height:DST mipmapped:NO];
    dd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    dd.storageMode = MTLStorageModePrivate;
    o->dst = [d newTextureWithDescriptor:dd];
    MTLTextureDescriptor *zd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:DST height:DST mipmapped:NO];
    zd.usage = MTLTextureUsageRenderTarget;
    zd.storageMode = MTLStorageModePrivate;
    o->depth = [d newTextureWithDescriptor:zd];
    if (!o->dst || !o->depth) { printf("targets refused\n"); return -1; }
    NSError *e = nil;
    id<MTLLibrary> lib = [d newLibraryWithSource:kSource options:nil error:&e];
    if (!lib) { printf("library: %s\n", e.localizedDescription.UTF8String ?: "?"); return -1; }
    MTLRenderPipelineDescriptor *rp = [MTLRenderPipelineDescriptor new];
    rp.vertexFunction = [lib newFunctionWithName:@"rv"];
    rp.fragmentFunction = [lib newFunctionWithName:@"rf"];
    rp.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    rp.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    o->rps = [d newRenderPipelineStateWithDescriptor:rp error:&e];
    rp.depthAttachmentPixelFormat = MTLPixelFormatInvalid;
    o->lps = [d newRenderPipelineStateWithDescriptor:rp error:&e];
    o->cps = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"rc"] error:&e];
    o->fps = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"nvg_fault"] error:&e];
    if (!o->rps || !o->lps || !o->cps || !o->fps) { printf("pipelines: %s\n", e.localizedDescription.UTF8String ?: "?"); return -1; }
    MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterNearest;
    o->smp = [d newSamplerStateWithDescriptor:sd];
    MTLDepthStencilDescriptor *dsd = [MTLDepthStencilDescriptor new];
    dsd.depthCompareFunction = MTLCompareFunctionLessEqual;
    dsd.depthWriteEnabled = YES;
    o->dss = [d newDepthStencilStateWithDescriptor:dsd];
    id<MTLCommandBuffer> cb = [o->q commandBuffer];
    id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
    [b copyFromBuffer:st sourceOffset:0 toBuffer:o->priv destinationOffset:0 size:4096];
    [b endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("Private buffer upload: status %lu\n", (unsigned long)cb.status); return -1; }
    return 0;
}

static void window_open(struct objs *o)
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    o->win = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, 256, 256) styleMask:NSWindowStyleMaskTitled
                                           backing:NSBackingStoreBuffered defer:NO];
    o->win.releasedWhenClosed = NO;
    o->win.title = @"NVGMetal recovery probe";
    o->layer = [CAMetalLayer layer];
    o->layer.device = o->d;
    o->layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    o->layer.drawableSize = CGSizeMake(256, 256);
    o->win.contentView.wantsLayer = YES;
    o->win.contentView.layer = o->layer;
    [o->win makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

static void pump(void)
{
    for (;;) {
        NSEvent *ev = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!ev) break;
        [NSApp sendEvent:ev];
    }
}

/* commit and wait at most 10 s; 1: completed */
static int run(id<MTLCommandBuffer> cb, unsigned long *status, NSString **err)
{
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(sem); }];
    [cb commit];
    if (dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC))) { *status = 99; *err = @"not completed in 10 s"; return 0; }
    *status = (unsigned long)cb.status;
    *err = cb.error.localizedDescription;
    return cb.status == MTLCommandBufferStatusCompleted;
}

/* one frame; 1: good. why: what was wrong */
static int frame(struct objs *o, unsigned i, char *why, size_t why_len)
{
    id<MTLCommandBuffer> cb = [o->q commandBuffer];
    if (!cb) { snprintf(why, why_len, "no command buffer"); return 0; }
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = o->dst;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    rp.depthAttachment.texture = o->depth;
    rp.depthAttachment.loadAction = MTLLoadActionClear;
    rp.depthAttachment.storeAction = MTLStoreActionDontCare;
    rp.depthAttachment.clearDepth = 1.0;
    id<MTLRenderCommandEncoder> r = [cb renderCommandEncoderWithDescriptor:rp];
    [r setRenderPipelineState:o->rps];
    [r setDepthStencilState:o->dss];
    [r setFragmentTexture:o->tex[i % NTEX] atIndex:0];
    [r setFragmentSamplerState:o->smp atIndex:0];
    [r drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [r endEncoding];
    id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    [c setComputePipelineState:o->cps];
    [c setBuffer:o->shared offset:0 atIndex:0];
    [c setBuffer:o->priv offset:0 atIndex:1];
    [c setBuffer:o->nc[0] offset:0 atIndex:2];
    [c setBuffer:o->nc[1] offset:0 atIndex:3];
    [c setBuffer:o->rb offset:0 atIndex:4];
    [c dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [c endEncoding];
    id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
    [b copyFromTexture:o->dst sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(DST / 2, DST / 2, 0) sourceSize:MTLSizeMake(1, 1, 1)
              toBuffer:o->rb destinationOffset:PIXOFF destinationBytesPerRow:4 destinationBytesPerImage:4];
    [b endEncoding];
    id<CAMetalDrawable> dr = nil;
    if (o->layer && (dr = [o->layer nextDrawable])) {
        MTLRenderPassDescriptor *lp = [MTLRenderPassDescriptor renderPassDescriptor];
        lp.colorAttachments[0].texture = dr.texture;
        lp.colorAttachments[0].loadAction = MTLLoadActionClear;
        lp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> l = [cb renderCommandEncoderWithDescriptor:lp];
        [l setRenderPipelineState:o->lps];
        [l setFragmentTexture:o->tex[i % NTEX] atIndex:0];
        [l setFragmentSamplerState:o->smp atIndex:0];
        [l drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        [l endEncoding];
        [cb presentDrawable:dr];
    }
    memset(o->rb.contents, 0, RBBYTES);
    unsigned long st = 0;
    NSString *err = nil;
    if (!run(cb, &st, &err)) { snprintf(why, why_len, "status %lu: %s", st, err.UTF8String ?: "no error"); return 0; }
    const uint32_t g = o->gen, *w = o->rb.contents;
    const uint32_t want[OUTWORDS] = { 0x51000000u | g, 0x52000000u | g, 0x81000001u, 0x82000001u,
                                      0x61000000u | g, 0x62000000u | g, 0x71000000u | g, 0x72000000u | g };
    for (int k = 0; k < OUTWORDS; k++)
        if (w[k] != want[k]) { snprintf(why, why_len, "compute word %d: %#x, wanted %#x", k, w[k], want[k]); return 0; }
    const uint32_t px = *(const uint32_t *)((const uint8_t *)o->rb.contents + PIXOFF);
    if (px != tex_colour(i % NTEX)) { snprintf(why, why_len, "pixel %#x, wanted %#x (texture %u)", px, tex_colour(i % NTEX), i % NTEX); return 0; }
    return 1;
}

static void fault(struct objs *o)
{
    id<MTLCommandBuffer> cb = [o->q commandBuffer];
    if (!cb) { printf("fault: no command buffer\n"); return; }
    id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    const uint64_t bad = 0xdead00000000ull;
    [c setComputePipelineState:o->fps];
    [c setBytes:&bad length:sizeof bad atIndex:0];
    [c dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [c endEncoding];
    unsigned long st = 0;
    NSString *err = nil;
    run(cb, &st, &err);
    printf("fault: command buffer status %lu error %s\n", st, err.UTF8String ?: "none");
}

/* --lose-at: the device's core (NVGMTLDevice -core) and the core's own entry points, from the bundle as loaded */
static void *core_fn(NSBundle *bu, const char *name)
{
    void *h = dlopen(bu.executablePath.fileSystemRepresentation, RTLD_NOW);   /* loaded already: its handle */
    return h ? dlsym(h, name) : NULL;
}
static void *core_of(id dev)
{
    SEL s = NSSelectorFromString(@"core");
    if (![dev respondsToSelector:s]) return NULL;
    return ((void *(*)(id, SEL))[dev methodForSelector:s])(dev, s);
}
static long generation_of(NSBundle *bu, id dev)
{
    unsigned (*gen)(void *) = (unsigned (*)(void *))core_fn(bu, "nvg_device_generation");
    void *core = core_of(dev);
    return gen && core ? (long)gen(core) : -1;
}
static int lose(NSBundle *bu, id dev)
{
    void (*mark)(void *) = (void (*)(void *))core_fn(bu, "nvg_device_mark_lost");
    void *core = core_of(dev);
    if (!mark || !core) { printf("lose: %s\n", mark ? "the device has no core" : "the bundle does not export nvg_device_mark_lost"); return -1; }
    mark(core);
    printf("lose: the device counts as lost (no GPU fault), generation %ld\n", generation_of(bu, dev));
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s NVGMetal.bundle [service] [--frames N] [--fault-at K | --lose-at K] [--window]\n", argv[0]); return 2; }
        const char *svc_name = "NVGAccelerator";
        unsigned frames = 2400, fault_at = 0, lose_at = 0;
        int window = 0;
        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (unsigned)strtoul(argv[++i], NULL, 10);
            else if (!strcmp(argv[i], "--fault-at") && i + 1 < argc) fault_at = (unsigned)strtoul(argv[++i], NULL, 10);
            else if (!strcmp(argv[i], "--lose-at") && i + 1 < argc) lose_at = (unsigned)strtoul(argv[++i], NULL, 10);
            else if (!strcmp(argv[i], "--window")) window = 1;
            else svc_name = argv[i];
        }
        if (!getenv("NVG_RECOVER")) setenv("NVG_RECOVER", "1", 1);
        if (fault_at && lose_at) { fprintf(stderr, "--fault-at or --lose-at, not both\n"); return 2; }
        printf("NVG_RECOVER=%s, %u frames, %s %s%u\n", getenv("NVG_RECOVER"), frames, lose_at ? "loss without a fault" : "fault",
               fault_at || lose_at ? "at frame " : "none", fault_at ? fault_at : lose_at);
        NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bu || ![bu loadAndReturnError:&err]) { printf("NVGMETAL_RECOVER FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_RECOVER FAIL no %s service\n", svc_name); return 1; }
        struct objs o = { 0 };
        o.d = [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!o.d) { printf("NVGMETAL_RECOVER FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", o.d.name.UTF8String, svc_name);
        if (make(&o)) { printf("NVGMETAL_RECOVER FAIL objects\n"); return 1; }
        check(1, @"long-lived objects made (Shared, Private, 2 no-copy, 8 IOSurface textures, targets, pipelines, sampler)");
        if (window) window_open(&o);

        const unsigned need_after = 300;
        unsigned good_since_write = 0, good_before = 0, failed_frames = 0, good_after = 0, run_after = 0, bad_after_recovery = 0;
        double t_fault = 0, t_err = -1, t_good = -1;
        int faulted = 0, recovered = 0, wrote = 0, cpu_ok_at_recovery = -1, surf_ok_at_recovery = -1, give_up = 0, lost = -1;
        long gen_before = -1;
        char why[160], last_why[160] = "";
        for (unsigned i = 0; i < frames && !give_up; i++) {
            if (window) pump();
            if (fault_at && i == fault_at) { t_fault = now_s(); faulted = 1; fault(&o); }
            if (lose_at && i == lose_at) { t_fault = now_s(); faulted = 1; gen_before = generation_of(bu, o.d); lost = lose(bu, o.d); }
            const int ok = frame(&o, i, why, sizeof why);
            const double t = now_s();
            if (!ok) {
                failed_frames++;
                if (strcmp(why, last_why)) { printf("frame %u: %s\n", i, why); snprintf(last_why, sizeof last_why, "%s", why); }
                if (faulted && t_err < 0) t_err = t - t_fault;
                if (recovered) { bad_after_recovery++; run_after = 0; }
                if (faulted && !recovered && t - t_fault > 90) { printf("no good frame 90 s after the fault: giving up\n"); give_up = 1; }
            } else {
                last_why[0] = 0;
                if (wrote) good_since_write++;
                if (!faulted) good_before++;
                else {
                    if (!recovered) {
                        recovered = 1; t_good = t - t_fault;
                        cpu_ok_at_recovery = cpu_same(&o);
                        surf_ok_at_recovery = surfaces_same(&o);
                        printf("frame %u: first good frame %.2f s after the fault\n", i, t_good);
                    }
                    good_after++; run_after++;
                    if (run_after >= need_after && wrote) break;
                }
            }
            /* the new write through the old CPU pointers: at the first good frame after the fault, or at N/2 dry */
            if (!wrote && ((faulted && recovered) || (!fault_at && !lose_at && i == frames / 2))) {
                cpu_write(&o, 2); wrote = 1; run_after = recovered ? 0 : run_after;
                printf("frame %u: the CPU wrote new words through the old pointers (contents, no-copy pages)\n", i);
            }
            usleep(16000);
        }
        printf("good frames before the fault: %u\n", good_before);
        printf("seconds to the first error: %.2f\n", t_err);
        printf("seconds to the first good frame: %.2f\n", t_good);
        printf("failed frames: %u\n", failed_frames);
        if (!fault_at && !lose_at) {
            check(failed_frames == 0, [NSString stringWithFormat:@"dry run: every frame good (%u failed)", failed_frames]);
            check(wrote, @"dry run: the write through the old CPU pointers was made");
        } else {
            if (fault_at) check(faulted && t_err >= 0, @"the fault made frames fail");
            else {
                const long gen_after = generation_of(bu, o.d);
                check(lost == 0 && gen_before >= 0 && gen_after == gen_before + 1,
                      [NSString stringWithFormat:@"the device was counted as lost and rebuilt once (generation %ld -> %ld)", gen_before, gen_after]);
            }
            check(recovered && t_good < 90, [NSString stringWithFormat:@"good frames again in less than 90 s (%.2f s)", t_good]);
            check(run_after >= need_after && !bad_after_recovery,
                  [NSString stringWithFormat:@"the %u frames after the first good one all good with the same objects (%u good, %u bad)",
                                             need_after, good_after, bad_after_recovery]);
            check(cpu_ok_at_recovery == 1, @"the CPU's words of the Shared buffer and the no-copy pages unchanged by the recovery");
            check(surf_ok_at_recovery == 1, @"the IOSurfaces' bytes unchanged by the recovery");
        }
        check(wrote && o.gen == 2 && good_since_write > 0,
              [NSString stringWithFormat:@"a new write through the old CPU pointers reaches the GPU (%u good frames after it)", good_since_write]);
        check(cpu_same(&o), @"the CPU's words still the ones written last");
        check(surfaces_same(&o), @"the IOSurfaces' bytes still the CPU's");
        if (o.win) [o.win close];
        if (failed) printf("NVGMETAL_RECOVER FAIL %d/%d\n", failed, checks);
        else printf("NVGMETAL_RECOVER PASS %d/%d\n", checks, checks);
        return failed != 0;
    }
}
