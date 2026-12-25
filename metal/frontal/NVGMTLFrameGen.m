/*
 * NullMoth NVIDIA driver for macOS
 * Copyright (c) 2026 NullMoth Systems.
 * SPDX-License-Identifier: GPL-3.0-only
 */
/* DLSS Frame Generation and Ray Reconstruction behind NVGMetalDLSS.h. The frame interpolator's history priming comes
 * from the reference driver's NVMTLDLSSFrameInterpolator (plugin/NVMTLMetalFXDLSS.m), put on NVGMetal's NGX bridge. */
#import "NVGMTLInternal.h"
#import "NVGMTLTextures.h"
#import "NVGMetalDLSS.h"
#include "nvg_ngx.h"
#include "nvg_frontal_mfx.h"

static struct nvg_texture *core_of(id<MTLTexture> t) { return [(id)t isKindOfClass:[NVGMTLTexture class]] ? [(NVGMTLTexture *)t core] : NULL; }
static NVGMTLCommandBuffer *ours(id<MTLCommandBuffer> b)
{
    if ([(id)b isKindOfClass:[NVGMTLCommandBuffer class]]) return (NVGMTLCommandBuffer *)b;
    NVGMTLLog("DLSS: the command buffer is another device's: not encoded");
    return nil;
}
static void missing(NVGMTLCommandBuffer *cb, NSString *what)
{
    [cb failEncoding:NVGMTLError(MTLCommandBufferErrorInvalidResource, @"DLSS: %@", what)];
}

/* ==== Frame Generation =============================================================================================== */
@interface NVGMTLFrameInterpolator : NSObject <NVGFrameInterpolator> {
    NVGMTLDevice *_dev;
    struct nvg_ngx_feature *_feature;
    uint32_t _w, _h, _inW, _inH;
    id<MTLTexture> _lastColor;   /* colorTexture of the previous encode: is prevColorTexture already NGX's history? */
    BOOL _haveHistory;
    uint64_t _frame;
}
@end

@implementation NVGMTLFrameInterpolator
@synthesize colorTexture = _colorTexture, prevColorTexture = _prevColorTexture, depthTexture = _depthTexture,
            motionTexture = _motionTexture, outputTexture = _outputTexture, uiTexture = _uiTexture;
@synthesize motionVectorScaleX = _mvX, motionVectorScaleY = _mvY, jitterOffsetX = _jx, jitterOffsetY = _jy,
            nearPlane = _near, farPlane = _far, fieldOfView = _fov, aspectRatio = _aspect;
@synthesize depthReversed = _reversed, shouldResetHistory = _reset, multiFrameCount = _count, multiFrameIndex = _index;

- (instancetype)initWithDevice:(NVGMTLDevice *)dev w:(uint32_t)w h:(uint32_t)h inW:(uint32_t)inW inH:(uint32_t)inH
{
    if (!(self = [super init])) return nil;
    _dev = dev; _w = w; _h = h; _inW = inW; _inH = inH;
    _mvX = _mvY = 1.0f; _reversed = YES; _count = _index = 1;
    _near = 0.1f; _far = 1000.0f; _fov = 60.0f; _aspect = (float)w / (float)h;
    return self;
}
- (void)dealloc { if (_feature) nvg_ngx_feature_release([_dev ngx], _dev.core, _feature); }

- (int)evaluate:(NVGMTLCommandBuffer *)cb args:(struct nvg_ngx_fg_args)a color:(id<MTLTexture>)color reset:(BOOL)reset
{
    struct nvg_ngx_fg_tex t = { core_of(color), core_of(_depthTexture), core_of(_motionTexture), core_of(_outputTexture),
                                _uiTexture ? core_of(_uiTexture) : NULL };
    a.reset = reset;
    [cb keep:color];
    return nvg_ngx_encode_fg([_dev ngx], [cb cmd], &_feature, &a, &t);
}

- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    NVGMTLCommandBuffer *cb = ours(commandBuffer);
    if (!cb) return;
    if (!core_of(_colorTexture) || !core_of(_depthTexture) || !core_of(_motionTexture) || !core_of(_outputTexture) ||
        (_prevColorTexture && !core_of(_prevColorTexture)) || (_uiTexture && !core_of(_uiTexture))) {
        missing(cb, @"frame interpolator: colour, depth, motion and output must be set and be this device's"); return;
    }
    struct nvg_ngx_fg_args a = { .w = _w, .h = _h, .in_w = _inW, .in_h = _inH, .depth_inverted = _reversed != NO,
        .hdr = _colorTexture.pixelFormat == MTLPixelFormatRGBA16Float || _colorTexture.pixelFormat == MTLPixelFormatRG11B10Float,
        .jitter_x = _jx, .jitter_y = _jy, .mv_scale_x = _mvX, .mv_scale_y = _mvY, .near_z = _near, .far_z = _far,
        .fov_y = _fov * (float)M_PI / 180.0f, .aspect = _aspect,
        .multi_count = (uint32_t)_count, .multi_index = (uint32_t)_index };
    if (nvg_fmx_perspective(a.fov_y, _aspect, _near, _far, _reversed, a.view_to_clip, a.clip_to_view)) {
        missing(cb, @"frame interpolator: nearPlane, farPlane, fieldOfView and aspectRatio are not a perspective frustum"); return;
    }
    if (_index == 1) ++_frame;
    a.frame_id = _frame;
    for (id<MTLTexture> x in @[ _depthTexture, _motionTexture, _outputTexture ]) [cb keep:x];
    if (_uiTexture) [cb keep:_uiTexture];
    [cb keep:self];   /* the NGX feature outlives this encode until the GPU is done */

    int rc = 0;
    /* Prime NGX's history with the previous real frame when it has not already seen it as the last encode's colour. */
    BOOL reset = _reset;   /* a scene cut: the current frame alone starts the history */
    if (_index == 1) {
        if (!reset && _prevColorTexture && (!_haveHistory || (id)_prevColorTexture != (id)_lastColor))
            rc = [self evaluate:cb args:a color:_prevColorTexture reset:!_haveHistory];
        else if (!reset && !_haveHistory) reset = YES;   /* no previous frame at all */
    } else reset = NO;
    if (!rc) rc = [self evaluate:cb args:a color:_colorTexture reset:reset];
    if (rc) { _haveHistory = NO; return; }   /* the command buffer carries the error */
    _haveHistory = YES; _lastColor = _colorTexture; _reset = NO;
}
@end

/* ==== Ray Reconstruction ============================================================================================= */
@interface NVGMTLDenoisedScaler : NSObject <NVGDenoisedScaler> {
    NVGMTLDevice *_dev;
    struct nvg_ngx_feature *_feature;
    uint32_t _inW, _inH, _outW, _outH;
    int _pq;
}
@end

@implementation NVGMTLDenoisedScaler
@synthesize colorTexture = _color, depthTexture = _depth, motionTexture = _motion, outputTexture = _output,
            normalTexture = _normal, diffuseAlbedoTexture = _diffuse, specularAlbedoTexture = _specular,
            roughnessTexture = _roughness, specularHitDistanceTexture = _hit;
@synthesize motionVectorScaleX = _mvX, motionVectorScaleY = _mvY, jitterOffsetX = _jx, jitterOffsetY = _jy,
            preExposure = _pre, shouldResetHistory = _reset, hardwareDepth = _hw, worldToViewMatrix = _w2v,
            viewToClipMatrix = _v2c;

- (instancetype)initWithDevice:(NVGMTLDevice *)dev inW:(uint32_t)inW inH:(uint32_t)inH outW:(uint32_t)outW outH:(uint32_t)outH pq:(int)pq
{
    if (!(self = [super init])) return nil;
    _dev = dev; _inW = inW; _inH = inH; _outW = outW; _outH = outH; _pq = pq;
    _mvX = _mvY = _pre = 1.0f; _w2v = _v2c = matrix_identity_float4x4;
    return self;
}
- (void)dealloc { if (_feature) nvg_ngx_feature_release([_dev ngx], _dev.core, _feature); }

