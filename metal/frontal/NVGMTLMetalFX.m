/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal package MetalFX (metal/docs/13, decision D-MFX1 of 2026-12-15): MetalFX temporal scalers served by DLSS
 * Super Resolution / DLAA on NVGMetal's own devices, for every app that uses MetalFX.
 *
 * MetalFX makes its effects from descriptors and runs them with Apple's shaders through public Metal; no device SPI is
 * asked. So the only door is the descriptor's factory: -[MTLFXTemporalScalerDescriptor newTemporalScalerWithDevice:]
 * and its class queries (+supportsDevice:, +supportedInputContent{Min,Max}ScaleForDevice:) are replaced in this process
 * when NVGMetal's device has NGX. For any other device, and for any descriptor nvg_mfx.h does not plan as NVG_OK, the
 * original implementation answers, unchanged. Nothing on disk, in WindowServer or in NVIDIA's libraries changes.
 *
 * While the DLSS conventions of metal/docs/13 §5 are not validated on the card for this driver, every plan is
 * NVG_PENDING and Apple's MetalFX keeps serving (one log line says why). The MetalFX probe alone can ask for a
 * hypothesis (NVGMETAL_MFX_PROBE=1 with NVGMETAL_MFX_PROBE_JITTER=+1/-1) to measure it. Denoised scalers (Ray
 * Reconstruction) have a MetalFX API from macOS 26 (MTLFXTemporalDenoisedScalerDescriptor, hooked the same way, served only
 * once RR is validated on the card: H4); before it, and for the frame interpolator, NVGMetalDLSS.h (NVGMTLFrameGen.m). The interpolator, MetalFX's too, is served (H5, H6). */
#import "NVGMTLInternal.h"
#import "NVGMTLTextures.h"
#import "NVGMTLMetal4.h"
#import "NVGMetalDLSS.h"
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
#import <objc/message.h>
#include <simd/simd.h>
#include <mach-o/dyld.h>
#include <stdatomic.h>
#include "nvg_ngx.h"
#include "nvg_frontal_mfx.h"

static int probe_mode(void) { const char *e = getenv("NVGMETAL_MFX_PROBE"); return e && !strcmp(e, "1"); }

static BOOL our_ready(id device, char *why, size_t why_len)
{
    if (![device isKindOfClass:[NVGMTLDevice class]]) { snprintf(why, why_len, "not an NVGMetal device"); return NO; }
    struct nvg_ngx *n = [(NVGMTLDevice *)device ngx];
    if (!n) { snprintf(why, why_len, "no NGX on the device: %s", nvg_frontal_ngx_why()); return NO; }
    return nvg_fmx_ready(n, probe_mode(), why, why_len) ? YES : NO;
}
static void note(const char *what, const char *why)
{
    static _Atomic int n;
    if (atomic_fetch_add(&n, 1) < 16) NVGMTLLog("MetalFX: %s: %s", what, why);
}

/* what the app asked and what it was answered (the first 8 of each query): an app that never asks for a scaler is told apart
 * from one that asked and was refused */
static void asked(const char *query, id device, const char *answer, const char *why)
{
    static _Atomic int n;
    if (atomic_fetch_add(&n, 1) < 24)
        NVGMTLLog("MetalFX: %s for %s -> %s%s%s", query, device ? object_getClassName(device) : "nil", answer, why ? ": " : "", why ? why : "");
}
/* ==== the scaler ===================================================================================================== */
@interface NVGMTLDLSSScaler : NSObject <MTLFXTemporalScaler> {
    struct nvg_fmx_scaler *_s;
    NVGMTLDevice *_dev;
}
@property (readwrite, nonatomic) NSUInteger inputContentWidth, inputContentHeight;
@property (readwrite, nonatomic, retain) id<MTLTexture> colorTexture, depthTexture, motionTexture, outputTexture, exposureTexture, reactiveMaskTexture;
@property (readwrite, nonatomic) float preExposure, jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY;
@property (readwrite, nonatomic) BOOL reset;
@property (readwrite, nonatomic, getter=isDepthReversed) BOOL depthReversed;   /* the SDK's getter (MTLFXTemporalScalerBase) */
@property (readwrite, nonatomic, retain) id<MTLFence> fence;
@property (readonly, nonatomic) MTLTextureUsage colorTextureUsage, depthTextureUsage, motionTextureUsage, reactiveTextureUsage, outputTextureUsage;
@property (readonly, nonatomic) MTLPixelFormat colorTextureFormat, depthTextureFormat, motionTextureFormat, reactiveMaskTextureFormat, outputTextureFormat;
@property (readonly, nonatomic) NSUInteger inputWidth, inputHeight, outputWidth, outputHeight;
@property (readonly, nonatomic) float inputContentMinScale, inputContentMaxScale;
@end

@implementation NVGMTLDLSSScaler
@synthesize inputContentWidth, inputContentHeight, colorTexture, depthTexture, motionTexture, outputTexture, exposureTexture,
            reactiveMaskTexture, preExposure, jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY, reset,
            depthReversed, fence, colorTextureFormat, depthTextureFormat, motionTextureFormat, reactiveMaskTextureFormat,
            outputTextureFormat, inputWidth, inputHeight, outputWidth, outputHeight, inputContentMinScale, inputContentMaxScale;

