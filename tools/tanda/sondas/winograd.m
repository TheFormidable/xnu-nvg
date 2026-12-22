// winograd: correctness of MPSCNNConvolution 3x3 (stride 1, zero padding, "same") on an NVGMetal device against
// the same convolution on the CPU, float32 and float16 images. Logs every function MPS asks of its libraries
// (FN lines), to tell whether the cnnConvWinograd_* kernels (llvm.agx2 matmad, air2nvvm 88b916bf) are the ones that ran.
// build: clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework MetalPerformanceShaders -framework MetalPerformanceShadersGraph -framework IOKit winograd.m -o winograd
// usage: winograd BUNDLE      prints one WINO line per case and WINOGRAD PASS|FAIL
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>
#import <IOKit/IOKitLib.h>
#import <objc/runtime.h>
#include <math.h>

static id<MTLDevice> d;
static NSMutableOrderedSet<NSString *> *fns;

static void note(NSString *n) { if (n) @synchronized (fns) { [fns addObject:n]; } }
static void hook(Class c, SEL s, IMP (^make)(IMP old)) {
    Method m = class_getInstanceMethod(c, s);
    if (m) method_setImplementation(m, make(method_getImplementation(m)));
}
static void hook_library(Class c) {
    hook(c, @selector(newFunctionWithName:), ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, NSString *n) { note(n); return ((id (*)(id, SEL, NSString *))old)(self, @selector(newFunctionWithName:), n); });
    });
    hook(c, @selector(newFunctionWithName:constantValues:error:), ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, NSString *n, id v, NSError **e) {
            note(n); return ((id (*)(id, SEL, NSString *, id, NSError **))old)(self, @selector(newFunctionWithName:constantValues:error:), n, v, e); });
    });
    hook(c, @selector(newFunctionWithDescriptor:error:), ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, MTLFunctionDescriptor *fd, NSError **e) {
            note(fd.name); return ((id (*)(id, SEL, id, NSError **))old)(self, @selector(newFunctionWithDescriptor:error:), fd, e); });
    });
    hook(c, @selector(newFunctionWithName:constantValues:completionHandler:), ^IMP(IMP old) {
        return imp_implementationWithBlock(^void(id self, NSString *n, id v, id h) {
            note(n); ((void (*)(id, SEL, NSString *, id, id))old)(self, @selector(newFunctionWithName:constantValues:completionHandler:), n, v, h); });
    });
}

/* WINO_TRACE: what MPS hands the device's stitcher (functions, their libraries and Apple twins, the graphs), and which
 * of those libraries define each graph's function names, to tell a duplicated symbol's origin */
