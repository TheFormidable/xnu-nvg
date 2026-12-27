/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_msl BUNDLE VERT.metal FRAG.metal COLOR DEPTH STENCIL SAMPLES [SERVICE]: one render pipeline from MSL source
 * (newLibraryWithSource, as Dawn/ANGLE give it) on NVGMetal.bundle loaded by path (nothing installed); entry points
 * dawn_entry_point or the first vertex/fragment function; COLOR/DEPTH/STENCIL are MTLPixelFormat numbers (0 none).
 * Created only, never drawn: for pipelines a browser saw refused (research/webgl/msl, K1 0646). With
 * NVG_S3_DUMP_REFUSED=<dir> NVGMetal leaves the refused blobs, keys and twin there.
 * Last line: NVGMETAL_MSL PASS or FAIL. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdio.h>
#include <stdlib.h>

static id<MTLFunction> pick(id<MTLLibrary> lib, MTLFunctionType t) {
    id<MTLFunction> f = [lib newFunctionWithName:@"dawn_entry_point"];
    if (f && f.functionType == t) return f;
    for (NSString *n in lib.functionNames) { f = [lib newFunctionWithName:n]; if (f.functionType == t) return f; }
    return nil;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 8) { fprintf(stderr, "usage: %s NVGMetal.bundle vert.metal frag.metal color depth stencil samples [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 8 ? argv[8] : "NVGAccelerator";
        NSError *err = nil;
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_MSL FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_MSL FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_MSL FAIL NVGMTLDevice refused\n"); return 1; }
        id<MTLFunction> fn[2];
        for (int i = 0; i < 2; i++) {
            NSString *src = [NSString stringWithContentsOfFile:@(argv[2 + i]) encoding:NSUTF8StringEncoding error:&err];
            if (!src) { printf("NVGMETAL_MSL FAIL read %s\n", argv[2 + i]); return 1; }
            id<MTLLibrary> lib = [d newLibraryWithSource:src options:[MTLCompileOptions new] error:&err];
            if (!lib) { printf("NVGMETAL_MSL FAIL library %s: %s\n", argv[2 + i], err.localizedDescription.UTF8String); return 1; }
            fn[i] = pick(lib, i ? MTLFunctionTypeFragment : MTLFunctionTypeVertex);
            // NVGMSL_FC="name=0|1,..": bool function constants by name, set as ANGLE does (newFunctionWithName:constantValues:);
            // a name the function does not declare is ignored, as in Apple's Metal
            const char *fc = getenv("NVGMSL_FC");
            if (fn[i] && fc && *fc) {
                MTLFunctionConstantValues *cv = [MTLFunctionConstantValues new];
                for (NSString *kv in [@(fc) componentsSeparatedByString:@","]) {
                    NSArray<NSString *> *a = [kv componentsSeparatedByString:@"="];
                    if (a.count != 2) continue;
                    bool b = a[1].intValue != 0;
                    [cv setConstantValue:&b type:MTLDataTypeBool withName:a[0]];
                }
                NSString *name = fn[i].name;
                fn[i] = [lib newFunctionWithName:name constantValues:cv error:&err];
                if (!fn[i]) { printf("NVGMETAL_MSL FAIL function %s with constants: %s\n", name.UTF8String, err.localizedDescription.UTF8String); return 1; }
            }
            if (!fn[i]) { printf("NVGMETAL_MSL FAIL no %s function in %s\n", i ? "fragment" : "vertex", argv[2 + i]); return 1; }
        }
        MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = fn[0]; pd.fragmentFunction = fn[1];
        pd.colorAttachments[0].pixelFormat = (MTLPixelFormat)atoi(argv[4]);
        pd.depthAttachmentPixelFormat = (MTLPixelFormat)atoi(argv[5]);
        pd.stencilAttachmentPixelFormat = (MTLPixelFormat)atoi(argv[6]);
        pd.rasterSampleCount = (NSUInteger)atoi(argv[7]);
        double t0 = CFAbsoluteTimeGetCurrent();
        id<MTLRenderPipelineState> p = [d newRenderPipelineStateWithDescriptor:pd error:&err];
        printf("pipeline %s %s color %s depth %s stencil %s samples %s: %s (%.1f ms)\n", argv[2], argv[3], argv[4], argv[5], argv[6], argv[7],
               p ? "ok" : err.localizedDescription.UTF8String, (CFAbsoluteTimeGetCurrent() - t0) * 1e3);
        printf("NVGMETAL_MSL %s\n", p ? "PASS" : "FAIL");
        return p ? 0 : 1;
    }
}