- (instancetype)initWithScaler:(struct nvg_fmx_scaler *)s device:(NVGMTLDevice *)dev desc:(const struct nvg_fmx_desc *)d
{
    if (!(self = [super init])) return nil;
    _s = s; _dev = dev;
    colorTextureFormat = d->color_fmt; depthTextureFormat = d->depth_fmt; motionTextureFormat = d->motion_fmt;
    outputTextureFormat = d->output_fmt; reactiveMaskTextureFormat = d->reactive_fmt;
    inputWidth = d->in_w; inputHeight = d->in_h; outputWidth = d->out_w; outputHeight = d->out_h;
    inputContentWidth = d->in_w; inputContentHeight = d->in_h;
    inputContentMinScale = d->content_props_enabled ? d->content_min_scale : (float)d->out_w / (float)d->in_w;
    inputContentMaxScale = d->content_props_enabled ? d->content_max_scale : (float)d->out_w / (float)d->in_w;
    preExposure = 1.0f; motionVectorScaleX = motionVectorScaleY = 1.0f;
    return self;
}
- (void)dealloc { nvg_fmx_free(_s, _dev.core); }
/* NGX samples every input and writes the output as a storage image */
- (MTLTextureUsage)colorTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)depthTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)motionTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)reactiveTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)outputTextureUsage { return MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget; }

static struct nvg_texture *core_of(id<MTLTexture> t) { return [(id)t isKindOfClass:[NVGMTLTexture class]] ? [(NVGMTLTexture *)t core] : NULL; }

- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    commandBuffer = NVGMTL4InnerCommandBuffer(commandBuffer) ?: commandBuffer;   /* MTL4FXTemporalScaler's */
    if (![(id)commandBuffer isKindOfClass:[NVGMTLCommandBuffer class]]) { note("encode", "a command buffer of another device"); return; }
    NVGMTLCommandBuffer *cb = (NVGMTLCommandBuffer *)commandBuffer;
    struct nvg_ngx_frame_tex t = { core_of(colorTexture), core_of(depthTexture), core_of(motionTexture), core_of(outputTexture),
                                   exposureTexture ? core_of(exposureTexture) : NULL, reactiveMaskTexture ? core_of(reactiveMaskTexture) : NULL };
    if (!t.color || !t.depth || !t.motion || !t.output || (exposureTexture && !t.exposure) || (reactiveMaskTexture && !t.bias)) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"MetalFX (DLSS): a texture is missing or of another device")];
        return;
    }
    if (fence) note("encode", "the fence property is not waited on: the scaler is recorded in order in the command buffer");
    struct nvg_fmx_frame f = { jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY, preExposure,
                               reset ? 1 : 0, depthReversed ? 1 : 0, exposureTexture ? 1 : 0,
                               (uint32_t)inputContentWidth, (uint32_t)inputContentHeight };
    for (id<MTLTexture> x in @[ colorTexture, depthTexture, motionTexture, outputTexture ]) [cb keep:x];
    if (exposureTexture) [cb keep:exposureTexture];
    if (reactiveMaskTexture) [cb keep:reactiveMaskTexture];
    [cb keep:self];   /* the NGX feature outlives this encode until the GPU is done */
    char why[256];
    if (nvg_fmx_encode(_s, [cb cmd], &f, &t, why, sizeof why))
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"MetalFX (DLSS): %s", why)];
    reset = NO;
}
@end

/* ==== the denoised scaler (macOS 26) ================================================================================== */
/* MTLFXTemporalDenoisedScaler -> DLSS Ray Reconstruction. The SDK this builds with may predate macOS 26, so the class
 * declares the protocol's properties itself and the descriptor is read by selector; the protocol is attached at run time
 * when MetalFX has it. MetalFX passes the depth buffer (hardware depth) and roughness in its own texture. */
@interface NVGMTLDLSSDenoisedScaler : NSObject {
    struct nvg_fmx_scaler *_s;
    NVGMTLDevice *_dev;
}
@property (readwrite, nonatomic, retain) id<MTLTexture> colorTexture, depthTexture, motionTexture, outputTexture, exposureTexture,
    reactiveMaskTexture, normalTexture, diffuseAlbedoTexture, specularAlbedoTexture, roughnessTexture, specularHitDistanceTexture,
    denoiseStrengthMaskTexture, transparencyOverlayTexture;
@property (readwrite, nonatomic) float preExposure, jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY;
@property (readwrite, nonatomic) BOOL shouldResetHistory;
@property (readwrite, nonatomic, getter=isDepthReversed) BOOL depthReversed;
@property (readwrite, nonatomic) simd_float4x4 worldToViewMatrix, viewToClipMatrix;
@property (readwrite, nonatomic, retain) id<MTLFence> fence;
@property (readonly, nonatomic) MTLPixelFormat colorTextureFormat, depthTextureFormat, motionTextureFormat, outputTextureFormat,
    reactiveMaskTextureFormat, normalTextureFormat, diffuseAlbedoTextureFormat, specularAlbedoTextureFormat, roughnessTextureFormat,
    specularHitDistanceTextureFormat, denoiseStrengthMaskTextureFormat, transparencyOverlayTextureFormat;
@property (readonly, nonatomic) NSUInteger inputWidth, inputHeight, outputWidth, outputHeight;
@property (readonly, nonatomic) float inputContentMinScale, inputContentMaxScale;
@property (readonly, nonatomic) id<MTLDevice> device;
@end