static void trace_stitch(MTLStitchedLibraryDescriptor *sd) {
    printf("STITCH functions %lu graphs %lu\n", (unsigned long)sd.functions.count, (unsigned long)sd.functionGraphs.count);
    NSMutableSet *names = [NSMutableSet set];
    for (MTLFunctionStitchingGraph *g in sd.functionGraphs) {
        NSMutableArray *nn = [NSMutableArray array];
        for (MTLFunctionStitchingFunctionNode *n in g.nodes) { [nn addObject:n.name]; [names addObject:n.name]; }
        printf("STITCH graph %s nodes [%s] out %s\n", g.functionName.UTF8String, [nn componentsJoinedByString:@","].UTF8String,
               g.outputNode.name.UTF8String);
    }
    NSMutableArray *alibs = [NSMutableArray array];
    for (id f in sd.functions) {
        id lib = [f respondsToSelector:@selector(nvgLibrary)] ? [f performSelector:@selector(nvgLibrary)] : nil;
        id twin = [f respondsToSelector:@selector(appleTwin)] ? [f performSelector:@selector(appleTwin)] : nil;
        id al = [lib respondsToSelector:@selector(appleLibrary)] ? [lib performSelector:@selector(appleLibrary)] : nil;
        id tl = [twin respondsToSelector:@selector(library)] ? [twin performSelector:@selector(library)] : nil;
        NSData *ld = [lib respondsToSelector:@selector(data)] ? [lib performSelector:@selector(data)] : nil;
        printf("STITCH fn %s %s lib %p (%s) twin %p %s twinlib %p applelib %p fc %d\n", [[f name] UTF8String], object_getClassName(f),
               (__bridge void *)lib, object_getClassName(lib), (__bridge void *)twin, object_getClassName(twin), (__bridge void *)tl,
               (__bridge void *)al, [f respondsToSelector:@selector(functionConstantsDictionary)] ? (int)[[f functionConstantsDictionary] count] : -1);
        printf("STITCH   data %p %lu B\n", ld.bytes, (unsigned long)ld.length);
        id l2 = tl ?: al ?: lib;
        if (l2 && ![alibs containsObject:l2]) [alibs addObject:l2];
    }
    for (id l in alibs) {
        NSArray *fn = [l respondsToSelector:@selector(functionNames)] ? [l functionNames] : @[];
        NSMutableArray *hit = [NSMutableArray array];
        for (NSString *n in fn) if ([n isEqualToString:@"read_f"] || [names containsObject:n]) [hit addObject:n];
        printf("STITCH lib %p %s functions %lu defines [%s]\n", (__bridge void *)l, object_getClassName(l), (unsigned long)fn.count,
               [hit componentsJoinedByString:@","].UTF8String);
    }
}
static void hook_stitch(Class c) {
    hook(c, @selector(newLibraryWithStitchedDescriptor:error:), ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, MTLStitchedLibraryDescriptor *sd, NSError **e) {
            printf("STITCH via newLibraryWithStitchedDescriptor:error:\n"); trace_stitch(sd);
            id r = ((id (*)(id, SEL, id, NSError **))old)(self, @selector(newLibraryWithStitchedDescriptor:error:), sd, e);
            printf("STITCH -> %p %s\n", (__bridge void *)r, r ? "" : (e && *e ? (*e).localizedDescription.UTF8String : "nil"));
            return r; });
    });
    SEL sa = sel_registerName("newLibraryWithStitchedDescriptorSPI:error:");
    hook(c, sa, ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, id sd, NSError **e) {
            printf("STITCH via SPI (%s)\n", object_getClassName(sd)); if ([sd isKindOfClass:[MTLStitchedLibraryDescriptor class]]) trace_stitch(sd);
            id r = ((id (*)(id, SEL, id, NSError **))old)(self, sa, sd, e);
            printf("STITCH SPI -> %p %s\n", (__bridge void *)r, r ? "" : (e && *e ? (*e).localizedDescription.UTF8String : "nil"));
            return r; });
    });
    SEL sb = sel_registerName("newLibraryWithStitchedDescriptor:destinationBinaryArchive:error:");
    hook(c, sb, ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, id sd, id ar, NSError **e) {
            printf("STITCH via destinationBinaryArchive (%s, archive %s)\n", object_getClassName(sd), object_getClassName(ar));
            if ([sd isKindOfClass:[MTLStitchedLibraryDescriptor class]]) trace_stitch(sd);
            id r = ((id (*)(id, SEL, id, id, NSError **))old)(self, sb, sd, ar, e);
            printf("STITCH archive -> %p %s\n", (__bridge void *)r, r ? "" : (e && *e ? (*e).localizedDescription.UTF8String : "nil"));
            return r; });
    });
    SEL sc = sel_registerName("newLibraryWithDAG:functions:error:");
    hook(c, sc, ^IMP(IMP old) {
        return imp_implementationWithBlock(^id(id self, NSString *dag, NSArray *fns, NSError **e) {
            printf("STITCH via DAG: %s\nSTITCH DAG END\n", dag.UTF8String);
            for (id f in fns) {
                NSData *air = [f respondsToSelector:@selector(air)] ? [f performSelector:@selector(air)] : nil;
                uint64_t h = 1469598103934665603ull; const uint8_t *bp = air.bytes; for (NSUInteger i = 0; i < air.length; i++) { h ^= bp[i]; h *= 1099511628211ull; }
                id lib = [f respondsToSelector:@selector(nvgLibrary)] ? [f performSelector:@selector(nvgLibrary)] : nil;
                id twin = [f respondsToSelector:@selector(appleTwin)] ? [f performSelector:@selector(appleTwin)] : nil;
                NSString *fa = [f respondsToSelector:@selector(fcArgument)] ? [f performSelector:@selector(fcArgument)] : nil;
                printf("STITCH dagfn %s %p lib %p data %lu air %lu %016llx fc [%s] twin %p\n", [[f name] UTF8String], (__bridge void *)f,
                       (__bridge void *)lib, (unsigned long)[[lib performSelector:@selector(data)] length], (unsigned long)air.length,
                       (unsigned long long)h, fa.UTF8String ?: "", (__bridge void *)twin);
            }
            id r = ((id (*)(id, SEL, id, id, NSError **))old)(self, sc, dag, fns, e);
            printf("STITCH DAG -> %p %s\n", (__bridge void *)r, r ? "" : (e && *e ? (*e).localizedDescription.UTF8String : "nil"));
            return r; });
    });
    SEL sd2 = sel_registerName("newLibraryWithStitchedDescriptor:completionHandler:");
    hook(c, sd2, ^IMP(IMP old) {
        return imp_implementationWithBlock(^void(id self, id sd, id h) {
            printf("STITCH via completionHandler\n"); if ([sd isKindOfClass:[MTLStitchedLibraryDescriptor class]]) trace_stitch(sd);
            ((void (*)(id, SEL, id, id))old)(self, sd2, sd, h); });
    });
}
@interface WDS : NSObject <MPSCNNConvolutionDataSource>
@property (nonatomic) NSUInteger cin, cout;
@property (nonatomic) float *w, *b;
@property (nonatomic) __fp16 *wh;
@end
@implementation WDS
- (MPSDataType)dataType { return _wh ? MPSDataTypeFloat16 : MPSDataTypeFloat32; }
- (MPSCNNConvolutionDescriptor *)descriptor {
    MPSCNNConvolutionDescriptor *c = [MPSCNNConvolutionDescriptor cnnConvolutionDescriptorWithKernelWidth:3 kernelHeight:3
                                       inputFeatureChannels:_cin outputFeatureChannels:_cout];
    c.strideInPixelsX = 1; c.strideInPixelsY = 1;
    return c;
}
- (void *)weights { return _wh ? (void *)_wh : (void *)_w; }
- (float *)biasTerms { return _b; }
- (BOOL)load { return YES; }
- (void)purge {}
- (NSString *)label { return @"winograd"; }
- (id)copyWithZone:(NSZone *)z { WDS *o = [WDS new]; o.cin = _cin; o.cout = _cout; o.w = _w; o.b = _b; o.wh = _wh; return o; }
@end

