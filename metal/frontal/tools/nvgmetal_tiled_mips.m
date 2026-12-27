// SPDX-License-Identifier: GPL-3.0-only
// The texture SkyLight/CoreAnimation ask for on a buffer that holds only level 0, with a mipmapped descriptor
// (-newTiledTextureWithDescriptor:offset:bytesPerRow:; WindowServer on macOS 26: BGRA8, 144x144, 8 levels, ShaderRead).
// Every level must read back with the average of level 0. Against a built bundle, nothing installed:
//   clang -fobjc-arc nvgmetal_tiled_mips.m -framework Foundation -framework Metal -framework IOKit -o tiled_mips
//   ./tiled_mips NVGMetal.bundle
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

@interface NSObject (NvgTiled)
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
            if (fabsf(v - want) > (kFormats[k].half ? 0.002f : 1.0f)) {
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
        printf("NVGMETAL_TILED_MIPS %s\n", bad ? "FAIL" : "PASS");
        return bad != 0;
    }
}