@implementation NVGMTLDLSSDenoisedScaler
@synthesize colorTexture, depthTexture, motionTexture, outputTexture, exposureTexture, reactiveMaskTexture, normalTexture,
            diffuseAlbedoTexture, specularAlbedoTexture, roughnessTexture, specularHitDistanceTexture, denoiseStrengthMaskTexture,
            transparencyOverlayTexture, preExposure, jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY,
            shouldResetHistory, depthReversed, worldToViewMatrix, viewToClipMatrix, fence, colorTextureFormat, depthTextureFormat,
            motionTextureFormat, outputTextureFormat, reactiveMaskTextureFormat, normalTextureFormat, diffuseAlbedoTextureFormat,
            specularAlbedoTextureFormat, roughnessTextureFormat, specularHitDistanceTextureFormat, denoiseStrengthMaskTextureFormat,
            transparencyOverlayTextureFormat, inputWidth, inputHeight, outputWidth, outputHeight, inputContentMinScale,
            inputContentMaxScale;

- (instancetype)initWithScaler:(struct nvg_fmx_scaler *)s device:(NVGMTLDevice *)dev desc:(const struct nvg_fmx_desc *)d
{
    if (!(self = [super init])) return nil;
    _s = s; _dev = dev;
    colorTextureFormat = d->color_fmt; depthTextureFormat = d->depth_fmt; motionTextureFormat = d->motion_fmt;
    outputTextureFormat = d->output_fmt; reactiveMaskTextureFormat = d->reactive_fmt; normalTextureFormat = d->normal_fmt;
    diffuseAlbedoTextureFormat = d->diffuse_fmt; specularAlbedoTextureFormat = d->specular_fmt;
    roughnessTextureFormat = d->roughness_fmt; specularHitDistanceTextureFormat = d->hit_fmt;
    inputWidth = d->in_w; inputHeight = d->in_h; outputWidth = d->out_w; outputHeight = d->out_h;
    inputContentMinScale = inputContentMaxScale = (float)d->out_w / (float)d->in_w;
    preExposure = 1.0f; motionVectorScaleX = motionVectorScaleY = 1.0f;
    worldToViewMatrix = viewToClipMatrix = matrix_identity_float4x4;
    return self;
}
- (void)dealloc { nvg_fmx_free(_s, _dev.core); }
- (id<MTLDevice>)device { return _dev; }
/* NGX samples every input and writes the output as a storage image */
- (MTLTextureUsage)colorTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)depthTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)motionTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)reactiveTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)normalTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)diffuseAlbedoTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)specularAlbedoTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)roughnessTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)specularHitDistanceTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)denoiseStrengthMaskTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)transparencyOverlayTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)outputTextureUsage { return MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget; }

- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    commandBuffer = NVGMTL4InnerCommandBuffer(commandBuffer) ?: commandBuffer;   /* MTL4FXTemporalDenoisedScaler's */
    if (![(id)commandBuffer isKindOfClass:[NVGMTLCommandBuffer class]]) { note("encode", "a command buffer of another device"); return; }
    NVGMTLCommandBuffer *cb = (NVGMTLCommandBuffer *)commandBuffer;
    struct nvg_ngx_rr_tex t = { core_of(colorTexture), core_of(depthTexture), core_of(motionTexture), core_of(outputTexture),
                                core_of(normalTexture), core_of(diffuseAlbedoTexture), core_of(specularAlbedoTexture),
                                core_of(roughnessTexture), specularHitDistanceTexture ? core_of(specularHitDistanceTexture) : NULL };
    if (!t.color || !t.depth || !t.motion || !t.output || !t.normals || !t.diffuse || !t.specular || !t.roughness ||
        (specularHitDistanceTexture && !t.hit)) {
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"MetalFX (DLSS RR): a texture is missing or of another device")];
        return;
    }
    if (fence) note("encode", "the fence property is not waited on: the scaler is recorded in order in the command buffer");
    struct nvg_fmx_frame f = { jitterOffsetX, jitterOffsetY, motionVectorScaleX, motionVectorScaleY, preExposure,
                               shouldResetHistory ? 1 : 0, depthReversed ? 1 : 0, exposureTexture ? 1 : 0,
                               (uint32_t)inputWidth, (uint32_t)inputHeight };
    simd_float4x4 w2v = worldToViewMatrix, v2c = viewToClipMatrix;
    memcpy(f.world_to_view, &w2v, sizeof f.world_to_view);
    memcpy(f.view_to_clip, &v2c, sizeof f.view_to_clip);
    for (id<MTLTexture> x in @[ colorTexture, depthTexture, motionTexture, outputTexture, normalTexture, diffuseAlbedoTexture,
                                specularAlbedoTexture, roughnessTexture ]) [cb keep:x];
    if (specularHitDistanceTexture) [cb keep:specularHitDistanceTexture];
    [cb keep:self];
    char why[256];
    if (nvg_fmx_encode_rr(_s, [cb cmd], &f, &t, why, sizeof why))
        [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"MetalFX (DLSS RR): %s", why)];
    shouldResetHistory = NO;
}
@end

/* ==== the factory ==================================================================================================== */
typedef id (*factory_fn)(id, SEL, id) __attribute__((ns_returns_retained));
static factory_fn orig_new;
static BOOL (*orig_supports)(id, SEL, id);
static float (*orig_min)(id, SEL, id);
static float (*orig_max)(id, SEL, id);