static uint32_t rng = 12345;
static float rnd(void) { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xffff) / 32768.0f - 1.0f; }

static int fails;
static id<MTLCommandQueue> q0(void) { static id<MTLCommandQueue> q; if (!q) q = [d newCommandQueue]; return q; }
enum { WH = 1, ACCH = 2 };
static void run_case(id<MTLCommandQueue> q, unsigned W, unsigned H, unsigned cin, unsigned cout, BOOL half, unsigned fl) {
    @autoreleasepool {
        [fns removeAllObjects];
        float *in = malloc(sizeof(float) * W * H * cin), *w = malloc(sizeof(float) * cout * 9 * cin), *b = malloc(sizeof(float) * cout);
        for (size_t i = 0; i < (size_t)W * H * cin; i++) in[i] = rnd();
        for (size_t i = 0; i < (size_t)cout * 9 * cin; i++) w[i] = rnd() / sqrtf(9.0f * cin);
        for (unsigned i = 0; i < cout; i++) b[i] = rnd() * 0.1f;
        if (half) for (size_t i = 0; i < (size_t)W * H * cin; i++) in[i] = (float)(__fp16)in[i];   /* what the image holds */
        __fp16 *wh = NULL;
        if (fl & WH) { wh = malloc(sizeof(__fp16) * cout * 9 * cin);
            for (size_t i = 0; i < (size_t)cout * 9 * cin; i++) { wh[i] = (__fp16)w[i]; w[i] = (float)wh[i]; } }
        WDS *ds = [WDS new]; ds.cin = cin; ds.cout = cout; ds.w = w; ds.b = b; ds.wh = wh;
        MPSCNNConvolution *cv = [[MPSCNNConvolution alloc] initWithDevice:d weights:ds];
        if (!cv) { printf("WINO %ux%u %u->%u %s FAIL no MPSCNNConvolution\n", W, H, cin, cout, half ? "f16" : "f32"); fails++; return; }
        cv.edgeMode = MPSImageEdgeModeZero;
        if (fl & ACCH) cv.accumulatorPrecisionOption = MPSNNConvolutionAccumulatorPrecisionOptionHalf;
        MPSImageFeatureChannelFormat fmt = half ? MPSImageFeatureChannelFormatFloat16 : MPSImageFeatureChannelFormatFloat32;
        MPSImage *src = [[MPSImage alloc] initWithDevice:d imageDescriptor:[MPSImageDescriptor imageDescriptorWithChannelFormat:fmt width:W height:H featureChannels:cin]];
        MPSImage *dst = [[MPSImage alloc] initWithDevice:d imageDescriptor:[MPSImageDescriptor imageDescriptorWithChannelFormat:fmt width:W height:H featureChannels:cout]];
        if (half) {
            __fp16 *h = malloc(sizeof(__fp16) * W * H * cin);
            for (size_t i = 0; i < (size_t)W * H * cin; i++) h[i] = (__fp16)in[i];
            [src writeBytes:h dataLayout:MPSDataLayoutHeightxWidthxFeatureChannels imageIndex:0]; free(h);
        } else [src writeBytes:in dataLayout:MPSDataLayoutHeightxWidthxFeatureChannels imageIndex:0];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        [cv encodeToCommandBuffer:cb sourceImage:src destinationImage:dst];
        [cb commit]; [cb waitUntilCompleted];
        float *got = malloc(sizeof(float) * W * H * cout);
        if (half) {
            __fp16 *h = malloc(sizeof(__fp16) * W * H * cout);
            [dst readBytes:h dataLayout:MPSDataLayoutHeightxWidthxFeatureChannels imageIndex:0];
            for (size_t i = 0; i < (size_t)W * H * cout; i++) got[i] = (float)h[i];
            free(h);
        } else [dst readBytes:got dataLayout:MPSDataLayoutHeightxWidthxFeatureChannels imageIndex:0];
        double maxerr = 0, maxref = 0; size_t bad = 0, nan = 0;
        for (unsigned y = 0; y < H; y++) for (unsigned x = 0; x < W; x++) for (unsigned o = 0; o < cout; o++) {
            double s = b[o];
            for (int ky = 0; ky < 3; ky++) for (int kx = 0; kx < 3; kx++) {
                int sy = (int)y + ky - 1, sx = (int)x + kx - 1;
                if (sy < 0 || sx < 0 || sy >= (int)H || sx >= (int)W) continue;
                const float *iv = in + ((size_t)sy * W + sx) * cin, *wv = w + (((size_t)o * 3 + ky) * 3 + kx) * cin;
                for (unsigned i = 0; i < cin; i++) s += (double)iv[i] * wv[i];
            }
            double g = got[((size_t)y * W + x) * cout + o], e = fabs(g - s);
            if (isnan(g)) { nan++; continue; }
            if (e > maxerr) maxerr = e;
            if (fabs(s) > maxref) maxref = fabs(s);
            if (e > (half ? 2e-2 : 1e-3) * (1 + fabs(s))) bad++;
        }
        const BOOL ok = !bad && !nan;
        if (!ok) fails++;
        NSMutableArray *wf = [NSMutableArray array];
        for (NSString *n in fns) if ([n containsString:@"Winograd"] || [n containsString:@"winograd"]) [wf addObject:n];
        printf("WINO %ux%u %u->%u %s%s%s %s maxerr %.3g maxref %.3g bad %zu nan %zu winograd_fns %lu [%s] fns %lu\n", W, H, cin, cout,
               half ? "f16" : "f32", fl & WH ? " w16" : "", fl & ACCH ? " acc16" : "", ok ? "PASS" : "FAIL", maxerr, maxref, bad, nan, (unsigned long)wf.count,
               [wf componentsJoinedByString:@","].UTF8String, (unsigned long)fns.count);
        for (NSString *n in fns) printf("FN %s\n", n.UTF8String);
        free(in); free(w); free(b); free(got); free(wh);
    }
}

