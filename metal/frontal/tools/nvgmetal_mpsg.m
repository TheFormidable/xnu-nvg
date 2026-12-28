/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe behind Metal 4's machine learning encoder (docs/METAL4.md), macOS 26: its network is an MPSGraph package,
 * so whether MPSGraph runs a small graph on NVGMetal's device, whether it records into the caller's command buffer
 * without committing it (a Metal 4 command buffer is committed later, by the app), whether the graph written as a
 * package loads back and runs, and the whole Metal 4 path over it: library of a .mtlpackage, pipeline with its
 * bindings, argument table with tensors, machine learning encoder. Usage:
 *   nvgmetal_mpsg [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdlib.h>

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

enum { IN = 64, OUT = 32 };

/* encodes the executable into a command buffer of q, commits it and compares with relu(x W) */
static BOOL run(MPSGraphExecutable *x, id<MTLDevice> dev, id<MTLCommandQueue> q, const float *in, const float *want, const char *what)
{
    id<MTLBuffer> a = [dev newBufferWithBytes:in length:IN * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> b = [dev newBufferWithLength:OUT * 4 options:MTLResourceStorageModeShared];
    MPSGraphTensorData *ta = [[MPSGraphTensorData alloc] initWithMTLBuffer:a shape:@[ @1, @(IN) ] dataType:MPSDataTypeFloat32];
    MPSGraphTensorData *tb = [[MPSGraphTensorData alloc] initWithMTLBuffer:b shape:@[ @1, @(OUT) ] dataType:MPSDataTypeFloat32];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    MPSCommandBuffer *mcb = [MPSCommandBuffer commandBufferWithCommandBuffer:cb];
    [x encodeToCommandBuffer:mcb inputsArray:@[ ta ] resultsArray:@[ tb ] executionDescriptor:nil];
    const BOOL kept = mcb.commandBuffer == cb && cb.status == MTLCommandBufferStatusNotEnqueued;
    printf("mpsg %s: the command buffer is %s after encoding\n", what, kept ? "the caller's, not committed" : "COMMITTED by MPSGraph");
    [mcb commit];
    [mcb waitUntilCompleted];
    if (mcb.error) { printf("mpsg %s: %s\n", what, mcb.error.localizedDescription.UTF8String); return NO; }
    const float *got = b.contents;
    double worst = 0;
    for (int i = 0; i < OUT; i++) worst = fmax(worst, fabs(got[i] - want[i]));
    printf("mpsg %s: largest error %g\n", what, worst);
    return kept && worst < 1e-3;
}

static id<MTLTensor> vector(id<MTLBuffer> b, NSInteger n)
{
    MTLTensorDescriptor *d = [MTLTensorDescriptor new];
    const NSInteger dims[2] = { n, 1 }, strides[2] = { 1, n };
    d.dimensions = [[MTLTensorExtents alloc] initWithRank:2 values:dims];
    d.strides = [[MTLTensorExtents alloc] initWithRank:2 values:strides];
    d.dataType = MTLTensorDataTypeFloat32;
    d.usage = MTLTensorUsageMachineLearning;
    d.storageMode = MTLStorageModeShared;
    return [b newTensorWithDescriptor:d offset:0 error:NULL];
}

static BOOL metal4(id<MTLDevice> dev, NSURL *package, const float *in, const float *want)
{
    NSError *e = nil;
    id<MTL4CommandQueue> q = [dev newMTL4CommandQueue];
    id<MTL4CommandBuffer> cb = [dev newCommandBuffer];
    id<MTL4CommandAllocator> alloc = [dev newCommandAllocator];
    id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
    id<MTLLibrary> lib = [dev newLibraryWithURL:package error:&e];
    MTL4LibraryFunctionDescriptor *f = [MTL4LibraryFunctionDescriptor new];
    f.library = lib;
    f.name = @"main";
    MTL4MachineLearningPipelineDescriptor *pd = [MTL4MachineLearningPipelineDescriptor new];
    pd.machineLearningFunctionDescriptor = f;
    id<MTL4MachineLearningPipelineState> ps = lib ? [comp newMachineLearningPipelineStateWithDescriptor:pd error:&e] : nil;
    if (!ps) { printf("mpsg metal4: %s\n", e.localizedDescription.UTF8String); return NO; }
    for (id<MTLBinding> b in ps.reflection.bindings)
        printf("mpsg metal4: binding %lu %s\n", (unsigned long)b.index, b.name.UTF8String);
    id<MTLBuffer> a = [dev newBufferWithBytes:in length:IN * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> o = [dev newBufferWithLength:OUT * 4 options:MTLResourceStorageModeShared];
    id<MTLTensor> ta = vector(a, IN), to = vector(o, OUT);
    MTL4ArgumentTableDescriptor *td = [MTL4ArgumentTableDescriptor new];
    td.maxBufferBindCount = 2;
    id<MTL4ArgumentTable> table = [dev newArgumentTableWithDescriptor:td error:&e];
    [table setResource:ta.gpuResourceID atBufferIndex:0];
    [table setResource:to.gpuResourceID atBufferIndex:1];
    MTLHeapDescriptor *hd = [MTLHeapDescriptor new];
    hd.type = MTLHeapTypePlacement;
    hd.storageMode = MTLStorageModePrivate;
    hd.size = ps.intermediatesHeapSize;
    id<MTLHeap> heap = [dev newHeapWithDescriptor:hd];
    [cb beginCommandBufferWithAllocator:alloc];
    id<MTL4MachineLearningCommandEncoder> ml = [cb machineLearningCommandEncoder];
    [ml setPipelineState:ps];
    [ml setArgumentTable:table];
    [ml dispatchNetworkWithIntermediatesHeap:heap];
    [ml endEncoding];
    [cb endCommandBuffer];
    __block BOOL clean = YES;
    dispatch_semaphore_t fed = dispatch_semaphore_create(0);
    MTL4CommitOptions *opts = [MTL4CommitOptions new];
    [opts addFeedbackHandler:^(id<MTL4CommitFeedback> fb) {
        if (fb.error) { clean = NO; printf("mpsg metal4: %s\n", fb.error.localizedDescription.UTF8String); }
        dispatch_semaphore_signal(fed);
    }];
    [q commit:(id<MTL4CommandBuffer>[]){ cb } count:1 options:opts];
    if (dispatch_semaphore_wait(fed, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC)) || !clean) return NO;
    const float *got = o.contents;
    double worst = 0;
    for (int i = 0; i < OUT; i++) worst = fmax(worst, fabs(got[i] - want[i]));
    printf("mpsg metal4: largest error %g\n", worst);
    return worst < 1e-3;
}

int main(int argc, char **argv)
{
    setenv("NVG_METAL4", "1", 1);
    @autoreleasepool {
        id<MTLDevice> dev = nil;
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_MPSG FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_MPSG FAIL: no device\n"); return 1; }
        printf("mpsg probe: %s\n", argc > 1 ? argv[1] : "installed device");
        printf("mpsg: MPSSupportsMTLDevice %d\n", (int)MPSSupportsMTLDevice(dev));
        id<MTLCommandQueue> q = [dev newCommandQueue];

        float in[IN], w[IN * OUT], want[OUT];
        for (int i = 0; i < IN; i++) in[i] = (i % 5) - 2;
        for (int i = 0; i < IN * OUT; i++) w[i] = ((i % 7) - 3) * 0.25f;
        for (int o = 0; o < OUT; o++) {
            float s = 0;
            for (int i = 0; i < IN; i++) s += in[i] * w[i * OUT + o];
            want[o] = s > 0 ? s : 0;
        }
        MPSGraph *g = [MPSGraph new];
        MPSGraphTensor *x = [g placeholderWithShape:@[ @1, @(IN) ] dataType:MPSDataTypeFloat32 name:@"x"];
        MPSGraphTensor *k = [g constantWithData:[NSData dataWithBytes:w length:sizeof w] shape:@[ @(IN), @(OUT) ] dataType:MPSDataTypeFloat32];
        MPSGraphTensor *y = [g reLUWithTensor:[g matrixMultiplicationWithPrimaryTensor:x secondaryTensor:k name:nil] name:@"y"];
        MPSGraphShapedType *type = [[MPSGraphShapedType alloc] initWithShape:@[ @1, @(IN) ] dataType:MPSDataTypeFloat32];
        MPSGraphExecutable *e = [g compileWithDevice:[MPSGraphDevice deviceWithMTLDevice:dev] feeds:@{ x: type }
                                       targetTensors:@[ y ] targetOperations:nil compilationDescriptor:nil];
        check("graph-run", e && run(e, dev, q, in, want, "graph"));

        NSURL *u = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:
                                           [NSString stringWithFormat:@"nvg-mpsg-%d.mpsgraphpackage", getpid()]]];
        [e serializeToMPSGraphPackageAtURL:u descriptor:nil];
        /* a descriptor, not nil: without one MPSGraph crashes preparing a matrix multiplication of a loaded package */
        MPSGraphExecutable *p = [[MPSGraphExecutable alloc] initWithMPSGraphPackageAtURL:u
                                                                  compilationDescriptor:[MPSGraphCompilationDescriptor new]];
        /* a loaded package has no feedTensors, and one MPSGraph wrote has no names: the shapes (SPI) are what counts */
        NSUInteger counts[2] = { 0, 0 };
        if (p && [p respondsToSelector:NSSelectorFromString(@"getInputShapes")]) {
            counts[0] = [[(id)p valueForKey:@"getInputShapes"] count];
            counts[1] = [[(id)p valueForKey:@"getOutputShapes"] count];
        }
        printf("mpsg package: %lu inputs, %lu outputs\n", (unsigned long)counts[0], (unsigned long)counts[1]);
        check("package-run", p && counts[0] == 1 && counts[1] == 1 && run(p, dev, q, in, want, "package"));

        /* the same network as a .mtlpackage, through Metal 4 */
        NSURL *mtl = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:
                                             [NSString stringWithFormat:@"nvg-mpsg-%d.mtlpackage", getpid()]]];
        [[NSFileManager defaultManager] createDirectoryAtURL:mtl withIntermediateDirectories:YES attributes:nil error:NULL];
        [[NSFileManager defaultManager] copyItemAtURL:u toURL:[mtl URLByAppendingPathComponent:@"library.mpsgraphpackage"] error:NULL];
        [@"{\"mtlpackage\":{\"pkgtype\":\"MLLibrary\",\"content\":{\"mpspkgname\":\"library.mpsgraphpackage\"}}}"
            writeToURL:[mtl URLByAppendingPathComponent:@"manifest.json"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        check("ml-encoder", metal4(dev, mtl, in, want));
        [[NSFileManager defaultManager] removeItemAtURL:u error:NULL];
        [[NSFileManager defaultManager] removeItemAtURL:mtl error:NULL];
        printf("NVGMETAL_MPSG %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
