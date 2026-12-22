// bufarr: a kernel whose argument 0 is an array of buffers (array_ref<void>, [[buffer(0..N-1)]] with a count, as
// MPSNDArray's "buffers"), PB7. The kernels are AIR written by hand (MSL cannot spell that argument), packed with
// xcrun metallib: A reads bufs[0], bufs[1] and writes bufs[2] itself; B does the same in a [[visible]] function it
// calls through NAME.MTL_VISIBLE_FN_REF. Each output is checked against the CPU: out = in0 + 2 * in1.
// build: clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit bufarr.m -o bufarr
// usage: bufarr BUNDLE LIB.metallib KERNEL[@LINKLIB.metallib:FN] [LIB KERNEL ...]     prints BUFARR lines and BUFARR PASS|FAIL
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 4 || argc % 2) { printf("usage: bufarr BUNDLE LIB KERNEL [LIB KERNEL ...]\nBUFARR FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("BUFARR FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("BUFARR FAIL no NVGMTLDevice\n"); return 1; }
    id<MTLCommandQueue> q = [d newCommandQueue];
    int fails = 0;
    enum { N = 256 };
    for (int a = 2; a + 1 < argc; a += 2) @autoreleasepool {
        NSData *data = [NSData dataWithContentsOfFile:@(argv[a])];
        dispatch_data_t dd = data ? dispatch_data_create(data.bytes, data.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) : nil;
        id<MTLLibrary> lib = dd ? [d newLibraryWithData:dd error:&e] : nil;
        // KERNEL@LINKLIB:FN: FN of LINKLIB goes into the pipeline's linkedFunctions (what MPSKernelDAG hands its kernels)
        NSArray<NSString *> *kp = [@(argv[a + 1]) componentsSeparatedByString:@"@"];
        id<MTLFunction> f = [lib newFunctionWithName:kp[0]];
        id<MTLComputePipelineState> ps = nil;
        if (f && kp.count > 1) {
            NSArray<NSString *> *lp = [kp[1] componentsSeparatedByString:@":"];
            NSData *ld = [NSData dataWithContentsOfFile:lp[0]];
            id<MTLLibrary> ll = ld ? [d newLibraryWithData:dispatch_data_create(ld.bytes, ld.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) error:&e] : nil;
            NSMutableArray *lfs = [NSMutableArray array];
            for (NSString *fnn in [lp[1] componentsSeparatedByString:@","]) { id<MTLFunction> x = [ll newFunctionWithName:fnn]; if (x) [lfs addObject:x]; }
            id<MTLFunction> lf = lfs.count ? lfs[0] : nil;
            MTLComputePipelineDescriptor *pd = [MTLComputePipelineDescriptor new];
            pd.computeFunction = f;
            MTLLinkedFunctions *lk = [MTLLinkedFunctions linkedFunctions]; lk.functions = lfs; pd.linkedFunctions = lk;
            ps = lf ? [d newComputePipelineStateWithDescriptor:pd options:0 reflection:nil error:&e] : nil;
        } else if (f) ps = [d newComputePipelineStateWithFunction:f error:&e];
        if (!ps) { printf("BUFARR %s FAIL load: %s\n", argv[a + 1], e ? e.localizedDescription.UTF8String : "no function"); fails++; continue; }
        id<MTLBuffer> b[3];
        for (int i = 0; i < 3; i++) b[i] = [d newBufferWithLength:2 * N options:MTLResourceStorageModeManaged];
        __fp16 *p0 = b[0].contents, *p1 = b[1].contents, *p2 = b[2].contents;
        for (unsigned t = 0; t < N; t++) { p0[t] = (__fp16)(t * 0.5f); p1[t] = (__fp16)(t * 0.25f); p2[t] = (__fp16)-7.0f; }
        for (int i = 0; i < 3; i++) [b[i] didModifyRange:NSMakeRange(0, 2 * N)];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        [ce setComputePipelineState:ps];
        for (int i = 0; i < 3; i++) [ce setBuffer:b[i] offset:0 atIndex:i];
        // kc: the loop kernel (C): 18 rounds staging through threadgroup memory past 2048 B, barriers, its reads and its
        // write in linked [[visible]] functions; dispatched as 4 groups of 64 with 2304 B of threadgroup memory
        const BOOL loop = [kp[0] hasPrefix:@"kc"];
        if (loop) { [ce setThreadgroupMemoryLength:2304 atIndex:0]; [ce dispatchThreadgroups:MTLSizeMake(N / 64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)]; }
        else [ce dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
        [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
        unsigned bad = 0, untouched = 0; float firstGot = 0, firstWant = 0;
        for (unsigned t = 0; t < N; t++) {
            float want = t * 0.5f + 2 * t * 0.25f, got = (float)p2[t];
            if (loop) { want = 2 * t * 0.25f; unsigned g = t / 64, l = t % 64;
                for (unsigned k = 0; k < 18; k++) want += (float)(__fp16)((((g * 64 + (l ^ 1)) + k) & 255) * 0.5f); }
            if (got == -7.0f) untouched++;
            if (fabsf(got - want) > 0.01f * (1 + want)) { if (!bad) { firstGot = got; firstWant = want; } bad++; }
        }
        printf("BUFARR %s %s status %ld bad %u/%u untouched %u (first bad got %g want %g) [out1=%g out2=%g]\n", argv[a + 1],
               bad ? "FAIL" : "PASS", (long)cb.status, bad, N, untouched, firstGot, firstWant, (float)p2[1], (float)p2[2]);
        if (bad) fails++;
    }
    printf(fails ? "BUFARR FAIL\n" : "BUFARR PASS\n");
    return fails != 0;
} }
