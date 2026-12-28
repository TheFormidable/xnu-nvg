// SPDX-License-Identifier: GPL-3.0-only
// What failed on macOS 26.7.5, against a built (or the installed) bundle, nothing installed:
//   mips: the texture SkyLight/CoreAnimation ask for on a buffer that holds only level 0, with a mipmapped descriptor
//         (-newTiledTextureWithDescriptor:offset:bytesPerRow:; BGRA8, 144x144, 8 levels, ShaderRead)
//   names: a kernel whose name passes 255 characters (CoreImage's stitched kernels)
//   sync: -addSynchronizationNotification: / -executeSynchronizationNotifications: (MetalFX)
//   clang -fobjc-arc nvgmetal_tahoe.m -framework Foundation -framework Metal -framework IOKit -o tahoe
//   ./tahoe NVGMetal.bundle
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

@interface NSObject (NvgTiled)
- (void)addSynchronizationNotification:(BOOL (^)(id<MTLCommandBuffer>, const void *))block;
- (void)executeSynchronizationNotifications:(int)type;
- (instancetype)initWithAcceleratorPort:(io_service_t)port;
- (id<MTLTexture>)newTiledTextureWithDescriptor:(MTLTextureDescriptor *)d offset:(NSUInteger)offset bytesPerRow:(NSUInteger)row;
@end

/* channels of 8 bits, or of half float when half: level 0 is a 2x2 checker around mean[c], so every level below is mean */
static const struct { MTLPixelFormat f; const char *name; unsigned ch; int half; } kFormats[] = {
    { MTLPixelFormatBGRA8Unorm, "BGRA8", 4, 0 },      { MTLPixelFormatRGBA8Unorm, "RGBA8", 4, 0 },
    { MTLPixelFormatA8Unorm, "A8", 1, 0 },            { MTLPixelFormatR8Unorm, "R8", 1, 0 },
    { MTLPixelFormatRG8Unorm, "RG8", 2, 0 },          { MTLPixelFormatR16Float, "R16F", 1, 1 },
    { MTLPixelFormatRG16Float, "RG16F", 2, 1 },       { MTLPixelFormatRGBA16Float, "RGBA16F", 4, 1 },
};

static int one(id<MTLDevice> d, unsigned k, NSUInteger w, NSUInteger h)
{
    const unsigned ch = kFormats[k].ch, size = kFormats[k].half ? 2 : 1, bpp = ch * size;
    const NSUInteger row = w * bpp, len = (row * h + getpagesize() - 1) / getpagesize() * getpagesize();
    uint8_t *mem = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (mem == MAP_FAILED) return 1;
    const float mean8[4] = { 77, 40, 150, 200 }, meanf[4] = { -0.5f, 0.25f, 1.5f, 1.0f };
    for (NSUInteger y = 0; y < h; y++) for (NSUInteger x = 0; x < w; x++) for (unsigned c = 0; c < ch; c++) {
        const int sign = x & 1 ? 1 : -1;
        uint8_t *p = mem + y * row + x * bpp + c * size;
        if (kFormats[k].half) *(_Float16 *)p = (_Float16)(meanf[c] + 0.125f * sign);
        else *p = (uint8_t)(mean8[c] + 20 * sign);
    }
    mprotect(mem, len, PROT_READ);   /* as WindowServer's region: read only */
    id<MTLBuffer> b = [d newBufferWithBytesNoCopy:mem length:len options:MTLResourceStorageModeShared deallocator:nil];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kFormats[k].f width:w height:h mipmapped:YES];
    td.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [(id)b newTiledTextureWithDescriptor:td offset:0 bytesPerRow:row];
    if (!t) { printf("FAIL %s %lux%lu levels %lu: nil\n", kFormats[k].name, w, h, td.mipmapLevelCount); return 1; }
    int bad = 0;
    uint8_t *got = malloc(row * h);
    for (NSUInteger l = 0; l < t.mipmapLevelCount && !bad; l++) {
        const NSUInteger lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
        [t getBytes:got bytesPerRow:lw * bpp fromRegion:MTLRegionMake2D(0, 0, lw, lh) mipmapLevel:l];
        for (NSUInteger y = 0; y < lh && !bad; y++) for (NSUInteger x = 0; x < lw && !bad; x++) for (unsigned c = 0; c < ch; c++) {
            const uint8_t *p = got + (y * lw + x) * bpp + c * size;
            const int sign = l ? 0 : (x & 1 ? 1 : -1);
            const float want = kFormats[k].half ? meanf[c] + 0.125f * sign : mean8[c] + 20 * sign;
            const float v = kFormats[k].half ? (float)*(const _Float16 *)p : (float)*p;
            if (fabsf(v - want) > (kFormats[k].half ? 0.002f : l && (w & 1 || h & 1) ? 20.5f : 1.0f)) {   /* odd size: a filtered value, within level 0's mean +-20 */
                printf("FAIL %s %lux%lu level %lu (%lu,%lu) channel %u: %g, expected %g\n", kFormats[k].name, w, h, l, x, y, c, v, want);
                bad = 1;
                break;
            }
        }
    }
    free(got);
    if (!bad) printf("PASS %s %lux%lu levels %lu\n", kFormats[k].name, w, h, t.mipmapLevelCount);
    return bad;
}

