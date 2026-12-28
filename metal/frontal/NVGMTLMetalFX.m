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
 * Reconstruction) and the frame interpolator have no MetalFX API before macOS 26: NVGMetalDLSS.h (NVGMTLFrameGen.m). */
#import "NVGMTLInternal.h"
#import "NVGMTLTextures.h"
#import "NVGMTLMetal4.h"
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
#import <objc/message.h>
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
    if (ms) orig_supports = (BOOL (*)(id, SEL, id))(void *)method_setImplementation(ms, (IMP)hook_supports);
    if (mi && mx) {
        orig_min = (float (*)(id, SEL, id))(void *)method_setImplementation(mi, (IMP)hook_min);
        orig_max = (float (*)(id, SEL, id))(void *)method_setImplementation(mx, (IMP)hook_max);
    }
    NVGMTLLog("MetalFX: temporal scaler factory routed through NVGMetal (DLSS for NVGMetal devices when ready)");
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