static struct nvg_fmx_desc desc_of(MTLFXTemporalScalerDescriptor *d)
{
    struct nvg_fmx_desc x;
    memset(&x, 0, sizeof x);
    x.color_fmt = (uint32_t)d.colorTextureFormat; x.depth_fmt = (uint32_t)d.depthTextureFormat;
    x.motion_fmt = (uint32_t)d.motionTextureFormat; x.output_fmt = (uint32_t)d.outputTextureFormat;
    x.in_w = (uint32_t)d.inputWidth; x.in_h = (uint32_t)d.inputHeight; x.out_w = (uint32_t)d.outputWidth; x.out_h = (uint32_t)d.outputHeight;
    x.auto_exposure = d.autoExposureEnabled ? 1 : 0;
    if ([d respondsToSelector:@selector(isInputContentPropertiesEnabled)] && d.inputContentPropertiesEnabled) {
        x.content_props_enabled = 1; x.content_min_scale = d.inputContentMinScale; x.content_max_scale = d.inputContentMaxScale;
    }
    if (@available(macOS 15.0, *)) {
        if (d.reactiveMaskTextureEnabled) { x.reactive_mask_enabled = 1; x.reactive_fmt = (uint32_t)d.reactiveMaskTextureFormat; }
    }
    return x;
}

static id hook_new(id self, SEL sel, id device) __attribute__((ns_returns_retained));
static id hook_new(id self, SEL sel, id device)
{
    char why[256];
    asked("-newTemporalScalerWithDevice:", device, "asked", NULL);
    if (our_ready(device, why, sizeof why)) {
        MTLFXTemporalScalerDescriptor *d = self;
        struct nvg_fmx_desc x = desc_of(d);
        struct nvg_fmx_scaler *s = nvg_fmx_make([(NVGMTLDevice *)device ngx], &x, 0, probe_mode(), why, sizeof why);
        if (s) {
            NVGMTLLog("MetalFX: temporal scaler %ux%u -> %ux%u served by DLSS", x.in_w, x.in_h, x.out_w, x.out_h);
            return [[NVGMTLDLSSScaler alloc] initWithScaler:s device:device desc:&x];
        }
        note("temporal scaler kept by Apple's MetalFX", why);
    } else if ([device isKindOfClass:[NVGMTLDevice class]]) note("temporal scaler kept by Apple's MetalFX", why);
    return orig_new(self, sel, device);
}
/* MTL4FX: the same scaler, its command buffer unwrapped at encode. Whatever DLSS does not serve goes back to Apple's */
typedef id (*factory4_fn)(id, SEL, id, id) __attribute__((ns_returns_retained));
static factory4_fn orig_new4;
static id hook_new4(id self, SEL sel, id device, id compiler) __attribute__((ns_returns_retained));
static id hook_new4(id self, SEL sel, id device, id compiler)
{
    char why[256];
    asked("-newTemporalScalerWithDevice:compiler:", device, "asked", NULL);
    if (our_ready(device, why, sizeof why)) {
        struct nvg_fmx_desc x = desc_of(self);
        struct nvg_fmx_scaler *s = nvg_fmx_make([(NVGMTLDevice *)device ngx], &x, 0, probe_mode(), why, sizeof why);
        if (s) {
            NVGMTLLog("MetalFX: Metal 4 temporal scaler %ux%u -> %ux%u served by DLSS", x.in_w, x.in_h, x.out_w, x.out_h);
            return [[NVGMTLDLSSScaler alloc] initWithScaler:s device:device desc:&x];
        }
        note("Metal 4 temporal scaler kept by Apple's MetalFX", why);
    }
    return orig_new4(self, sel, device, compiler);
}
/* +supportsMetal4FX: Apple's answers NO without MTLGPUFamilyMetal4; the scaler hook_new4 serves needs Metal 4 enabled only */
static BOOL (*orig_supports4)(id, SEL, id);
static BOOL hook_supports4(id self, SEL sel, id device)
{
    char why[256];
    if (NVGMTLMetal4Enabled() && our_ready(device, why, sizeof why)) { asked("+supportsMetal4FX:", device, "YES (DLSS)", NULL); return YES; }
    return orig_supports4(self, sel, device);
}
static BOOL hook_supports(id self, SEL sel, id device)
{
    char why[256];
    if (our_ready(device, why, sizeof why)) { asked("+supportsDevice:", device, "YES (DLSS)", NULL); return YES; }
    BOOL r = orig_supports(self, sel, device);
    asked("+supportsDevice:", device, r ? "YES (Apple)" : "NO (Apple)", why);
    return r;
}
/* DLSS covers 1x (DLAA) to 2x (Performance's range) at every size the driver answered; a device Apple's MetalFX also
 * supports keeps Apple's wider answer, because a descriptor DLSS cannot plan goes back to Apple's implementation */
static float hook_min(id self, SEL sel, id device)
{
    char why[256];
    if (our_ready(device, why, sizeof why) && !(orig_supports && orig_supports(self, @selector(supportsDevice:), device))) {
        asked("+supportedInputContentMinScaleForDevice:", device, "1.0 (DLSS)", NULL); return 1.0f;
    }
    float r = orig_min(self, sel, device);
    char a[32]; snprintf(a, sizeof a, "%.2f (Apple)", r);
    asked("+supportedInputContentMinScaleForDevice:", device, a, NULL);
    return r;
}
static float hook_max(id self, SEL sel, id device)
{
    char why[256];
    if (our_ready(device, why, sizeof why) && !(orig_supports && orig_supports(self, @selector(supportsDevice:), device))) {
        asked("+supportedInputContentMaxScaleForDevice:", device, "2.0 (DLSS)", NULL); return 2.0f;
    }
    float r = orig_max(self, sel, device);
    char a[32]; snprintf(a, sizeof a, "%.2f (Apple)", r);
    asked("+supportedInputContentMaxScaleForDevice:", device, a, NULL);
    return r;
}

