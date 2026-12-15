#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// airpipes BUNDLE SRC.metal [REFUSED,...]: every kernel of a Metal source through NVGMetal (Apple's front end -> AIR -> air2nvvm
// -> NVIDIA's compiler) as a compute pipeline, and every fragment function with a full-screen vertex (no stage-in reads) as a
// render pipeline. Names in REFUSED (comma list) must be refused (functions that only Apple GPUs have). One line per function,
// then "AIRPIPES PASS|FAIL ok/n". Nothing is drawn or dispatched: the pipeline is the translation and the driver's compile.
int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 3) { printf("usage: airpipes BUNDLE SRC.metal [REFUSED]\nAIRPIPES FAIL usage\n"); return 2; }
    NSBundle *b = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![b loadAndReturnError:&e]) { printf("AIRPIPES FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("AIRPIPES FAIL no NVGMTLDevice\n"); return 1; }
    NSString *src = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:&e];
    if (!src) { printf("AIRPIPES FAIL source: %s\n", e.localizedDescription.UTF8String); return 1; }
    NSSet *refused = argc > 3 ? [NSSet setWithArray:[@(argv[3]) componentsSeparatedByString:@","]] : [NSSet set];
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e];
    if (!lib) { printf("AIRPIPES FAIL library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLLibrary> vl = [d newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
                         "vertex float4 airpipes_vs(uint v [[vertex_id]]) { return float4(float2((v << 1) & 2, v & 2) * 2.0 - 1.0, 0.5, 1); }"
                                         options:nil error:&e];
    id<MTLFunction> vs = [vl newFunctionWithName:@"airpipes_vs"];
    if (!vs) printf("airpipes: the full-screen vertex function did not build: %s\n", e.localizedDescription.UTF8String ?: "?");
    int n = 0, ok = 0;
    for (NSString *name in [lib.functionNames sortedArrayUsingSelector:@selector(compare:)]) {
        id<MTLFunction> f = [lib newFunctionWithName:name];
        if (f.functionType != MTLFunctionTypeKernel && f.functionType != MTLFunctionTypeFragment) continue;   /* visible/vertex: used by others */
        NSError *pe = nil; id p = nil;
        if (f.functionType == MTLFunctionTypeKernel) p = [d newComputePipelineStateWithFunction:f error:&pe];
        else {
            MTLRenderPipelineDescriptor *rd = [MTLRenderPipelineDescriptor new];
            rd.vertexFunction = vs; rd.fragmentFunction = f;
            rd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
            rd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8; rd.stencilAttachmentPixelFormat = MTLPixelFormatDepth32Float_Stencil8;
            rd.rasterSampleCount = 1;
            p = [d newRenderPipelineStateWithDescriptor:rd error:&pe];
        }
        const BOOL want_refused = [refused containsObject:name];
        const BOOL good = want_refused ? p == nil : p != nil;
        n++; ok += good;
        printf("%-16s %-8s %s%s%s\n", name.UTF8String, f.functionType == MTLFunctionTypeKernel ? "kernel" : "fragment",
               p ? "ok" : "refused", want_refused ? " (expected refused)" : "",
               p ? "" : [[@": " stringByAppendingString:pe.localizedDescription ?: @"?"] substringToIndex:MIN(240u, (pe.localizedDescription.length ?: 1) + 2)].UTF8String);
    }
    printf("AIRPIPES %s %d/%d\n", n && ok == n ? "PASS" : "FAIL", ok, n);
    return ok == n ? 0 : 1;
}}
