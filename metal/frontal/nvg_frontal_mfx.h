/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: MetalFX temporal scaler -> DLSS SR/DLAA, denoised scaler -> DLSS RR, the C side (nvg_mfx.h decides, nvg_ngx.h runs). The
 * Objective-C (NVGMTLMetalFX.m) cannot include nvg_mfx.h next to nvg_device.h (each has a struct nvg_region), so it
 * speaks to this header only. */
#ifndef NVG_FRONTAL_MFX_H
#define NVG_FRONTAL_MFX_H
#include <stddef.h>
#include <stdint.h>

struct nvg_ngx;
struct nvg_cmd;
struct nvg_device;
struct nvg_ngx_frame_tex;
struct nvg_fmx_scaler;

/* MTLFXTemporalScalerDescriptor, as the app set it (MTLPixelFormat values) */
struct nvg_fmx_desc {
    uint32_t color_fmt, depth_fmt, motion_fmt, output_fmt, reactive_fmt;
    uint32_t in_w, in_h, out_w, out_h;
    uint8_t auto_exposure, content_props_enabled, reactive_mask_enabled;
    float content_min_scale, content_max_scale;
    /* MTLFXTemporalDenoisedScalerDescriptor (macOS 26) only: denoised = 1 plans DLSS Ray Reconstruction */
    uint8_t denoised, hit_enabled, strength_mask_enabled, overlay_enabled;
    uint32_t normal_fmt, diffuse_fmt, specular_fmt, roughness_fmt, hit_fmt;
};
/* one encode's scaler properties */
struct nvg_fmx_frame {
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure;
    uint8_t reset, depth_reversed, has_exposure_texture;
    uint32_t content_w, content_h;
    float world_to_view[16], view_to_clip[16];   /* denoised only: simd_float4x4 as it lies in memory */
};
struct nvg_ngx_rr_tex;
/* 1 when DLSS can serve temporal scalers on this device now: NGX started, SR available, conventions validated (or the
 * MetalFX probe measuring a hypothesis: probe = 1). why says otherwise. */
int nvg_fmx_ready(struct nvg_ngx *n, int probe, char *why, size_t why_len);
/* the same for denoised scalers: also RR available and validated on the card (H4) */
int nvg_fmx_rr_ready(struct nvg_ngx *n, int probe, char *why, size_t why_len);
/* A DLSS scaler for the descriptor (Ray Reconstruction when d->denoised), or NULL with nvg_mfx's verdict and reason (the caller keeps Apple's MetalFX).
 * depth_reversed is the scaler's property at creation (a change later makes a new NGX feature). */
struct nvg_fmx_scaler *nvg_fmx_make(struct nvg_ngx *n, const struct nvg_fmx_desc *d, int depth_reversed, int probe,
                                    char *why, size_t why_len);
/* One encode. 0, or -1 with why (the command buffer is failed with it by the caller, unless nvg-core did already). */
int nvg_fmx_encode(struct nvg_fmx_scaler *s, struct nvg_cmd *c, const struct nvg_fmx_frame *f, const struct nvg_ngx_frame_tex *t,
                   char *why, size_t why_len);
/* One encode of a denoised scaler (made with d->denoised = 1), as nvg_fmx_encode. */
int nvg_fmx_encode_rr(struct nvg_fmx_scaler *s, struct nvg_cmd *c, const struct nvg_fmx_frame *f, const struct nvg_ngx_rr_tex *t,
                      char *why, size_t why_len);
/* nvg_mfx_perspective, for the frame interpolator (which cannot include nvg_mfx.h) */
int nvg_fmx_perspective(float fov_y_rad, float aspect, float n, float f, int reversed, float m[16], float inv[16]);
void nvg_fmx_free(struct nvg_fmx_scaler *s, struct nvg_device *d);
#endif