static int long_name(id<MTLDevice> d)
{
    NSMutableString *name = [NSMutableString stringWithString:@"ci_"];
    while (name.length < 335) [name appendString:@"affine_premul_"];
    NSString *src = [NSString stringWithFormat:@"kernel void %@(device uint *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = i * 3 + 1; }", name];
    NSError *e = nil;
    id<MTLLibrary> lib = [d newLibraryWithSource:src options:nil error:&e];
    id<MTLFunction> f = [lib newFunctionWithName:name];
    id<MTLComputePipelineState> p = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    id<MTLBuffer> out = [d newBufferWithLength:64 * 4 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [[d newCommandQueue] commandBuffer];
    id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
    if (p) {
        [c setComputePipelineState:p];
        [c setBuffer:out offset:0 atIndex:0];
        [c dispatchThreads:MTLSizeMake(64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    }
    [c endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    const int ok = p && ((uint32_t *)out.contents)[63] == 63 * 3 + 1;
    printf("%s name of %lu characters%s%s\n", ok ? "PASS" : "FAIL", name.length, ok ? "" : ": ", ok ? "" : e.localizedDescription.UTF8String ?: "wrong result");
    return !ok;
}

static int sync_notifications(id<MTLDevice> d)
{
    typedef struct { int type; } Info;
    id cb = [[d newCommandQueue] commandBuffer];
    if (![cb respondsToSelector:@selector(addSynchronizationNotification:)] ||
        ![cb respondsToSelector:@selector(executeSynchronizationNotifications:)]) { printf("FAIL synchronization selectors missing\n"); return 1; }
    __block int keeps = 0, ends = 0, last = -1;
    [cb addSynchronizationNotification:^BOOL(id<MTLCommandBuffer> b, const void *info) { keeps++; last = ((const Info *)info)->type; return NO; }];
    [cb addSynchronizationNotification:^BOOL(id<MTLCommandBuffer> b, const void *info) { ends++; return YES; }];
    [cb executeSynchronizationNotifications:0];
    [cb executeSynchronizationNotifications:0];
    [(id<MTLCommandBuffer>)cb commit];
    [(id<MTLCommandBuffer>)cb waitUntilCompleted];
    [cb executeSynchronizationNotifications:0];   /* the commit ended them all */
    const int ok = keeps == 3 && ends == 1 && last == 2;
    printf("%s synchronization notifications (kept %d, ended %d, last type %d)\n", ok ? "PASS" : "FAIL", keeps, ends, last);
    return !ok;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc != 2) { fprintf(stderr, "usage: %s NVGMetal.bundle\n", argv[0]); return 2; }
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *e = nil;
        if (!bundle || ![bundle loadAndReturnError:&e]) { printf("FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { printf("FAIL no NVGAccelerator service\n"); return 1; }
        id<MTLDevice> d = [[bundle.principalClass alloc] initWithAcceleratorPort:svc];
        IOObjectRelease(svc);
        if (!d) { printf("FAIL the device was refused\n"); return 1; }
        int bad = one(d, 0, 144, 144);   /* the case seen */
        for (unsigned k = 0; k < sizeof kFormats / sizeof kFormats[0]; k++) bad += one(d, k, k ? 128 : 63, k ? 128 : 31);
        bad += long_name(d);
        bad += sync_notifications(d);
        printf("NVGMETAL_TAHOE %s\n", bad ? "FAIL" : "PASS");
        return bad != 0;
    }
}