/* ---- the denoised scaler's descriptor, read by selector (macOS 26 MetalFX) ---- */
static NSUInteger get_u(id o, const char *sel)
{
    SEL s = sel_registerName(sel);
    return [o respondsToSelector:s] ? ((NSUInteger (*)(id, SEL))objc_msgSend)(o, s) : 0;
}
static BOOL get_b(id o, const char *sel)
{
    SEL s = sel_registerName(sel);
    return [o respondsToSelector:s] ? ((BOOL (*)(id, SEL))objc_msgSend)(o, s) : NO;
}
static struct nvg_fmx_desc denoised_desc_of(id d)
{
    struct nvg_fmx_desc x;
    memset(&x, 0, sizeof x);
    x.denoised = 1;
    x.color_fmt = (uint32_t)get_u(d, "colorTextureFormat"); x.depth_fmt = (uint32_t)get_u(d, "depthTextureFormat");
    x.motion_fmt = (uint32_t)get_u(d, "motionTextureFormat"); x.output_fmt = (uint32_t)get_u(d, "outputTextureFormat");
    x.normal_fmt = (uint32_t)get_u(d, "normalTextureFormat"); x.diffuse_fmt = (uint32_t)get_u(d, "diffuseAlbedoTextureFormat");
    x.specular_fmt = (uint32_t)get_u(d, "specularAlbedoTextureFormat"); x.roughness_fmt = (uint32_t)get_u(d, "roughnessTextureFormat");
    x.in_w = (uint32_t)get_u(d, "inputWidth"); x.in_h = (uint32_t)get_u(d, "inputHeight");
    x.out_w = (uint32_t)get_u(d, "outputWidth"); x.out_h = (uint32_t)get_u(d, "outputHeight");
    x.auto_exposure = get_b(d, "isAutoExposureEnabled");
    x.reactive_mask_enabled = get_b(d, "isReactiveMaskTextureEnabled");
    if (x.reactive_mask_enabled) x.reactive_fmt = (uint32_t)get_u(d, "reactiveMaskTextureFormat");
    x.hit_enabled = get_b(d, "isSpecularHitDistanceTextureEnabled");
    if (x.hit_enabled) x.hit_fmt = (uint32_t)get_u(d, "specularHitDistanceTextureFormat");
    x.strength_mask_enabled = get_b(d, "isDenoiseStrengthMaskTextureEnabled");
    x.overlay_enabled = get_b(d, "isTransparencyOverlayTextureEnabled");
    return x;
}
static BOOL rr_ready(id device, char *why, size_t why_len)
{
    if (!our_ready(device, why, why_len)) return NO;
    return nvg_fmx_rr_ready([(NVGMTLDevice *)device ngx], probe_mode(), why, why_len) ? YES : NO;
}
static factory_fn orig_rr_new;
static BOOL (*orig_rr_supports)(id, SEL, id);
static float (*orig_rr_min)(id, SEL, id);
static float (*orig_rr_max)(id, SEL, id);

