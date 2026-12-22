// texatom1 (texture atomics, 22-dic): where a single atomic_fetch_add (or, as control, a write) lands.
// usage: texatom1 BUNDLE texatom1.metallib KIND(2d|1d|buf) W(H=W for 2d) STORAGE(managed|private|shared) OP(add|write) x,y [x,y ...]
// After each op (one thread) every texel is read back by a kernel and printed (non-zero ones as (x,y)=v), with the
// value the atomic returned. Ends TEXATOM1 PASS when each add lands at its coordinate and counts, FAIL otherwise.
// build: xcrun metal -c texatom1.metal -o texatom1.air && xcrun metallib texatom1.air -o texatom1.metallib
//        clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit texatom1.m -o texatom1
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

struct Op { uint32_t x, y, op, pad; };

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 8) { printf("usage: texatom1 BUNDLE LIB 2d|1d|buf W managed|private|shared add|write x,y ...\nTEXATOM1 FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("TEXATOM1 FAIL bundle\n"); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("TEXATOM1 FAIL no NVGMTLDevice\n"); return 1; }
    NSData *data = [NSData dataWithContentsOfFile:@(argv[2])];
    id<MTLLibrary> lib = [d newLibraryWithData:dispatch_data_create(data.bytes, data.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) error:&e];
    const char *kind = argv[3]; const uint32_t W = (uint32_t)atoi(argv[4]), H = !strcmp(kind, "2d") ? W : 1, N = W * H;
    MTLStorageMode sm = !strcmp(argv[5], "private") ? MTLStorageModePrivate : !strcmp(argv[5], "shared") ? MTLStorageModeShared : MTLStorageModeManaged;
    const uint32_t op = !strcmp(argv[6], "write");
    id<MTLComputePipelineState> po = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:[NSString stringWithFormat:@"one%s", kind]] error:&e];
    id<MTLComputePipelineState> pr = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:[NSString stringWithFormat:@"rd%s", kind]] error:&e];
    if (!po || !pr) { printf("TEXATOM1 FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLTexture> t;
    MTLTextureUsage u = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    if (@available(macOS 14.0, *)) u |= MTLTextureUsageShaderAtomic;
    id<MTLBuffer> tb = nil;
    if (!strcmp(kind, "buf")) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor textureBufferDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:W resourceOptions:MTLResourceStorageModeShared usage:u];
        tb = [d newBufferWithLength:W * 4 options:MTLResourceStorageModeShared];
        memset(tb.contents, 0, W * 4);
        t = [tb newTextureWithDescriptor:td offset:0 bytesPerRow:W * 4];
    } else {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:W height:H mipmapped:NO];
        if (!strcmp(kind, "1d")) td.textureType = MTLTextureType1D;
        td.usage = u; td.storageMode = sm;
        t = [d newTextureWithDescriptor:td];
    }
    if (!t) { printf("TEXATOM1 FAIL texture\n"); return 1; }
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLBuffer> zb = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared]; memset(zb.contents, 0, N * 4);
    if (!tb) {   // zero it on the GPU (works for every storage mode)
        id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
        [be copyFromBuffer:zb sourceOffset:0 sourceBytesPerRow:W * 4 sourceBytesPerImage:N * 4 sourceSize:MTLSizeMake(W, H, 1)
                 toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
    }
    id<MTLBuffer> rb = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> ret = [d newBufferWithLength:16 options:MTLResourceStorageModeShared];
    uint32_t *want = calloc(N, 4); int fails = 0;
    printf("TEXATOM1 %s %ux%u %s %s\n", kind, W, H, argv[5], argv[6]);
    for (int a = 7; a < argc; a++) {
        struct Op o = { 0, 0, op, 0 }; sscanf(argv[a], "%u,%u", &o.x, &o.y);
        memset(ret.contents, 0xee, 16); memset(rb.contents, 0xee, N * 4);
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:po]; [ce setTexture:t atIndex:0]; [ce setBytes:&o length:sizeof o atIndex:0]; [ce setBuffer:ret offset:0 atIndex:1];
        [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [ce endEncoding];
        ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:pr]; [ce setTexture:t atIndex:0]; [ce setBuffer:rb offset:0 atIndex:0];
        [ce dispatchThreads:MTLSizeMake(W, H, 1) threadsPerThreadgroup:MTLSizeMake(W < 16 ? W : 16, H < 16 ? H : 16, 1)];
        [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        if (cb.error) { printf("TEXATOM1 FAIL gpu: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
        uint32_t idx = o.y * W + o.x, expect_ret = want[idx];
        want[idx] = op ? 7 : want[idx] + 1;
        const uint32_t *v = rb.contents; int bad = 0;
        printf("  op at (%u,%u): returned %u (want %u); non-zero texels:", o.x, o.y, *(uint32_t *)ret.contents, expect_ret);
        int shown = 0;
        for (uint32_t i = 0; i < N; i++) {
            if (v[i] != want[i]) bad++;
            if (v[i] && shown++ < 12) printf(" (%u,%u)=%u", i % W, i / W, v[i]);
        }
        if (!op && *(uint32_t *)ret.contents != expect_ret) bad++;
        printf("%s  -> %s\n", shown > 12 ? " ..." : "", bad ? "FAIL" : "ok");
        fails += bad != 0;
    }
    printf("TEXATOM1 %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
} }
