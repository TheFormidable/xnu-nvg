/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: the MetalFX -> NGX bridge of NVGMetal, as pure translation (2508c38b:docs/historico/diseno/13-puente-metalfx-ngx.md).
 *
 * MetalFX (macOS 26 SDK) creates its effects from descriptors and runs them with its own shaders through the public
 * Metal API; it calls no device SPI. NVGMetal can therefore offer NGX only by answering the descriptor factories with
 * its own object that conforms to the public protocol, and only when NGX can do exactly what the descriptor asks:
 *
 *   MTLFXTemporalScaler          -> DLSS Super Resolution, or DLAA when input size == output size
 *   MTLFXTemporalDenoisedScaler  -> DLSS Ray Reconstruction (DLSS-D)
 *   MTLFXFrameInterpolator       -> DLSS Frame Generation (DLSS-G), one generated frame per encode (2x, never MFG)
 *
 * This file decides, before any GPU work: is the descriptor something NGX can do on this device, with which create
 * parameters; and, per encode, which evaluate parameters. Anything else is a verdict with its reason, and the
 * Objective-C layer then hands the descriptor back to Apple's implementation. Nothing here is measured: the NGX
 * answers (optimal settings, availability) come from the driver at run time in struct nvg_mfx_ngx_caps, and the two
 * conventions this file cannot know from headers (jitter sign, matrix use by DLSS-G) stay unvalidated until the card
 * shows them (caps.conventions_validated). Until then every plan is NVG_PENDING: complete, inspectable, and off.
 *
 * NGX values below are those of NVIDIA's DLSS SDK (nvsdk_ngx_defs.h / nvsdk_ngx_defs_dlssd.h, NVIDIA's proprietary licence), the ones the
 * validated probe passes (native/ngx/v2/nvg_ngx_probe.cpp). Pure C11, no Vulkan, NGX or Objective-C dependency. */
#ifndef NVG_MFX_H
#define NVG_MFX_H
#include "nvg_core.h"

/* NVSDK_NGX_PerfQuality_Value */
enum { NVG_NGX_PQ_MAX_PERF = 0, NVG_NGX_PQ_BALANCED = 1, NVG_NGX_PQ_MAX_QUALITY = 2, NVG_NGX_PQ_ULTRA_PERFORMANCE = 3,
       NVG_NGX_PQ_ULTRA_QUALITY = 4, NVG_NGX_PQ_DLAA = 5, NVG_NGX_PQ_COUNT = 6 };
/* NVSDK_NGX_DLSS_Feature_Flags */
enum { NVG_NGX_DLSS_IS_HDR = 1u << 0, NVG_NGX_DLSS_MV_LOW_RES = 1u << 1, NVG_NGX_DLSS_MV_JITTERED = 1u << 2,
       NVG_NGX_DLSS_DEPTH_INVERTED = 1u << 3, NVG_NGX_DLSS_DO_SHARPENING = 1u << 5, NVG_NGX_DLSS_AUTO_EXPOSURE = 1u << 6 };
/* NVSDK_NGX_DLSS_Roughness_Mode, _Depth_Type, _Denoise_Mode */
enum { NVG_NGX_ROUGHNESS_UNPACKED = 0, NVG_NGX_ROUGHNESS_PACKED = 1 };
enum { NVG_NGX_DEPTH_LINEAR = 0, NVG_NGX_DEPTH_HW = 1 };
enum { NVG_NGX_DENOISE_OFF = 0, NVG_NGX_DENOISE_DL_UNIFIED = 1 };

enum nvg_mfx_feature { NVG_MFX_NGX_SR = 1, NVG_MFX_NGX_RR = 2, NVG_MFX_NGX_FG = 3 };

/* What NGX answered on this device. One table per output size: the Objective-C layer queries
 * NGX_DLSS_GET_OPTIMAL_SETTINGS for the descriptor's output size and each PerfQuality value, and copies the answers
 * verbatim. present = 0 for a mode whose query failed or returned a 0x0 render size (UltraQuality on 620.70.06). */