static id hook_rr_new(id self, SEL sel, id device) __attribute__((ns_returns_retained));
static id hook_rr_new(id self, SEL sel, id device)
{
    char why[256];
    asked("-newTemporalDenoisedScalerWithDevice:", device, "asked", NULL);
    if (rr_ready(device, why, sizeof why)) {
        struct nvg_fmx_desc x = denoised_desc_of(self);
        struct nvg_fmx_scaler *s = nvg_fmx_make([(NVGMTLDevice *)device ngx], &x, 0, probe_mode(), why, sizeof why);
        if (s) {
            NVGMTLLog("MetalFX: denoised scaler %ux%u -> %ux%u served by DLSS Ray Reconstruction", x.in_w, x.in_h, x.out_w, x.out_h);
            return [[NVGMTLDLSSDenoisedScaler alloc] initWithScaler:s device:device desc:&x];
        }
        note("denoised scaler kept by Apple's MetalFX", why);
    } else if ([device isKindOfClass:[NVGMTLDevice class]]) note("denoised scaler kept by Apple's MetalFX", why);
    return orig_rr_new(self, sel, device);
}
/* MTL4FX, as above: the same scaler and the same validation (rr_ready) */
static factory4_fn orig_rr_new4;
static id hook_rr_new4(id self, SEL sel, id device, id compiler) __attribute__((ns_returns_retained));
static id hook_rr_new4(id self, SEL sel, id device, id compiler)
{
    char why[256];
    asked("-newTemporalDenoisedScalerWithDevice:compiler:", device, "asked", NULL);
    if (rr_ready(device, why, sizeof why)) {
        struct nvg_fmx_desc x = denoised_desc_of(self);
        struct nvg_fmx_scaler *s = nvg_fmx_make([(NVGMTLDevice *)device ngx], &x, 0, probe_mode(), why, sizeof why);
        if (s) {
            NVGMTLLog("MetalFX: Metal 4 denoised scaler %ux%u -> %ux%u served by DLSS Ray Reconstruction", x.in_w, x.in_h, x.out_w, x.out_h);
            return [[NVGMTLDLSSDenoisedScaler alloc] initWithScaler:s device:device desc:&x];
        }
        note("Metal 4 denoised scaler kept by Apple's MetalFX", why);
    }
    return orig_rr_new4(self, sel, device, compiler);
}
static BOOL hook_rr_supports(id self, SEL sel, id device)
{
    char why[256];
    if (rr_ready(device, why, sizeof why)) { asked("+[denoised] supportsDevice:", device, "YES (DLSS RR)", NULL); return YES; }
    BOOL r = orig_rr_supports(self, sel, device);
    asked("+[denoised] supportsDevice:", device, r ? "YES (Apple)" : "NO (Apple)", why);
    return r;
}
static BOOL (*orig_rr_supports4)(id, SEL, id);
static BOOL hook_rr_supports4(id self, SEL sel, id device)
{
    char why[256];
    if (NVGMTLMetal4Enabled() && rr_ready(device, why, sizeof why)) { asked("+[denoised] supportsMetal4FX:", device, "YES (DLSS RR)", NULL); return YES; }
    return orig_rr_supports4(self, sel, device);
}
static float hook_rr_min(id self, SEL sel, id device)
{
    char why[256];
    if (rr_ready(device, why, sizeof why) && !(orig_rr_supports && orig_rr_supports(self, @selector(supportsDevice:), device))) return 1.0f;
    return orig_rr_min(self, sel, device);
}
static float hook_rr_max(id self, SEL sel, id device)
{
    char why[256];
    if (rr_ready(device, why, sizeof why) && !(orig_rr_supports && orig_rr_supports(self, @selector(supportsDevice:), device))) return 2.0f;
    return orig_rr_max(self, sel, device);
}
/* macOS 26 only: before it MetalFX has no denoised scaler and nothing is hooked */
static void install_denoised(void)
{
    Class c = NSClassFromString(@"MTLFXTemporalDenoisedScalerDescriptor");
    if (!c) return;
    Method mn = class_getInstanceMethod(c, sel_registerName("newTemporalDenoisedScalerWithDevice:"));
    Method ms = class_getClassMethod(c, @selector(supportsDevice:));
    Method mi = class_getClassMethod(c, @selector(supportedInputContentMinScaleForDevice:));
    Method mx = class_getClassMethod(c, @selector(supportedInputContentMaxScaleForDevice:));
    if (!mn || !ms) { NVGMTLLog("MetalFX: MTLFXTemporalDenoisedScalerDescriptor without factory or supportsDevice: (left alone)"); return; }
    for (NSString *name in @[ @"MTLFXTemporalDenoisedScaler", @"MTL4FXTemporalDenoisedScaler" ]) {
        Protocol *p = NSProtocolFromString(name);
        if (p) class_addProtocol([NVGMTLDLSSDenoisedScaler class], p);
    }
    Method s4 = class_getClassMethod(c, NSSelectorFromString(@"supportsMetal4FX:"));
    if (s4) orig_rr_supports4 = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(s4, (IMP)hook_rr_supports4);
    orig_rr_new = (factory_fn)(void *)method_setImplementation(mn, (IMP)hook_rr_new);
    Method m4 = class_getInstanceMethod(c, sel_registerName("newTemporalDenoisedScalerWithDevice:compiler:"));
    if (m4) orig_rr_new4 = (factory4_fn)(void *)method_setImplementation(m4, (IMP)hook_rr_new4);
    orig_rr_supports = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(ms, (IMP)hook_rr_supports);
    if (mi && mx) {
        orig_rr_min = (float (*)(id, SEL, id))(void *)method_setImplementation(mi, (IMP)hook_rr_min);
        orig_rr_max = (float (*)(id, SEL, id))(void *)method_setImplementation(mx, (IMP)hook_rr_max);
    }
    NVGMTLLog("MetalFX: denoised scaler factory routed through NVGMetal (DLSS Ray Reconstruction when validated)");
}

/* ==== the frame interpolator (macOS 26) =============================================================================== */
/* MTLFXFrameInterpolator and MTL4FXFrameInterpolator -> DLSS Frame Generation, over NVGMTLFrameGen.m's interpolator
 * (the property names and units are MetalFX's), validated on the card (H5 and H6, 31-dic: motion right and down, motion
 * scale, both depth conventions, UI held or not). A UI texture the colour holds goes to DLSS-G; one it does not hold (MetalFX's default) is
 * drawn over the generated frame here, as premultiplied alpha, which is what DLSS-G's own UI input takes. */
static id<MTLRenderPipelineState> ui_over(id<MTLDevice> dev, MTLPixelFormat format)
{
    static NSMutableDictionary *cache; static dispatch_once_t once;
    dispatch_once(&once, ^{ cache = [NSMutableDictionary new]; });
    NSString *key = [NSString stringWithFormat:@"%p/%lu", (void *)dev, (unsigned long)format];
    @synchronized (cache) {
        id<MTLRenderPipelineState> p = cache[key];
        if (p) return p;
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
            "struct V { float4 p [[position]]; float2 uv; };\n"
            "vertex V nvg_ui_v(uint i [[vertex_id]]) { float2 q = float2((i << 1) & 2, i & 2); return { float4(q * float2(2, -2) + float2(-1, 1), 0, 1), q }; }\n"
            "fragment float4 nvg_ui_f(V in [[stage_in]], texture2d<float> ui [[texture(0)]]) { constexpr sampler s(filter::linear); return ui.sample(s, in.uv); }\n"
            options:nil error:&err];
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"nvg_ui_v"]; d.fragmentFunction = [lib newFunctionWithName:@"nvg_ui_f"];
        d.colorAttachments[0].pixelFormat = format;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        p = lib ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (p) cache[key] = p; else NVGMTLLog("MetalFX: the UI composition pipeline failed: %s", err.localizedDescription.UTF8String);
        return p;
    }
}
@interface NVGMTLFXInterpolator : NSObject {
    id<NVGFrameInterpolator> _fg;
    NVGMTLDevice *_dev;
}
@property (readwrite, nonatomic, retain) id<MTLTexture> colorTexture, prevColorTexture, depthTexture, motionTexture, outputTexture, uiTexture;
@property (readwrite, nonatomic) float motionVectorScaleX, motionVectorScaleY, jitterOffsetX, jitterOffsetY, deltaTime,
    nearPlane, farPlane, fieldOfView, aspectRatio;