/* MPSGraph convolution2D, NHWC float16, weights HWIO: the path apps such as mediaanalysisd's networks take */
// WINO_ENC=1: every call the compute encoder gets (selector, index, length, offset, first bytes): what MPS binds
static void hex(const void *p, size_t n, char *o) { const unsigned char *b = p; for (size_t i = 0; i < n; i++) sprintf(o + 3 * i, "%02x ", b[i]); }
static void hook_enc(Class c) {
    hook(c, @selector(setComputePipelineState:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, id ps) {
        id n = [ps respondsToSelector:@selector(nvgTraceName)] ? [ps performSelector:@selector(nvgTraceName)] : [ps label];
        printf("ENC pso %s tew %lu maxtpt %lu stml %lu\n", [[n description] UTF8String], (unsigned long)[ps threadExecutionWidth],
               (unsigned long)[ps maxTotalThreadsPerThreadgroup], (unsigned long)[ps staticThreadgroupMemoryLength]);
        ((void (*)(id, SEL, id))old)(self, @selector(setComputePipelineState:), ps); }); });
    hook(c, @selector(setBuffer:offset:atIndex:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, id<MTLBuffer> b, NSUInteger o, NSUInteger i) {
        if (getenv("WINO_SENT") && i == 2 && b && b.storageMode == MTLStorageModeShared) {   /* sentinel: NaN f16 in the output */
            uint16_t *q = (uint16_t *)((char *)b.contents + o); for (NSUInteger k = 0; k < (b.length - o) / 2; k++) q[k] = 0x7E00; }
        char h[3 * 32 + 1] = ""; if (b && b.storageMode != MTLStorageModePrivate && b.length >= o + 32) hex((char *)b.contents + o, 32, h);
        printf("ENC setBuffer %lu len %lu off %lu storage %lu [%s]\n", (unsigned long)i, (unsigned long)b.length, (unsigned long)o, (unsigned long)b.storageMode, h);
        ((void (*)(id, SEL, id, NSUInteger, NSUInteger))old)(self, @selector(setBuffer:offset:atIndex:), b, o, i); }); });
    hook(c, @selector(setBufferOffset:atIndex:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, NSUInteger o, NSUInteger i) {
        printf("ENC setBufferOffset %lu off %lu\n", (unsigned long)i, (unsigned long)o);
        ((void (*)(id, SEL, NSUInteger, NSUInteger))old)(self, @selector(setBufferOffset:atIndex:), o, i); }); });
    hook(c, @selector(setBytes:length:atIndex:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, const void *p, NSUInteger l, NSUInteger i) {
        char h[3 * 48 + 1] = ""; hex(p, l < 48 ? l : 48, h);
        printf("ENC setBytes %lu len %lu [%s]\n", (unsigned long)i, (unsigned long)l, h);
        if (getenv("WINO_DUMP")) { char fn[512]; snprintf(fn, sizeof fn, "%s/bytes%lu.bin", getenv("WINO_DUMP"), (unsigned long)i);
            FILE *f = fopen(fn, "wb"); if (f) { fwrite(p, 1, l, f); fclose(f); } }
        ((void (*)(id, SEL, const void *, NSUInteger, NSUInteger))old)(self, @selector(setBytes:length:atIndex:), p, l, i); }); });
    hook(c, @selector(setThreadgroupMemoryLength:atIndex:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, NSUInteger l, NSUInteger i) {
        printf("ENC tgmem %lu len %lu\n", (unsigned long)i, (unsigned long)l);
        ((void (*)(id, SEL, NSUInteger, NSUInteger))old)(self, @selector(setThreadgroupMemoryLength:atIndex:), l, i); }); });
    hook(c, @selector(setTexture:atIndex:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, id t, NSUInteger i) {
        printf("ENC setTexture %lu %s\n", (unsigned long)i, t ? "set" : "nil");
        ((void (*)(id, SEL, id, NSUInteger))old)(self, @selector(setTexture:atIndex:), t, i); }); });
    hook(c, @selector(useResource:usage:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, id r, MTLResourceUsage u) {
        printf("ENC useResource usage %lu\n", (unsigned long)u);
        ((void (*)(id, SEL, id, MTLResourceUsage))old)(self, @selector(useResource:usage:), r, u); }); });
    hook(c, @selector(useHeap:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, id hp) {
        printf("ENC useHeap\n"); ((void (*)(id, SEL, id))old)(self, @selector(useHeap:), hp); }); });
    hook(c, @selector(dispatchThreadgroups:threadsPerThreadgroup:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, MTLSize g, MTLSize t) {
        printf("ENC dispatchThreadgroups %lux%lux%lu tpt %lux%lux%lu\n", (unsigned long)g.width, (unsigned long)g.height, (unsigned long)g.depth,
               (unsigned long)t.width, (unsigned long)t.height, (unsigned long)t.depth);
        ((void (*)(id, SEL, MTLSize, MTLSize))old)(self, @selector(dispatchThreadgroups:threadsPerThreadgroup:), g, t); }); });
    hook(c, @selector(dispatchThreads:threadsPerThreadgroup:), ^IMP(IMP old) { return imp_implementationWithBlock(^(id self, MTLSize g, MTLSize t) {
        printf("ENC dispatchThreads %lux%lux%lu tpt %lux%lux%lu\n", (unsigned long)g.width, (unsigned long)g.height, (unsigned long)g.depth,
               (unsigned long)t.width, (unsigned long)t.height, (unsigned long)t.depth);
        ((void (*)(id, SEL, MTLSize, MTLSize))old)(self, @selector(dispatchThreads:threadsPerThreadgroup:), g, t); }); });
}
static void graph_case(id<MTLCommandQueue> q, unsigned W, unsigned H, unsigned cin, unsigned cout) {
    @autoreleasepool {
        [fns removeAllObjects];
        size_t ni = (size_t)W * H * cin, nw = (size_t)9 * cin * cout, no = (size_t)W * H * cout;
        __fp16 *in = malloc(2 * ni), *w = malloc(2 * nw), *got = malloc(2 * no);
        for (size_t i = 0; i < ni; i++) in[i] = (__fp16)rnd();
        for (size_t i = 0; i < nw; i++) w[i] = (__fp16)(rnd() / sqrtf(9.0f * cin));
        MPSGraph *g = [MPSGraph new];
        MPSGraphTensor *x = [g placeholderWithShape:@[@1, @(H), @(W), @(cin)] dataType:MPSDataTypeFloat16 name:@"x"];
        MPSGraphTensor *k = [g placeholderWithShape:@[@3, @3, @(cin), @(cout)] dataType:MPSDataTypeFloat16 name:@"k"];
        MPSGraphConvolution2DOpDescriptor *cd = [MPSGraphConvolution2DOpDescriptor descriptorWithStrideInX:1 strideInY:1
            dilationRateInX:1 dilationRateInY:1 groups:1 paddingStyle:MPSGraphPaddingStyleTF_SAME
            dataLayout:MPSGraphTensorNamedDataLayoutNHWC weightsLayout:MPSGraphTensorNamedDataLayoutHWIO];
        MPSGraphTensor *y = [g convolution2DWithSourceTensor:x weightsTensor:k descriptor:cd name:@"y"];
        MPSGraphDevice *gd = [MPSGraphDevice deviceWithMTLDevice:d];
        MPSGraphTensorData *xd = [[MPSGraphTensorData alloc] initWithDevice:gd data:[NSData dataWithBytesNoCopy:in length:2 * ni freeWhenDone:NO]
                                   shape:@[@1, @(H), @(W), @(cin)] dataType:MPSDataTypeFloat16];
        MPSGraphTensorData *kd = [[MPSGraphTensorData alloc] initWithDevice:gd data:[NSData dataWithBytesNoCopy:w length:2 * nw freeWhenDone:NO]
                                   shape:@[@3, @3, @(cin), @(cout)] dataType:MPSDataTypeFloat16];
        MPSGraphCompilationDescriptor *cdesc = [MPSGraphCompilationDescriptor new];
        if (getenv("WINO_OPT0")) cdesc.optimizationLevel = MPSGraphOptimizationLevel0;   /* no fusion: no function stitching */
        NSDictionary *feeds = @{x: [[MPSGraphShapedType alloc] initWithShape:xd.shape dataType:MPSDataTypeFloat16],
                                k: [[MPSGraphShapedType alloc] initWithShape:kd.shape dataType:MPSDataTypeFloat16]};
        MPSGraphExecutable *ex = [g compileWithDevice:gd feeds:feeds targetTensors:@[y] targetOperations:nil compilationDescriptor:cdesc];
        NSMutableArray *ins = [NSMutableArray array];
        for (MPSGraphTensor *t in ex.feedTensors) [ins addObject:t == x ? xd : kd];
        NSArray<MPSGraphTensorData *> *r = [ex runWithMTLCommandQueue:q inputsArray:ins resultsArray:nil executionDescriptor:nil];
        [[r[0] mpsndarray] readBytes:got strideBytes:nil];
        double maxerr = 0, maxref = 0; size_t bad = 0, nan = 0;
        for (unsigned yy = 0; yy < H; yy++) for (unsigned xx = 0; xx < W; xx++) for (unsigned o = 0; o < cout; o++) {
            double s = 0;
            for (int ky = 0; ky < 3; ky++) for (int kx = 0; kx < 3; kx++) {
                int sy = (int)yy + ky - 1, sx = (int)xx + kx - 1;
                if (sy < 0 || sx < 0 || sy >= (int)H || sx >= (int)W) continue;
                for (unsigned i = 0; i < cin; i++) s += (double)in[((size_t)sy * W + sx) * cin + i] * w[(((size_t)ky * 3 + kx) * cin + i) * cout + o];
            }
            double gv = got[((size_t)yy * W + xx) * cout + o], e = fabs(gv - s);
            if (isnan(gv)) { nan++; continue; }
            if (e > maxerr) maxerr = e;
            if (fabs(s) > maxref) maxref = fabs(s);
            if (e > 2e-2 * (1 + fabs(s))) bad++;
            if (getenv("WINO_ENC") && yy == 0 && xx < (getenv("WINO_VALALL") ? 4 : 2) && o < (getenv("WINO_VALALL") ? 32 : 4)) printf("VAL y0 x%u o%u got %g ref %g\n", xx, o, gv, s);
        }
        const BOOL ok = !bad && !nan;
        if (!ok) fails++;
        NSMutableArray *wf = [NSMutableArray array];
        for (NSString *n in fns) if ([n containsString:@"Winograd"] || [n containsString:@"winograd"]) [wf addObject:n];
        printf("WINO graph %ux%u %u->%u f16 %s maxerr %.3g maxref %.3g bad %zu nan %zu winograd_fns %lu [%s] fns %lu\n", W, H, cin, cout,
               ok ? "PASS" : "FAIL", maxerr, maxref, bad, nan, (unsigned long)wf.count, [wf componentsJoinedByString:@","].UTF8String,
               (unsigned long)fns.count);
        for (NSString *n in fns) printf("FN %s\n", n.UTF8String);
        free(in); free(w); free(got);
    }
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 2) { printf("usage: winograd BUNDLE\nWINOGRAD FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("WINOGRAD FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("WINOGRAD FAIL no NVGMTLDevice\n"); return 1; }
    fns = [NSMutableOrderedSet orderedSet];
    id<MTLLibrary> probe = [d newLibraryWithSource:@"kernel void z() {}" options:[MTLCompileOptions new] error:&e];
    if (probe) hook_library([probe class]);
    if (getenv("WINO_TRACE")) hook_stitch([(id)d class]);
    if (getenv("WINO_ENC")) { Class ce = NSClassFromString(@"NVGMTLComputeCommandEncoder"); if (ce) hook_enc(ce); else printf("ENC no encoder class\n"); }
    if (getenv("WINO_GRAPH_ONLY")) { graph_case(q0(), 16, 16, 16, 32); printf(fails ? "WINOGRAD FAIL\n" : "WINOGRAD PASS\n"); return fails != 0; }
    printf("device %s, library class %s, MPSSupportsMTLDevice %d\n", d.name.UTF8String, probe ? class_getName([probe class]) : "-",
           MPSSupportsMTLDevice(d));
    id<MTLCommandQueue> q = [d newCommandQueue];
    run_case(q, 16, 16, 16, 16, NO, 0);
    run_case(q, 16, 16, 32, 32, NO, 0);
    run_case(q, 16, 16, 16, 16, YES, 0);
    run_case(q, 16, 16, 32, 32, YES, 0);
    run_case(q, 64, 64, 128, 128, NO, 0);
    run_case(q, 64, 64, 128, 128, YES, 0);
    run_case(q, 128, 128, 256, 256, YES, 0);
    run_case(q, 64, 64, 128, 128, YES, WH);
    run_case(q, 64, 64, 128, 128, YES, WH | ACCH);
    run_case(q, 128, 128, 256, 256, YES, WH | ACCH);
    run_case(q, 64, 64, 32, 32, NO, WH);
    graph_case(q, 16, 16, 16, 32);
    graph_case(q, 64, 64, 128, 128);
    graph_case(q, 128, 128, 256, 256);
    printf(fails ? "WINOGRAD FAIL\n" : "WINOGRAD PASS\n");
    return fails != 0;
}}
