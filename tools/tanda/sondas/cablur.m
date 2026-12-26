// SPDX-License-Identifier: GPL-3.0-only
// cablur: does CoreAnimation blur on this device, and who asks for its tile_* kernels? A layer tree (left half white,
// right half black, with a gaussianBlur CAFilter) is drawn by CARenderer into a Metal texture of the system device
// (the installed NVGMetal) and the pixels across the edge are read: a ramp means blurred, a step means the effect is
// lost. Every request for a tile_* function prints its caller's stack once. Lines, then CABLUR BLUR|STEP|FAIL.
// Link: Foundation, Metal, QuartzCore, CoreGraphics.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

@interface CAFilter : NSObject
+ (instancetype)filterWithType:(NSString *)type;
@end

static unsigned asked;
static IMP orig_fn;
static id my_newFunction(id self, SEL _cmd, NSString *name)
{
    if ([name hasPrefix:@"tile_"] && !asked++) printf("first tile_ function asked: %s\n%s\n", name.UTF8String,
                                                      [[NSThread.callStackSymbols componentsJoinedByString:@"\n"] UTF8String]);
    return ((id (*)(id, SEL, NSString *))orig_fn)(self, _cmd, name);
}

int main(void) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    if (!d) { printf("CABLUR FAIL no device\n"); return 1; }
    printf("device %s (%s): supportsFamily Apple1 %d, Mac2 %d\n", d.name.UTF8String, NSStringFromClass([d class]).UTF8String,
           [d supportsFamily:MTLGPUFamilyApple1], [d supportsFamily:MTLGPUFamilyMac2]);
    for (NSString *s in @[@"supportsTileShaders", @"supportsImageBlocks", @"isFramebufferReadSupported"]) {
        SEL sel = NSSelectorFromString(s);
        if ([d respondsToSelector:sel]) printf("%s %d\n", s.UTF8String, ((BOOL (*)(id, SEL))[(NSObject *)d methodForSelector:sel])(d, sel));
    }
    id<MTLLibrary> any = [d newLibraryWithSource:@"kernel void k() {}" options:nil error:nil];
    Method m = any ? class_getInstanceMethod([any class], @selector(newFunctionWithName:)) : NULL;
    if (m) orig_fn = method_setImplementation(m, (IMP)my_newFunction);
    const int W = 128;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:W mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead; td.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    id<MTLCommandQueue> q = [d newCommandQueue];
    CALayer *root = [CALayer layer]; root.frame = CGRectMake(0, 0, W, W);
    CGColorRef black = CGColorCreateGenericGray(0, 1), white = CGColorCreateGenericGray(1, 1);
    root.backgroundColor = black;
    CALayer *box = [CALayer layer]; box.frame = root.frame; box.backgroundColor = black;
    CALayer *half = [CALayer layer]; half.frame = CGRectMake(0, 0, W / 2, W); half.backgroundColor = white;
    [box addSublayer:half]; [root addSublayer:box];
    CAFilter *f = [CAFilter filterWithType:@"gaussianBlur"];
    [f setValue:@8.0 forKey:@"inputRadius"]; [f setValue:@YES forKey:@"inputNormalizeEdges"];
    box.filters = @[f];
    CARenderer *r = [CARenderer rendererWithMTLTexture:t options:@{ kCARendererMetalCommandQueue: q }];
    r.layer = root; r.bounds = root.frame;
    [CATransaction flush];
    for (int i = 0; i < 3; i++) {
        [r beginFrameAtTime:CACurrentMediaTime() timeStamp:NULL]; [r addUpdateRect:r.bounds]; [r render]; [r endFrame];
        usleep(200000);
    }
    id<MTLCommandBuffer> cb = [q commandBuffer]; [cb commit]; [cb waitUntilCompleted];
    uint8_t row[128 * 4];
    [t getBytes:row bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, W / 2, W, 1) mipmapLevel:0];
    printf("row:"); for (int x = W / 2 - 24; x <= W / 2 + 24; x += 4) printf(" %d", row[x * 4 + 1]); printf("\n");
    int mid = 0; for (int x = 0; x < W; x++) mid += row[x * 4 + 1] > 25 && row[x * 4 + 1] < 230;
    const int ends = row[8 * 4 + 1] > 200 && row[(W - 8) * 4 + 1] < 55;
    printf("tile_ functions asked: %u; grey pixels across the edge: %d\n", asked, mid);
    printf("CABLUR %s\n", !ends ? "FAIL nothing drawn" : mid > 6 ? "BLUR" : "STEP");
    return !ends;
}}