@property (readwrite, nonatomic) BOOL shouldResetHistory;
@property (readwrite, nonatomic, getter=isDepthReversed) BOOL depthReversed;
@property (readwrite, nonatomic, getter=isUITextureComposited, setter=setIsUITextureComposited:) BOOL uiTextureComposited;
@property (readwrite, nonatomic, retain) id<MTLFence> fence;
@property (readonly, nonatomic) MTLPixelFormat colorTextureFormat, depthTextureFormat, motionTextureFormat, outputTextureFormat, uiTextureFormat;
@property (readonly, nonatomic) NSUInteger inputWidth, inputHeight, outputWidth, outputHeight;
@end

@implementation NVGMTLFXInterpolator
@synthesize colorTexture, prevColorTexture, depthTexture, motionTexture, outputTexture, uiTexture = _ui, motionVectorScaleX,
            motionVectorScaleY, jitterOffsetX, jitterOffsetY, deltaTime, nearPlane, farPlane, fieldOfView, aspectRatio,
            shouldResetHistory, depthReversed, uiTextureComposited, fence, colorTextureFormat, depthTextureFormat,
            motionTextureFormat, outputTextureFormat, uiTextureFormat, inputWidth, inputHeight, outputWidth, outputHeight;
- (void)setUITexture:(id<MTLTexture>)t { _ui = t; }
- (instancetype)initWithDevice:(NVGMTLDevice *)dev descriptor:(id)d interpolator:(id<NVGFrameInterpolator>)fg
{
    if (!(self = [super init])) return nil;
    _dev = dev; _fg = fg;
    colorTextureFormat = get_u(d, "colorTextureFormat"); depthTextureFormat = get_u(d, "depthTextureFormat");
    motionTextureFormat = get_u(d, "motionTextureFormat"); outputTextureFormat = get_u(d, "outputTextureFormat");
    uiTextureFormat = get_u(d, "uiTextureFormat");
    inputWidth = get_u(d, "inputWidth"); inputHeight = get_u(d, "inputHeight");
    outputWidth = get_u(d, "outputWidth"); outputHeight = get_u(d, "outputHeight");
    motionVectorScaleX = motionVectorScaleY = 1.0f; depthReversed = YES;
    nearPlane = 0.1f; farPlane = 1000.0f; fieldOfView = 60.0f; aspectRatio = (float)outputWidth / (float)outputHeight;
    return self;
}
- (id<MTLDevice>)device { return _dev; }
- (MTLTextureUsage)colorTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)depthTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)motionTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)uiTextureUsage { return MTLTextureUsageShaderRead; }
- (MTLTextureUsage)outputTextureUsage { return MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget; }
- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    commandBuffer = NVGMTL4InnerCommandBuffer(commandBuffer) ?: commandBuffer;   /* MTL4FXFrameInterpolator's */
    _fg.colorTexture = colorTexture; _fg.prevColorTexture = prevColorTexture; _fg.depthTexture = depthTexture;
    _fg.motionTexture = motionTexture; _fg.outputTexture = outputTexture; _fg.uiTexture = uiTextureComposited ? _ui : nil;
    _fg.motionVectorScaleX = motionVectorScaleX; _fg.motionVectorScaleY = motionVectorScaleY;
    _fg.jitterOffsetX = jitterOffsetX; _fg.jitterOffsetY = jitterOffsetY; _fg.nearPlane = nearPlane; _fg.farPlane = farPlane;
    _fg.fieldOfView = fieldOfView; _fg.aspectRatio = aspectRatio; _fg.depthReversed = depthReversed;
    _fg.shouldResetHistory = shouldResetHistory;
    [_fg encodeToCommandBuffer:commandBuffer];
    shouldResetHistory = NO;
    if (!_ui || uiTextureComposited || !outputTexture) return;
    id<MTLRenderPipelineState> over = (outputTexture.usage & MTLTextureUsageRenderTarget) ? ui_over(_dev, outputTexture.pixelFormat) : nil;
    if (!over) { note("frame interpolator", "the output texture cannot be drawn on: the UI texture is not composed"); return; }
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = outputTexture;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [commandBuffer renderCommandEncoderWithDescriptor:rp];
    [e setRenderPipelineState:over];
    [e setFragmentTexture:_ui atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}
@end

static factory_fn orig_fg_new;
static factory4_fn orig_fg_new4;
static BOOL (*orig_fg_supports)(id, SEL, id);
static BOOL (*orig_fg_supports4)(id, SEL, id);

