/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_args BUNDLE METALLIB [SERVICE] [--tier2]: NVGMetal's package "argumentos" probe on the GPU, through public
 * Metal only (like nvgmetal_compute). Loads NVGMetal.bundle by path and makes NVGMTLDevice on SERVICE (default
 * NVGAccelerator); with BUNDLE "-" it runs on MTLCreateSystemDefaultDevice() instead (the reference: Apple's driver).
 * Kernels: nvgmetal_args.metal. Every result is checked on the CPU:
 *   encoder     MTLArgumentEncoder from descriptors and from the function (same layout), a pointer and a uint4
 *   argbuf      the encoded buffer read by probe_argbuf_data (gpuAddress through the argument buffer, useResource)
 *   texture     texture + sampler encoded in an argument buffer (needs the textures package; reported apart)
 *   tier2       the app writes gpuResourceID and gpuAddress itself (Metal 3 bindless): run when the device answers
 *               Tier 2, or with --tier2 (the proof needed before NVGMetal announces Tier 2)
 *   indirect    dispatchThreadgroupsWithIndirectBuffer: threads_per_grid and threadgroups_per_grid from the GPU's count
 *   nocopy      newBufferWithBytesNoCopy over page-aligned memory: the GPU writes the app's pages; the deallocator
 *               runs after the buffer is released
 *   reflection  newComputePipelineStateWithFunction:options:BindingInfo: the argument buffer's binding
 * Last line: NVGMETAL_ARGS PASS n/n, or FAIL. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdlib.h>
#include <unistd.h>

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}

static int run(id<MTLCommandBuffer> cb, NSString *name)
{
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit];
    [cb waitUntilCompleted];
    printf("%-10s status %ld %.3f ms%s%s\n", name.UTF8String, (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error: " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    int ok = cb.status == MTLCommandBufferStatusCompleted;
    check(ok, [NSString stringWithFormat:@"%@: command buffer status %ld", name, (long)cb.status]);
    return ok;
}

static unsigned count_bad(const uint32_t *v, uint32_t n, uint32_t (^want)(uint32_t), NSString *name)
{
    unsigned bad = 0;
    for (uint32_t i = 0; i < n; i++)
        if (v[i] != want(i)) { if (bad < 4) printf("  %s[%u] = 0x%08x, want 0x%08x\n", name.UTF8String, i, v[i], want(i)); bad++; }
    printf("%-10s %u/%u\n", name.UTF8String, n - bad, n);
    check(!bad, [NSString stringWithFormat:@"%@: %u of %u wrong", name, bad, n]);
    return bad;
}

static id<MTLComputePipelineState> pipe_named(id<MTLDevice> d, id<MTLLibrary> lib, NSString *n)
{
    NSError *err = nil;
    id<MTLFunction> f = [lib newFunctionWithName:n];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&err] : nil;
    printf("pipeline %-18s %s\n", n.UTF8String, p ? "ok" : f ? err.localizedDescription.UTF8String : "no function");
    check(p != nil, [NSString stringWithFormat:@"pipeline %@", n]);
    return p;
}