struct nvg_mfx_ngx_mode { uint8_t present; uint32_t opt_w, opt_h, min_w, min_h, max_w, max_h; };
struct nvg_mfx_ngx_caps {
    uint32_t out_w, out_h;                        /* the output size the modes were queried for */
    struct nvg_mfx_ngx_mode sr[NVG_NGX_PQ_COUNT]; /* DLSS SR/DLAA, by PerfQuality value */
    struct nvg_mfx_ngx_mode rr[NVG_NGX_PQ_COUNT]; /* DLSS RR (NGX_DLSSD_GET_OPTIMAL_SETTINGS) */
    uint8_t sr_available, rr_available, fg_available;   /* *_Available == 1 and *_FeatureInitResult success */
    uint32_t fg_multi_frame_max;                  /* NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, informative only */
    int jitter_sign;                              /* +1 or -1: MetalFX jitterOffset -> NGX InJitterOffset */
    uint8_t conventions_validated;                /* SR/DLAA: set only after the card round of metal/docs/13 §6 (H1, H2) */
    uint8_t mask_validated, rr_validated;         /* H3 and H4: a reactive mask and RR stay NVG_PENDING until measured */
    uint8_t fg_validated;                         /* H5 and H6: not measured (no MetalFX interpolator before macOS 26) */
};

/* ---------------- MTLFXTemporalScaler / MTLFXTemporalDenoisedScaler -> DLSS SR / DLAA / RR ---------------- */

/* The descriptor fields that matter, as the app set them (MTLPixelFormat values; 0 = not set). */
struct nvg_mfx_scaler_desc {
    uint32_t color_fmt, depth_fmt, motion_fmt, output_fmt;
    uint32_t in_w, in_h, out_w, out_h;
    uint8_t auto_exposure, depth_reversed;
    uint8_t content_props_enabled;                /* inputContentPropertiesEnabled */
    float content_min_scale, content_max_scale;   /* inputContentMin/MaxScale: output / input content, per axis */
    uint8_t reactive_mask_enabled; uint32_t reactive_fmt;
    /* MTLFXTemporalDenoisedScalerDescriptor only (denoised = 1) */
    uint8_t denoised;
    uint32_t normal_fmt, diffuse_albedo_fmt, specular_albedo_fmt, roughness_fmt;
    uint8_t specular_hit_distance_enabled, denoise_strength_mask_enabled, transparency_overlay_enabled;
    uint32_t specular_hit_distance_fmt;
};

/* NVSDK_NGX_DLSS_Create_Params (SR) or NVSDK_NGX_DLSSD_Create_Params (RR). */
struct nvg_mfx_dlss_plan {
    struct nvg_check check;
    enum nvg_mfx_feature feature;
    int pq;
    uint32_t flags;
    uint32_t in_w, in_h, out_w, out_h;            /* InWidth/InHeight = the descriptor's input (maximum) size */
    uint32_t content_min_w, content_min_h;        /* the smallest render subrect the descriptor allows */
    int roughness_mode, depth_type, denoise_mode; /* RR only */
    uint8_t bias_mask;                            /* reactive mask -> pInBiasCurrentColorMask (hypothesis, §5) */
};
struct nvg_mfx_dlss_plan nvg_mfx_plan_scaler(const struct nvg_mfx_scaler_desc *d, const struct nvg_mfx_ngx_caps *caps);

/* Per encode: the MTLFXTemporalScaler / DenoisedScaler properties. */
struct nvg_mfx_scaler_frame {
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure;
    uint8_t reset;
    uint32_t content_w, content_h;                /* inputContentWidth/Height (== input size when not enabled) */
    uint8_t has_exposure_texture;
    /* denoised only: simd_float4x4 as it lies in memory (column-major, M * v); see nvg_mfx_matrix_from_simd */
    float world_to_view[16], view_to_clip[16];
};
struct nvg_mfx_dlss_eval {
    struct nvg_check check;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure, exposure_scale;
    int reset;
    uint32_t subrect_w, subrect_h;                /* InRenderSubrectDimensions */
    uint8_t use_exposure_texture;                 /* pInExposureTexture; ignored by DLSS with AutoExposure */
    float world_to_view[16], view_to_clip[16];    /* RR: row-major, v * M, as DLSS takes them */
};
struct nvg_mfx_dlss_eval nvg_mfx_eval_scaler(const struct nvg_mfx_dlss_plan *p, const struct nvg_mfx_scaler_frame *f,
                                             const struct nvg_mfx_ngx_caps *caps);