static BOOL fg_ready(id device)
{
    char why[256];
    return our_ready(device, why, sizeof why) && [(id<NVGMetalDLSSDevice>)device nvg_maxGeneratedFrames] > 0;
}
static id fg_make(id d, id device) __attribute__((ns_returns_retained));
static id fg_make(id d, id device)
{
    if (!fg_ready(device)) return nil;
    id<NVGFrameInterpolator> fg = [(id<NVGMetalDLSSDevice>)device nvg_newFrameInterpolatorWithWidth:get_u(d, "outputWidth")
        height:get_u(d, "outputHeight") inputWidth:get_u(d, "inputWidth") inputHeight:get_u(d, "inputHeight")];
    if (!fg) return nil;
    NVGMTLLog("MetalFX: frame interpolator served by DLSS Frame Generation");
    return [[NVGMTLFXInterpolator alloc] initWithDevice:device descriptor:d interpolator:fg];
}
static id hook_fg_new(id self, SEL sel, id device) __attribute__((ns_returns_retained));
static id hook_fg_new(id self, SEL sel, id device) { return fg_make(self, device) ?: orig_fg_new(self, sel, device); }
static id hook_fg_new4(id self, SEL sel, id device, id compiler) __attribute__((ns_returns_retained));
static id hook_fg_new4(id self, SEL sel, id device, id compiler) { return fg_make(self, device) ?: orig_fg_new4(self, sel, device, compiler); }
static BOOL hook_fg_supports(id self, SEL sel, id device) { return fg_ready(device) || orig_fg_supports(self, sel, device); }
static BOOL hook_fg_supports4(id self, SEL sel, id device)
{
    return (NVGMTLMetal4Enabled() && fg_ready(device)) || orig_fg_supports4(self, sel, device);
}
static void install_interpolator(void)
{
    Class c = NSClassFromString(@"MTLFXFrameInterpolatorDescriptor");
    if (!c) return;
    Method mn = class_getInstanceMethod(c, sel_registerName("newFrameInterpolatorWithDevice:"));
    Method m4 = class_getInstanceMethod(c, sel_registerName("newFrameInterpolatorWithDevice:compiler:"));
    Method ms = class_getClassMethod(c, sel_registerName("supportsDevice:"));
    Method s4 = class_getClassMethod(c, sel_registerName("supportsMetal4FX:"));
    if (!mn || !ms) { NVGMTLLog("MetalFX: MTLFXFrameInterpolatorDescriptor without factory or supportsDevice: (left alone)"); return; }
    for (NSString *name in @[ @"MTLFXFrameInterpolator", @"MTL4FXFrameInterpolator" ]) {
        Protocol *p = NSProtocolFromString(name);
        if (p) class_addProtocol([NVGMTLFXInterpolator class], p);
    }
    orig_fg_new = (factory_fn)(void *)method_setImplementation(mn, (IMP)hook_fg_new);
    if (m4) orig_fg_new4 = (factory4_fn)(void *)method_setImplementation(m4, (IMP)hook_fg_new4);
    orig_fg_supports = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(ms, (IMP)hook_fg_supports);
    if (s4) orig_fg_supports4 = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(s4, (IMP)hook_fg_supports4);
    NVGMTLLog("MetalFX: frame interpolator factory routed through NVGMetal (probe: DLSS Frame Generation)");
}

static _Atomic int installed;
static void install_now(void)
{
    Class c = NSClassFromString(@"MTLFXTemporalScalerDescriptor");
    if (!c || atomic_exchange(&installed, 1)) return;
    Method mn = class_getInstanceMethod(c, @selector(newTemporalScalerWithDevice:));
    Method ms = class_getClassMethod(c, @selector(supportsDevice:));
    Method mi = class_getClassMethod(c, @selector(supportedInputContentMinScaleForDevice:));
    Method mx = class_getClassMethod(c, @selector(supportedInputContentMaxScaleForDevice:));
    if (!mn) { NVGMTLLog("MetalFX: MTLFXTemporalScalerDescriptor has no newTemporalScalerWithDevice: (left alone)"); return; }
    orig_new = (factory_fn)(void *)method_setImplementation(mn, (IMP)hook_new);
    Method m4 = class_getInstanceMethod(c, NSSelectorFromString(@"newTemporalScalerWithDevice:compiler:"));
    if (m4) orig_new4 = (factory4_fn)(void *)method_setImplementation(m4, (IMP)hook_new4);
    Method s4 = class_getClassMethod(c, NSSelectorFromString(@"supportsMetal4FX:"));
    if (s4) orig_supports4 = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(s4, (IMP)hook_supports4);
    Protocol *fx4 = NSProtocolFromString(@"MTL4FXTemporalScaler");
    if (fx4) class_addProtocol([NVGMTLDLSSScaler class], fx4);
    if (ms) orig_supports = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(ms, (IMP)hook_supports);
    if (mi && mx) {
        orig_min = (float (*)(id, SEL, id))(void *)method_setImplementation(mi, (IMP)hook_min);
        orig_max = (float (*)(id, SEL, id))(void *)method_setImplementation(mx, (IMP)hook_max);
    }
    NVGMTLLog("MetalFX: temporal scaler factory routed through NVGMetal (DLSS for NVGMetal devices when ready)");
    install_denoised();
    install_interpolator();
}
static void image_added(const struct mach_header *mh, intptr_t slide)
{
    (void)mh; (void)slide;
    if (!atomic_load(&installed)) install_now();
}

void NVGMTLMetalFXInstall(NVGMTLDevice *device)
{
    static dispatch_once_t once;
    /* no [device ngx] here: NGX starts when the application first asks MetalFX something (our_ready) */
    if (!device.nvgOffersDLSS) { NVGMTLLog("MetalFX: no DLSS on this device: %s", nvg_frontal_ngx_why()); return; }
    dispatch_once(&once, ^{
        install_now();
        if (!atomic_load(&installed)) _dyld_register_func_for_add_image(image_added);   /* MetalFX loaded later */
    });
}
