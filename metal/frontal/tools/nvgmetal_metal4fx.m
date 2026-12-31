/* SPDX-License-Identifier: GPL-3.0-only */
/* GPU probe of MetalFX over NVGMetal's Metal 4 layer (docs/METAL4.md), macOS 26. Checked: the temporal scaler of
 * MTL4FX that NVGMetal serves with DLSS, its denoised scaler over DLSS Ray Reconstruction, and its frame interpolator over DLSS Frame Generation (not validated yet: the
 * probe clears NVGMETAL_MFX_PROBE: what is measured is what apps get), both encoded in MTL4 command buffers. Told only ("apple" lines, no verdict):
 * Apple's spatial scaler, which NVGMetal does not serve, as the device is and with MTLGPUFamilyMetal4 claimed in this
 * process alone (the device does not claim it). Usage:
 *   nvgmetal_metal4fx [NVGMetal.bundle]   (none: the installed device) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <IOKit/IOKitLib.h>
#import <objc/runtime.h>
#include <math.h>
#include <stdlib.h>
#if !defined(__arm64__)
typedef _Float16 float16_t;   /* the SDK names it on ARM only */
#endif

static int passed, total;
static void check(const char *name, BOOL ok)
{
    total++; passed += ok;
    printf("section %s %s\n", name, ok ? "PASS" : "FAIL");
    fflush(stdout);
}

static id<MTLDevice> dev;
static id<MTL4CommandQueue> q;
static id<MTL4CommandBuffer> cb;
static id<MTL4CommandAllocator> alloc;

/* ends and commits the command buffer, and waits for it */
static BOOL commit(void)
{
    [cb endCommandBuffer];
    __block BOOL clean = YES;
    dispatch_semaphore_t fed = dispatch_semaphore_create(0);
    MTL4CommitOptions *opts = [MTL4CommitOptions new];
    [opts addFeedbackHandler:^(id<MTL4CommitFeedback> f) {
        if (f.error) { clean = NO; printf("command buffer: %s\n", f.error.localizedDescription.UTF8String); }
        dispatch_semaphore_signal(fed);
    }];
    [q commit:(id<MTL4CommandBuffer>[]){ cb } count:1 options:opts];
    return !dispatch_semaphore_wait(fed, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) && clean;
}

static id<MTLTexture> texture(MTLPixelFormat f, NSUInteger w, NSUInteger h, MTLTextureUsage u)
{
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    d.storageMode = MTLStorageModePrivate;
    d.usage = u;
    return [dev newTextureWithDescriptor:d];
}

enum { IW = 320, IH = 180, OW = 640, OH = 360, FRAMES = 8 };