/* ---------------- MTLFXFrameInterpolator -> DLSS-G ---------------- */

struct nvg_mfx_fi_desc {
    uint32_t color_fmt, depth_fmt, motion_fmt, output_fmt, ui_fmt;
    uint32_t in_w, in_h;                          /* motion and depth size */
    uint32_t out_w, out_h;                        /* color and output size */
    uint8_t has_scaler;                           /* the descriptor names an MTLFXFrameInterpolatableScaler */
};
enum nvg_mfx_ui { NVG_MFX_UI_NONE = 0, NVG_MFX_UI_IN_BACKBUFFER = 1, NVG_MFX_UI_COMPOSE = 2 };
struct nvg_mfx_fg_plan {
    struct nvg_check check;
    uint32_t width, height, internal_w, internal_h; /* DLSSG Width/Height, InternalWidth/Height */
    uint32_t backbuffer_vk_format;                /* DLSSG BackbufferFormat */
    uint32_t multi_frame_count;                   /* always 1: MetalFX asks for one frame per encode */
    uint8_t color_hdr;
};
struct nvg_mfx_fg_plan nvg_mfx_plan_fi(const struct nvg_mfx_fi_desc *d, const struct nvg_mfx_ngx_caps *caps);

struct nvg_mfx_fi_frame {
    float fov_deg, aspect, near_plane, far_plane, delta_time_s;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y;
    uint8_t depth_reversed, reset, has_ui, ui_composited;
};
struct nvg_mfx_fg_eval {
    struct nvg_check check;
    float view_to_clip[16], clip_to_view[16];     /* row-major, v * M (the probe's convention) */
    float clip_to_prev_clip[16], prev_clip_to_clip[16], clip_to_lens_clip[16]; /* identity: MetalFX gives no camera motion */
    float fov_rad, aspect, near_plane, far_plane, jitter_x, jitter_y, mv_scale_x, mv_scale_y;
    uint32_t depth_inverted, camera_motion_included, reset, color_hdr, multi_frame_count, multi_frame_index;
    uint64_t frame_id;                            /* BackbufferFrameID: the caller's counter, +1 per real frame */
    enum nvg_mfx_ui ui;
};
struct nvg_mfx_fg_eval nvg_mfx_eval_fi(const struct nvg_mfx_fg_plan *p, const struct nvg_mfx_fi_frame *f,
                                       uint64_t frame_id, const struct nvg_mfx_ngx_caps *caps);

/* ---------------- helpers (exported for the tests) ---------------- */
/* Picks the PerfQuality mode for an input size: DLAA when in == out, otherwise the present mode whose
 * [min, max] holds the whole content range and whose optimal size is closest to the input size. -1: none. */
int nvg_mfx_pick_mode(const struct nvg_mfx_ngx_mode modes[NVG_NGX_PQ_COUNT], uint32_t in_w, uint32_t in_h,
                      uint32_t min_w, uint32_t min_h, uint32_t out_w, uint32_t out_h);
/* simd_float4x4 memory (columns, M * v) to DLSS's row-major v * M: the same 16 floats (metal/docs/13 §4). */
void nvg_mfx_matrix_from_simd(const float simd[16], float dlss[16]);
/* Perspective view-to-clip, Metal/D3D clip space (z in [0, 1], reversed when asked), row-major v * M, and its inverse. */
int nvg_mfx_perspective(float fov_y_rad, float aspect, float n, float f, int reversed, float m[16], float inv[16]);

#endif
