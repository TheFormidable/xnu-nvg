/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe behind Metal 4's machine learning encoder (docs/METAL4.md), macOS 26: its network is an MPSGraph package,
 * so whether MPSGraph runs a small graph on NVGMetal's device, whether it records into the caller's command buffer
 * without committing it (a Metal 4 command buffer is committed later, by the app), and whether the graph written as a
 * package loads back with its inputs and outputs named. Usage:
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
        MPSGraphExecutable *p = [[MPSGraphExecutable alloc] initWithMPSGraphPackageAtURL:u compilationDescriptor:nil];
        /* the names are SPI: a loaded package has no feedTensors */
        NSArray *names[2] = { nil, nil };
        NSString *const asks[2] = { @"inputNamesForFunction:", @"outputNamesForFunction:" };
        for (int i = 0; i < 2 && p; i++) {
            SEL sel = NSSelectorFromString(asks[i]);
            if ([p respondsToSelector:sel]) names[i] = ((id (*)(id, SEL, id))[p methodForSelector:sel])(p, sel, @"main");
        }
        printf("mpsg package: inputs %s, outputs %s\n", [names[0] componentsJoinedByString:@","].UTF8String,
               [names[1] componentsJoinedByString:@","].UTF8String);
        check("package-run", p && names[0].count == 1 && names[1].count == 1 && run(p, dev, q, in, want, "package"));
        [[NSFileManager defaultManager] removeItemAtURL:u error:NULL];
        printf("NVGMETAL_MPSG %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
    }
    return passed == total ? 0 : 1;
}