/* a flat grey-blue picture with no motion, upscaled for a few frames: the output is that colour if DLSS ran */
static BOOL temporal(id<MTL4Compiler> comp)
{
    MTLFXTemporalScalerDescriptor *d = [MTLFXTemporalScalerDescriptor new];
    d.inputWidth = IW; d.inputHeight = IH; d.outputWidth = OW; d.outputHeight = OH;
    d.colorTextureFormat = d.outputTextureFormat = MTLPixelFormatRGBA16Float;
    d.depthTextureFormat = MTLPixelFormatDepth32Float;
    d.motionTextureFormat = MTLPixelFormatRG16Float;
    printf("temporal: supportsDevice %d, supportsMetal4FX %d\n", (int)[MTLFXTemporalScalerDescriptor supportsDevice:dev],
           (int)[MTLFXTemporalScalerDescriptor supportsMetal4FX:dev]);
    id<MTL4FXTemporalScaler> s = [d newTemporalScalerWithDevice:dev compiler:comp];
    NSString *kind = s ? NSStringFromClass([(id)s class]) : @"none";
    printf("temporal: the scaler is %s\n", kind.UTF8String);
    if (![kind hasPrefix:@"NVG"]) return NO;
    id<MTLTexture> color = texture(d.colorTextureFormat, IW, IH, s.colorTextureUsage);
    id<MTLTexture> depth = texture(d.depthTextureFormat, IW, IH, s.depthTextureUsage | MTLTextureUsageRenderTarget);
    id<MTLTexture> motion = texture(d.motionTextureFormat, IW, IH, s.motionTextureUsage);
    id<MTLTexture> out = texture(d.outputTextureFormat, OW, OH, s.outputTextureUsage);
    const MTLResourceOptions shared = MTLResourceStorageModeShared;
    id<MTLBuffer> cbuf = [dev newBufferWithLength:IW * IH * 8 options:shared], zbuf = [dev newBufferWithLength:IW * IH * 4 options:shared];
    id<MTLBuffer> mbuf = [dev newBufferWithLength:IW * IH * 4 options:shared], back = [dev newBufferWithLength:OW * OH * 8 options:shared];
    const float16_t want[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    for (int i = 0; i < IW * IH; i++) {
        memcpy((char *)cbuf.contents + i * 8, want, 8);
        ((float *)zbuf.contents)[i] = 0.5f;
    }
    id<MTLFence> fence = [dev newFence];
    s.fence = fence;
    for (int f = 0; f < FRAMES; f++) {
        [cb beginCommandBufferWithAllocator:alloc];
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        void (^up)(id<MTLBuffer>, id<MTLTexture>, NSUInteger) = ^(id<MTLBuffer> from, id<MTLTexture> to, NSUInteger texel) {
            [ce copyFromBuffer:from sourceOffset:0 sourceBytesPerRow:IW * texel sourceBytesPerImage:IW * IH * texel
                    sourceSize:MTLSizeMake(IW, IH, 1) toTexture:to destinationSlice:0 destinationLevel:0
             destinationOrigin:MTLOriginMake(0, 0, 0)];
        };
        up(cbuf, color, 8); up(zbuf, depth, 4); up(mbuf, motion, 4);
        [ce updateFence:fence afterEncoderStages:MTLStageBlit];
        [ce endEncoding];
        s.colorTexture = color; s.depthTexture = depth; s.motionTexture = motion; s.outputTexture = out;
        s.motionVectorScaleX = 1; s.motionVectorScaleY = 1; s.depthReversed = NO; s.reset = f == 0;
        s.jitterOffsetX = 0; s.jitterOffsetY = 0;
        s.inputContentWidth = IW; s.inputContentHeight = IH;
        [s encodeToCommandBuffer:cb];
        ce = [cb computeCommandEncoder];
        [ce waitForFence:fence beforeEncoderStages:MTLStageBlit];
        [ce copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(OW, OH, 1)
                   toBuffer:back destinationOffset:0 destinationBytesPerRow:OW * 8 destinationBytesPerImage:OW * OH * 8];
        [ce endEncoding];
        if (!commit()) return NO;
    }
    const float16_t *p = (const float16_t *)back.contents + ((OH / 2) * OW + OW / 2) * 4;
    printf("temporal: centre %.3f %.3f %.3f (in 0.250 0.500 0.750)\n", (float)p[0], (float)p[1], (float)p[2]);
    BOOL ok = YES;
    for (int i = 0; i < 3; i++) ok = ok && fabsf((float)p[i] - (float)want[i]) < 0.03f;
    return ok;
}

/* a bright square moving 32 pixels a frame over a dark ground: the generated frame has it halfway, which neither of the
 * two frames nor a blend of them does. Variants: moving down, motion in other units (motionVectorScale), depth not
 * reversed, and a UI texture (half transparent, premultiplied) the colour holds or does not hold */
enum { FW = 640, FH = 360, SQ = 64, STEP = 32 };
struct fg_case { const char *name; int down, reversed, ui, composited; float scale; };
static BOOL framegen(id<MTL4Compiler> comp, struct fg_case c)
{
    MTLFXFrameInterpolatorDescriptor *d = [MTLFXFrameInterpolatorDescriptor new];
    d.inputWidth = d.outputWidth = FW; d.inputHeight = d.outputHeight = FH;
    d.colorTextureFormat = d.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
    d.depthTextureFormat = MTLPixelFormatDepth32Float;
    d.motionTextureFormat = MTLPixelFormatRG16Float;
    d.uiTextureFormat = c.ui ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatInvalid;
    printf("framegen: supportsDevice %d, supportsMetal4FX %d\n", (int)[MTLFXFrameInterpolatorDescriptor supportsDevice:dev],
           (int)[MTLFXFrameInterpolatorDescriptor supportsMetal4FX:dev]);
    id<MTL4FXFrameInterpolator> g = [d newFrameInterpolatorWithDevice:dev compiler:comp];
    NSString *kind = g ? NSStringFromClass([(id)g class]) : @"none";
    printf("framegen: the interpolator is %s\n", kind.UTF8String);
    if (![kind hasPrefix:@"NVG"]) return NO;
    id<MTLTexture> color[2] = { texture(d.colorTextureFormat, FW, FH, g.colorTextureUsage),
                                texture(d.colorTextureFormat, FW, FH, g.colorTextureUsage) };
    id<MTLTexture> depth = texture(d.depthTextureFormat, FW, FH, g.depthTextureUsage | MTLTextureUsageRenderTarget);
    id<MTLTexture> motion = texture(d.motionTextureFormat, FW, FH, g.motionTextureUsage);
    id<MTLTexture> out = texture(d.outputTextureFormat, FW, FH, g.outputTextureUsage);
    const MTLResourceOptions shared = MTLResourceStorageModeShared;
    id<MTLBuffer> cbuf = [dev newBufferWithLength:FW * FH * 4 options:shared], zbuf = [dev newBufferWithLength:FW * FH * 4 options:shared];
    id<MTLBuffer> mbuf = [dev newBufferWithLength:FW * FH * 4 options:shared], back = [dev newBufferWithLength:FW * FH * 4 options:shared];
    id<MTLFence> fence = [dev newFence];
    g.fence = fence;
    id<MTLTexture> ui = c.ui ? texture(MTLPixelFormatRGBA8Unorm, FW, FH, MTLTextureUsageShaderRead) : nil;
    id<MTLBuffer> ubuf = c.ui ? [dev newBufferWithLength:FW * FH * 4 options:shared] : nil;
    const int ux = 400, uy = 40;   /* a 64x40 block of half-transparent red, premultiplied: (80,0,0,80) */
    if (c.ui) {
        memset(ubuf.contents, 0, FW * FH * 4);
        for (int y = uy; y < uy + 40; y++)
            for (int x = ux; x < ux + 64; x++) ((uint32_t *)ubuf.contents)[y * FW + x] = 0x80000080u;
    }
    for (int f = 0; f < 4; f++) {
        const int along = 36 + STEP * f, x0 = c.down ? (FW - SQ) / 2 : along, y0 = c.down ? along : (FH - SQ) / 2;
        for (int y = 0; y < FH; y++)
            for (int x = 0; x < FW; x++) {
                const int in = x >= x0 && x < x0 + SQ && y >= y0 && y < y0 + SQ, i = y * FW + x;
                uint32_t px = in ? 0xffccccccu : 0xff333333u;
                if (c.composited && x >= ux && x < ux + 64 && y >= uy && y < uy + 40) px = 0xff1a1a9au;   /* the UI over the ground */
                ((uint32_t *)cbuf.contents)[i] = px;
                ((float *)zbuf.contents)[i] = c.reversed ? (in ? 0.5f : 0.1f) : (in ? 0.5f : 0.9f);
                float16_t *m = (float16_t *)mbuf.contents + i * 2;
                m[0] = in && !c.down ? -STEP / c.scale : 0; m[1] = in && c.down ? -STEP / c.scale : 0;
            }
        id<MTLTexture> now = color[f & 1], before = color[!(f & 1)];
        [cb beginCommandBufferWithAllocator:alloc];
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        void (^up)(id<MTLBuffer>, id<MTLTexture>) = ^(id<MTLBuffer> from, id<MTLTexture> to) {
            [ce copyFromBuffer:from sourceOffset:0 sourceBytesPerRow:FW * 4 sourceBytesPerImage:FW * FH * 4
                    sourceSize:MTLSizeMake(FW, FH, 1) toTexture:to destinationSlice:0 destinationLevel:0
             destinationOrigin:MTLOriginMake(0, 0, 0)];
        };
        up(cbuf, now); up(zbuf, depth); up(mbuf, motion);
        if (c.ui) up(ubuf, ui);
        [ce updateFence:fence afterEncoderStages:MTLStageBlit];
        [ce endEncoding];
        if (f) {
            g.colorTexture = now; g.prevColorTexture = before; g.depthTexture = depth; g.motionTexture = motion; g.outputTexture = out;
            g.motionVectorScaleX = c.scale; g.motionVectorScaleY = c.scale; g.depthReversed = c.reversed; g.shouldResetHistory = NO;
            g.uiTexture = ui; g.uiTextureComposited = c.composited;
            g.nearPlane = 0.1f; g.farPlane = 1000; g.fieldOfView = 60; g.aspectRatio = (float)FW / FH; g.deltaTime = 1.0f / 60;
            [g encodeToCommandBuffer:cb];
            ce = [cb computeCommandEncoder];
            [ce waitForFence:fence beforeEncoderStages:MTLStageBlit];
            [ce copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(FW, FH, 1)
                       toBuffer:back destinationOffset:0 destinationBytesPerRow:FW * 4 destinationBytesPerImage:FW * FH * 4];
            [ce endEncoding];
        }
        if (!commit()) return NO;
    }
    /* the last pair: the square from 100 to 132 along its way, so halfway from 116 to 180 */
    const int at[4] = { 105, 120, 175, 190 }, want[4] = { 0x33, 0xcc, 0xcc, 0x33 };
    const uint8_t *o = back.contents;
    int got[4];
    BOOL ok = YES;
    for (int i = 0; i < 4; i++) {
        got[i] = o[(c.down ? at[i] * FW + FW / 2 : (FH / 2) * FW + at[i]) * 4];
        ok = ok && abs(got[i] - want[i]) <= 40;
    }
    printf("framegen %s: %02x %02x %02x %02x (halfway: 33 cc cc 33)\n", c.name, got[0], got[1], got[2], got[3]);
    if (c.ui) {
        const uint8_t *u = o + ((uy + 20) * FW + ux + 32) * 4;
        printf("framegen %s: UI pixel %02x %02x (want 9a 1a)\n", c.name, u[0], u[1]);
        ok = ok && abs(u[0] - 0x9a) <= 24 && abs(u[1] - 0x1a) <= 24;
    }
    return ok;
}

/* every required method of a protocol and of those it adopts, but NSObject's: the names the object does not answer */
static int unanswered(id o, Protocol *p)
{
    int n = 0;
    unsigned count = 0;
    struct objc_method_description *m = protocol_copyMethodDescriptionList(p, YES, YES, &count);
    for (unsigned i = 0; i < count; i++)
        if (![o respondsToSelector:m[i].name]) { printf("  %s has no %s\n", protocol_getName(p), sel_getName(m[i].name)); n++; }
    free(m);
    Protocol *__unsafe_unretained *up = protocol_copyProtocolList(p, &count);
    for (unsigned i = 0; i < count; i++)
        if (strcmp(protocol_getName(up[i]), "NSObject")) n += unanswered(o, up[i]);
    free(up);
    return n;
}

/* Ray Reconstruction through MTL4FX: a flat picture under per-pixel noise (mean 1) on a flat surface, denoised and
 * upscaled for a few frames: the centre comes out near the colour without the noise */
static BOOL denoised(id<MTL4Compiler> comp)
{
    MTLFXTemporalDenoisedScalerDescriptor *d = [MTLFXTemporalDenoisedScalerDescriptor new];
    d.inputWidth = IW; d.inputHeight = IH; d.outputWidth = OW; d.outputHeight = OH;
    d.colorTextureFormat = d.outputTextureFormat = d.normalTextureFormat = MTLPixelFormatRGBA16Float;
    d.depthTextureFormat = MTLPixelFormatDepth32Float;
    d.motionTextureFormat = MTLPixelFormatRG16Float;
    d.diffuseAlbedoTextureFormat = d.specularAlbedoTextureFormat = MTLPixelFormatRGBA8Unorm;
    d.roughnessTextureFormat = MTLPixelFormatR16Float;
    const int dev_ok = (int)[MTLFXTemporalDenoisedScalerDescriptor supportsDevice:dev];
    const int m4_ok = (int)[MTLFXTemporalDenoisedScalerDescriptor supportsMetal4FX:dev];
    printf("denoised: supportsDevice %d, supportsMetal4FX %d\n", dev_ok, m4_ok);
    id<MTL4FXTemporalDenoisedScaler> s = [d newTemporalDenoisedScalerWithDevice:dev compiler:comp];
    NSString *kind = s ? NSStringFromClass([(id)s class]) : @"none";
    printf("denoised: the scaler is %s\n", kind.UTF8String);
    if (![kind hasPrefix:@"NVG"] || !dev_ok || !m4_ok) return NO;
    if (![(id)s conformsToProtocol:@protocol(MTL4FXTemporalDenoisedScaler)] || unanswered(s, @protocol(MTL4FXTemporalDenoisedScaler))) return NO;

    /* color, depth, motion, normal, diffuse, specular, roughness */
    enum { N = 7 };
    const MTLPixelFormat fmt[N] = { d.colorTextureFormat, d.depthTextureFormat, d.motionTextureFormat, d.normalTextureFormat,
                                    d.diffuseAlbedoTextureFormat, d.specularAlbedoTextureFormat, d.roughnessTextureFormat };
    const NSUInteger texel[N] = { 8, 4, 4, 8, 4, 4, 2 };
    NSMutableArray<id<MTLTexture>> *tex = [NSMutableArray new];
    NSMutableArray<id<MTLBuffer>> *src = [NSMutableArray new];
    for (int i = 0; i < N; i++) {
        [tex addObject:texture(fmt[i], IW, IH, MTLTextureUsageShaderRead | (i == 1 ? MTLTextureUsageRenderTarget : 0))];
        [src addObject:[dev newBufferWithLength:IW * IH * texel[i] options:MTLResourceStorageModeShared]];
    }
    id<MTLTexture> out = texture(d.outputTextureFormat, OW, OH, s.outputTextureUsage);
    id<MTLBuffer> back = [dev newBufferWithLength:OW * OH * 8 options:MTLResourceStorageModeShared];
    const float16_t color[3] = { 0.25f, 0.5f, 0.75f }, normal[4] = { 0, 0, -1, 0 };
    for (int i = 0; i < IW * IH; i++) {
        ((float *)src[1].contents)[i] = 0.99f;
        memcpy((char *)src[3].contents + i * 8, normal, 8);
        ((uint32_t *)src[4].contents)[i] = 0xffbf8040u;   /* the colour */
        ((uint32_t *)src[5].contents)[i] = 0xff0a0a0au;
        ((float16_t *)src[6].contents)[i] = 0.5f;
    }
    id<MTLFence> fence = [dev newFence];
    s.fence = fence;
    float noisy = 0;
    uint32_t seed = 1;
    for (int f = 0; f < 32; f++) {
        noisy = 0;
        for (int i = 0; i < IW * IH; i++) {
            seed = seed * 1664525u + 1013904223u;
            const float light = 0.4f + 1.2f * (float)(seed >> 8) / 16777216.0f;
            float16_t *c = (float16_t *)src[0].contents + i * 4;
            for (int k = 0; k < 3; k++) c[k] = (float)color[k] * light;
            c[3] = 1;
            noisy += fabsf((float)c[1] - (float)color[1]) / (IW * IH);
        }
        [cb beginCommandBufferWithAllocator:alloc];
        id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
        for (int i = 0; i < N; i++)
            [ce copyFromBuffer:src[i] sourceOffset:0 sourceBytesPerRow:IW * texel[i] sourceBytesPerImage:IW * IH * texel[i]
                    sourceSize:MTLSizeMake(IW, IH, 1) toTexture:tex[i] destinationSlice:0 destinationLevel:0
             destinationOrigin:MTLOriginMake(0, 0, 0)];
        [ce updateFence:fence afterEncoderStages:MTLStageBlit];
        [ce endEncoding];
        s.colorTexture = tex[0]; s.depthTexture = tex[1]; s.motionTexture = tex[2]; s.normalTexture = tex[3];
        s.diffuseAlbedoTexture = tex[4]; s.specularAlbedoTexture = tex[5]; s.roughnessTexture = tex[6]; s.outputTexture = out;
        s.motionVectorScaleX = 1; s.motionVectorScaleY = 1; s.jitterOffsetX = 0; s.jitterOffsetY = 0; s.preExposure = 1;
        s.depthReversed = NO; s.shouldResetHistory = f == 0;
        s.worldToViewMatrix = matrix_identity_float4x4;
        s.viewToClipMatrix = (simd_float4x4){ { { (float)IH / IW, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1.0001f, 1 }, { 0, 0, -0.10001f, 0 } } };
        [s encodeToCommandBuffer:cb];
        ce = [cb computeCommandEncoder];
        [ce waitForFence:fence beforeEncoderStages:MTLStageBlit];
        [ce copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(OW, OH, 1)
                   toBuffer:back destinationOffset:0 destinationBytesPerRow:OW * 8 destinationBytesPerImage:OW * OH * 8];
        [ce endEncoding];
        if (!commit()) return NO;
    }
    /* the mean error of the middle of the picture, against the noise of one frame */
    float err = 0, mean[3] = { 0, 0, 0 };
    for (int y = OH / 4; y < 3 * OH / 4; y++)
        for (int x = OW / 4; x < 3 * OW / 4; x++) {
            const float16_t *p = (const float16_t *)back.contents + (y * OW + x) * 4;
            for (int k = 0; k < 3; k++) mean[k] += (float)p[k] / (OW / 2 * (OH / 2));
            err += fabsf((float)p[1] - (float)color[1]) / (OW / 2 * (OH / 2));
        }
    printf("denoised: mean %.3f %.3f %.3f (0.250 0.500 0.750), error %.4f (one noisy frame %.4f)\n", mean[0], mean[1], mean[2], err, noisy);
    return err < 0.5f * noisy && fabsf(mean[0] - 0.25f) < 0.05f && fabsf(mean[1] - 0.5f) < 0.07f && fabsf(mean[2] - 0.75f) < 0.1f;
}

/* Apple's spatial scaler: whether it is made and scales a solid colour */
static void apple_spatial(id<MTL4Compiler> comp, const char *how)
{
    const int m4 = (int)[MTLFXSpatialScalerDescriptor supportsMetal4FX:dev];
    MTLFXSpatialScalerDescriptor *sd = [MTLFXSpatialScalerDescriptor new];
    sd.colorTextureFormat = sd.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
    sd.inputWidth = sd.inputHeight = 64;
    sd.outputWidth = sd.outputHeight = 128;
    printf("apple spatial (%s): supportsMetal4FX %d, creating\n", how, m4);
    fflush(stdout);
    id<MTL4FXSpatialScaler> fx = [sd newSpatialScalerWithDevice:dev compiler:comp];
    if (!fx) { printf("apple spatial (%s): not created\n", how); return; }
    id<MTLTexture> in = texture(MTLPixelFormatRGBA8Unorm, 64, 64, fx.colorTextureUsage | MTLTextureUsageShaderRead);
    id<MTLTexture> out = texture(MTLPixelFormatRGBA8Unorm, 128, 128, fx.outputTextureUsage);
    id<MTLBuffer> from = [dev newBufferWithLength:64 * 64 * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> back = [dev newBufferWithLength:128 * 128 * 4 options:MTLResourceStorageModeShared];
    for (int i = 0; i < 64 * 64; i++) ((uint32_t *)from.contents)[i] = 0xff3080c0u;
    id<MTLFence> fence = [dev newFence];
    fx.fence = fence;
    [cb beginCommandBufferWithAllocator:alloc];
    id<MTL4ComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce copyFromBuffer:from sourceOffset:0 sourceBytesPerRow:256 sourceBytesPerImage:64 * 256 sourceSize:MTLSizeMake(64, 64, 1)
             toTexture:in destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [ce updateFence:fence afterEncoderStages:MTLStageBlit];
    [ce endEncoding];
    fx.colorTexture = in;
    fx.outputTexture = out;
    [fx encodeToCommandBuffer:cb];
    ce = [cb computeCommandEncoder];
    [ce waitForFence:fence beforeEncoderStages:MTLStageBlit];
    [ce copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(128, 128, 1)
               toBuffer:back destinationOffset:0 destinationBytesPerRow:512 destinationBytesPerImage:128 * 512];
    [ce endEncoding];
    const BOOL ran = commit();
    const uint8_t *p = (const uint8_t *)back.contents + (64 * 128 + 64) * 4;
    printf("apple spatial (%s): created, ran %d, centre %02x %02x %02x (in c0 80 30)\n", how, (int)ran, p[0], p[1], p[2]);
}

static BOOL (*family_orig)(id, SEL, MTLGPUFamily);
static BOOL family_with_metal4(id self, SEL sel, MTLGPUFamily f) { return (NSInteger)f == 5002 || family_orig(self, sel, f); }

int main(int argc, char **argv)
{
    unsetenv("NVGMETAL_MFX_PROBE");   /* everything here is what apps get by default */
    @autoreleasepool {
        if (argc > 1) {
            /* a device of the given bundle's own class: MTLCreateSystemDefaultDevice would give the installed one */
            NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
            Class c = [bundle load] ? bundle.principalClass : Nil;
            if (!c) { printf("NVGMETAL_METAL4FX FAIL: the bundle did not load\n"); return 1; }
            io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[c alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
            IOObjectRelease(svc);
        } else {
            dev = MTLCreateSystemDefaultDevice();
        }
        if (!dev) { printf("NVGMETAL_METAL4FX FAIL: no device\n"); return 1; }
        printf("metal4fx probe: %s\n", argc > 1 ? argv[1] : "installed device");
        NSError *e = nil;
        q = [dev newMTL4CommandQueue];
        cb = [dev newCommandBuffer];
        alloc = [dev newCommandAllocator];
        id<MTL4Compiler> comp = [dev newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:&e];
        if (!q || !cb || !comp) { printf("NVGMETAL_METAL4FX FAIL: no Metal 4 objects\n"); return 1; }
        check("temporal-dlss", temporal(comp));
        {
            static const struct fg_case cases[] = {
                { "right", 0, 1, 0, 0, 1 }, { "down", 1, 1, 0, 0, 1 }, { "scale32", 0, 1, 0, 0, 32 }, { "depth", 0, 0, 0, 0, 1 },
                { "ui-over", 0, 1, 1, 0, 1 }, { "ui-held", 0, 1, 1, 1, 1 } };
            BOOL all = YES;
            for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) { BOOL one = framegen(comp, cases[i]); printf("framegen %s %s\n", cases[i].name, one ? "ok" : "MAL"); all = all && one; }
            check("framegen-dlss", all);
        }
        check("denoised-dlss", denoised(comp));
        printf("NVGMETAL_METAL4FX %s %d/%d\n", passed == total ? "PASS" : "FAIL", passed, total);
        fflush(stdout);

        /* after the verdict: nothing here is NVGMetal's, and Apple's code may not survive a claimed family */
        apple_spatial(comp, "as the device is");
        Method m = class_getInstanceMethod([(id)dev class], @selector(supportsFamily:));
        family_orig = (BOOL (*)(id, SEL, MTLGPUFamily))(void *)method_setImplementation(m, (IMP)family_with_metal4);
        apple_spatial(comp, "Metal4 family claimed by the probe");
    }
    return passed == total ? 0 : 1;
}