static int dealloc_ran;

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle|- probe.metallib [service] [--tier2]\n", argv[0]); return 2; }
        int force_tier2 = 0;
        const char *svc_name = "NVGAccelerator";
        for (int i = 3; i < argc; i++) {
            if (!strcmp(argv[i], "--tier2")) force_tier2 = 1; else svc_name = argv[i];
        }
        NSError *err = nil;
        id<MTLDevice> d = nil;
        if (!strcmp(argv[1], "-")) d = MTLCreateSystemDefaultDevice();
        else {
            NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
            if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_ARGS FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
            if (!svc) { printf("NVGMETAL_ARGS FAIL no %s service\n", svc_name); return 1; }
            d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        }
        if (!d) { printf("NVGMETAL_ARGS FAIL no device (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s, argument buffers tier %ld\n", d.name.UTF8String, (long)d.argumentBuffersSupport);
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_ARGS FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        const uint32_t N = 4096;

        /* ---- encoder: from descriptors and from the function ---- */
        MTLArgumentDescriptor *a0 = [MTLArgumentDescriptor argumentDescriptor], *a1 = [MTLArgumentDescriptor argumentDescriptor];
        a0.dataType = MTLDataTypePointer; a0.index = 0; a0.access = MTLBindingAccessReadWrite;
        a1.dataType = MTLDataTypeUInt4; a1.index = 1;
        id<MTLArgumentEncoder> ed = [d newArgumentEncoderWithArguments:@[ a0, a1 ]];
        id<MTLFunction> fdata = [lib newFunctionWithName:@"probe_argbuf_data"];
        id<MTLArgumentEncoder> ef = [fdata newArgumentEncoderWithBufferIndex:0];
        printf("encoder    descriptors %s length %lu align %lu; function %s length %lu align %lu\n", ed ? "ok" : "nil",
               (unsigned long)ed.encodedLength, (unsigned long)ed.alignment, ef ? "ok" : "nil", (unsigned long)ef.encodedLength,
               (unsigned long)ef.alignment);
        check(ed && ed.encodedLength == 32, @"encoder from descriptors: length 32 (pointer at 0, uint4 at 16)");
        check(ef && ef.encodedLength == 32, @"encoder from the function: length 32");

        /* ---- argbuf: both encoders, one dispatch each ---- */
        id<MTLComputePipelineState> pdata = pipe_named(d, lib, @"probe_argbuf_data");
        for (int k = 0; k < 2 && pdata; k++) {
            id<MTLArgumentEncoder> e = k ? ef : ed;
            if (!e) continue;
            NSString *nm = k ? @"argbuf-fn" : @"argbuf";
            id<MTLBuffer> ab = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
            id<MTLBuffer> out = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
            memset(out.contents, 0xee, N * 4);
            [e setArgumentBuffer:ab offset:64];
            [e setBuffer:out offset:0 atIndex:0];
            uint32_t kv[4] = { 5u + k, 0, 0, 1000u };
            void *cd = [e constantDataAtIndex:1];
            check(cd != NULL, [NSString stringWithFormat:@"%@: constantDataAtIndex:1", nm]);
            if (!cd) continue;
            memcpy(cd, kv, sizeof kv);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
            [c setComputePipelineState:pdata];
            [c setBuffer:ab offset:64 atIndex:0];
            [c useResource:out usage:MTLResourceUsageWrite];
            [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
            [c endEncoding];
            if (run(cb, nm)) count_bad(out.contents, N, ^uint32_t(uint32_t i) { return i * (5u + (uint32_t)k) + 1000u; }, nm);
        }

        /* ---- texture + sampler in an argument buffer ---- */
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:4 height:4 mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> tex = [d newTextureWithDescriptor:td];
        MTLSamplerDescriptor *sd = [MTLSamplerDescriptor new];
        sd.supportArgumentBuffers = YES;
        id<MTLSamplerState> smp = [d newSamplerStateWithDescriptor:sd];
        const uint32_t texel = 0xff804020u;   /* RGBA8 (0x20, 0x40, 0x80, 0xff) */
        printf("texture    %s, sampler %s\n", tex ? "ok" : "nil (textures package)", smp ? "ok" : "nil (textures package)");
        check(tex && smp, @"texture and sampler for the argument buffer tests");
        if (tex) {
            uint32_t px[16];
            for (int i = 0; i < 16; i++) px[i] = texel;
            [tex replaceRegion:MTLRegionMake2D(0, 0, 4, 4) mipmapLevel:0 withBytes:px bytesPerRow:16];
        }
        id<MTLFunction> ftex = [lib newFunctionWithName:@"probe_argbuf_tex"];
        id<MTLArgumentEncoder> et = [ftex newArgumentEncoderWithBufferIndex:0];
        id<MTLComputePipelineState> ptex = pipe_named(d, lib, @"probe_argbuf_tex");
        check(et != nil, @"encoder of probe_argbuf_tex");
        if (tex && smp && et && ptex) {
            id<MTLBuffer> ab = [d newBufferWithLength:et.encodedLength options:MTLResourceStorageModeShared];
            id<MTLBuffer> out = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
            [et setArgumentBuffer:ab offset:0];
            [et setTexture:tex atIndex:0];
            [et setSamplerState:smp atIndex:1];
            [et setBuffer:out offset:0 atIndex:2];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
            [c setComputePipelineState:ptex];
            [c setBuffer:ab offset:0 atIndex:0];
            [c useResource:tex usage:MTLResourceUsageRead];
            [c useResource:out usage:MTLResourceUsageWrite];
            [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
            [c endEncoding];
            if (run(cb, @"texture")) count_bad(out.contents, N, ^uint32_t(uint32_t i) { (void)i; return texel; }, @"texture");
        }

        /* ---- tier 2: the app writes the handles ---- */
        if (d.argumentBuffersSupport >= MTLArgumentBuffersTier2 || force_tier2) {
            id<MTLComputePipelineState> pb = pipe_named(d, lib, @"probe_bindless");
            if (pb && tex) {
                struct { MTLResourceID tex; uint64_t out; uint32_t mul, pad; } s;
                id<MTLBuffer> out = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
                s.tex = tex.gpuResourceID; s.out = out.gpuAddress; s.mul = 3; s.pad = 0;
                id<MTLBuffer> sb = [d newBufferWithBytes:&s length:sizeof s options:MTLResourceStorageModeShared];
                id<MTLCommandBuffer> cb = [q commandBuffer];
                id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
                [c setComputePipelineState:pb];
                [c setBuffer:sb offset:0 atIndex:0];
                [c useResource:tex usage:MTLResourceUsageRead];
                [c useResource:out usage:MTLResourceUsageWrite];
                [c dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                [c endEncoding];
                if (run(cb, @"tier2")) count_bad(out.contents, N, ^uint32_t(uint32_t i) { return texel + i * 3u; }, @"tier2");
            }
        } else printf("tier2      skipped: the device answers tier %ld (pass --tier2 to run it)\n", (long)d.argumentBuffersSupport);

        /* ---- indirect dispatch ---- */
        id<MTLComputePipelineState> pi = pipe_named(d, lib, @"probe_indirect");
        if (pi) {
            id<MTLBuffer> ind = [d newBufferWithLength:64 options:MTLResourceStorageModeShared];
            uint32_t g[3] = { 3, 2, 1 };
            memcpy((uint8_t *)ind.contents + 16, g, sizeof g);
            const uint32_t n = 12 * 4;
            id<MTLBuffer> out = [d newBufferWithLength:n * 8 options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
            [c setComputePipelineState:pi];
            [c setBuffer:out offset:0 atIndex:0];
            [c dispatchThreadgroupsWithIndirectBuffer:ind indirectBufferOffset:16 threadsPerThreadgroup:MTLSizeMake(4, 2, 1)];
            [c endEncoding];
            if (run(cb, @"indirect"))
                count_bad(out.contents, 2 * n, ^uint32_t(uint32_t i) { return (i & 1) ? (3u | 2u << 16) : (12u | 4u << 16); }, @"indirect");
        }

        /* ---- no-copy ---- */
        id<MTLComputePipelineState> pn = pipe_named(d, lib, @"probe_nocopy");
        size_t page = (size_t)getpagesize(), len = 4 * page;
        void *mem = NULL;
        if (posix_memalign(&mem, page, len)) mem = NULL;
        int nocopy_made = 0;
        if (pn && mem) {
            memset(mem, 0x11, len);
            @autoreleasepool {
                id<MTLBuffer> nb = [d newBufferWithBytesNoCopy:mem length:len options:MTLResourceStorageModeShared
                                                   deallocator:^(void *p, NSUInteger l) { (void)l; dealloc_ran++; free(p); }];
                printf("nocopy     buffer %s, contents %s\n", nb ? "ok" : "nil", nb && nb.contents == mem ? "the app's pages" : "other");
                check(nb && nb.contents == mem, @"newBufferWithBytesNoCopy");
                nocopy_made = nb != nil;
                if (nb) {
                    id<MTLCommandBuffer> cb = [q commandBuffer];
                    id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
                    [c setComputePipelineState:pn];
                    [c setBuffer:nb offset:page atIndex:0];
                    [c dispatchThreads:MTLSizeMake(page / 4, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
                    [c endEncoding];
                    if (run(cb, @"nocopy")) {
                        count_bad((const uint32_t *)((uint8_t *)mem + page), (uint32_t)(page / 4), ^uint32_t(uint32_t i) { return i * 3u + 7u; }, @"nocopy");
                        count_bad(mem, (uint32_t)(page / 4), ^uint32_t(uint32_t i) { (void)i; return 0x11111111u; }, @"untouched");
                    }
                } else free(mem);
            }
            /* the deallocator runs once the GPU is done; the device runs it at its next completion or collection */
            for (int i = 0; i < 100 && nocopy_made && !dealloc_ran; i++) {
                id<MTLCommandBuffer> cb = [q commandBuffer];
                [cb commit]; [cb waitUntilCompleted];
                usleep(10000);
            }
            /* nil: Metal never took the pages (the probe freed them) and never runs the deallocator */
            printf("nocopy     deallocator ran %d time(s)%s\n", dealloc_ran, nocopy_made ? "" : " (no buffer was made: 0 expected)");
            check(dealloc_ran == (nocopy_made ? 1 : 0), @"no-copy deallocator: once after release, never without a buffer");
        } else if (mem) free(mem);

        /* ---- reflection ---- */
        if (fdata) {
            MTLAutoreleasedComputePipelineReflection refl = nil;
            id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:fdata options:MTLPipelineOptionBindingInfo
                                                                         reflection:&refl error:&err];
            id<MTLBinding> b0 = nil;
            for (id<MTLBinding> b in refl.bindings) if (b.type == MTLBindingTypeBuffer && b.index == 0) b0 = b;
            printf("reflection %s, %lu bindings, buffer 0 %s\n", p ? "ok" : "nil", (unsigned long)refl.bindings.count,
                   b0 ? b0.name.UTF8String : "absent");
            check(b0 != nil && [b0.name isEqualToString:@"a"], @"reflection: [[buffer(0)]] named a");
            if (b0 && [b0 conformsToProtocol:@protocol(MTLBufferBinding)]) {
                id<MTLArgumentEncoder> eb = [d newArgumentEncoderWithBufferBinding:(id<MTLBufferBinding>)b0];
                check(eb && eb.encodedLength == 32, @"newArgumentEncoderWithBufferBinding: length 32");
            }
        }

        printf("NVGMETAL_ARGS %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