- (void)encodeToCommandBuffer:(id<MTLCommandBuffer>)commandBuffer
{
    NVGMTLCommandBuffer *cb = ours(commandBuffer);
    if (!cb) return;
    struct nvg_ngx_rr_tex t = { core_of(_color), core_of(_depth), core_of(_motion), core_of(_output), core_of(_normal),
                                core_of(_diffuse), core_of(_specular), core_of(_roughness), _hit ? core_of(_hit) : NULL };
    if (!t.color || !t.depth || !t.motion || !t.output || !t.normals || !t.diffuse || !t.specular || !t.roughness || (_hit && !t.hit)) {
        missing(cb, @"denoised scaler: a texture is missing or of another device"); return;
    }
    /* RGB9E5/R11G11B10 and RGBA16F colour is HDR (flag IsHDR, 1 << 0); motion vectors at input size (MVLowRes, 1 << 1) */
    uint32_t flags = 1u << 1;
    if (_color.pixelFormat == MTLPixelFormatRGBA16Float || _color.pixelFormat == MTLPixelFormatRG11B10Float) flags |= 1u << 0;
    struct nvg_ngx_rr_args a = { .in_w = _inW, .in_h = _inH, .out_w = _outW, .out_h = _outH, .pq = _pq, .flags = flags,
        .hw_depth = _hw != NO, .jitter_x = _jx, .jitter_y = _jy, .mv_scale_x = _mvX, .mv_scale_y = _mvY, .pre_exposure = _pre,
        .reset = _reset != NO };
    /* simd's columns with M * v are DLSS's rows with v * M: the same 16 floats */
    memcpy(a.world_to_view, &_w2v, sizeof a.world_to_view);
    memcpy(a.view_to_clip, &_v2c, sizeof a.view_to_clip);
    for (id<MTLTexture> x in @[ _color, _depth, _motion, _output, _normal, _diffuse, _specular, _roughness ]) [cb keep:x];
    if (_hit) [cb keep:_hit];
    [cb keep:self];
    if (!nvg_ngx_encode_rr([_dev ngx], [cb cmd], &_feature, &a, &t)) _reset = NO;
}
@end

/* ==== the device's entry ============================================================================================= */
@implementation NVGMTLDevice (DLSS)
- (NSUInteger)nvg_maxGeneratedFrames
{
    uint32_t m = 0;
    return [self ngx] && nvg_ngx_fg_available([self ngx], &m) ? (m ? m : 1) : 0;
}
- (id<NVGFrameInterpolator>)nvg_newFrameInterpolatorWithWidth:(NSUInteger)width height:(NSUInteger)height
                                                   inputWidth:(NSUInteger)inW inputHeight:(NSUInteger)inH
{
    if (![self nvg_maxGeneratedFrames] || !width || !height || !inW || !inH || inW > width || inH > height) {
        NVGMTLLog("DLSS: no frame interpolator %lux%lu (depth/motion %lux%lu)", (unsigned long)width, (unsigned long)height,
                  (unsigned long)inW, (unsigned long)inH);
        return nil;
    }
    return [[NVGMTLFrameInterpolator alloc] initWithDevice:self w:(uint32_t)width h:(uint32_t)height inW:(uint32_t)inW inH:(uint32_t)inH];
}
- (id<NVGDenoisedScaler>)nvg_newDenoisedScalerWithInputWidth:(NSUInteger)inW inputHeight:(NSUInteger)inH
                                                outputWidth:(NSUInteger)outW outputHeight:(NSUInteger)outH
{
    struct nvg_ngx_answers a;
    if (![self ngx] || nvg_ngx_caps([self ngx], (uint32_t)outW, (uint32_t)outH, &a) || !a.rr_available) {
        NVGMTLLog("DLSS: Ray Reconstruction is not available"); return nil;
    }
    int pq = inW == outW && inH == outH ? 5 /* DLAA */ : -1;
    for (int i = 0; pq < 0 && i < 4; i++)
        if (a.rr[i].present && inW >= a.rr[i].min_w && inW <= a.rr[i].max_w && inH >= a.rr[i].min_h && inH <= a.rr[i].max_h) pq = i;
    if (pq < 0) {
        NVGMTLLog("DLSS: no Ray Reconstruction mode for %lux%lu -> %lux%lu", (unsigned long)inW, (unsigned long)inH,
                  (unsigned long)outW, (unsigned long)outH);
        return nil;
    }
    return [[NVGMTLDenoisedScaler alloc] initWithDevice:self inW:(uint32_t)inW inH:(uint32_t)inH outW:(uint32_t)outW outH:(uint32_t)outH pq:pq];
}
@end
