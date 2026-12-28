/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: NGX (DLSS) on an NVGMetal device, the GPU half of the MetalFX -> NGX bridge (metal/docs/13). nvg_mfx.h
 * decides what a MetalFX descriptor and each encode become; this file runs it: NVIDIA's own NGX core and DLSS snippets,
 * reached through xnu-nvg's guest module libnvg_ngx_probe.so (API v3, native/ngx/v2/nvg_ngx_probe.h) in the process's one
 * ELF runtime, on the device's own VkDevice and the app's own images. Nothing is emulated: a missing module, extension,
 * feature or answer is an error with its reason, and the caller then keeps Apple's MetalFX.
 *
 * Order: nvg_ngx_load (before the device: NGX's device extensions go into nvg_device_info), nvg_device_create,
 * nvg_ngx_start, then nvg_ngx_caps per output size and one nvg_ngx_feature per scaler. Thread safety: every call may come
 * from any thread (the guest module serialises its own calls). */
#ifndef NVG_NGX_H
#define NVG_NGX_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>

struct nvg_ngx;
struct nvg_ngx_feature;
struct nvg_device;
struct nvg_cmd;
struct nvg_texture;

typedef void *(*nvg_ngx_dlopen_fn)(const char *name);
typedef void *(*nvg_ngx_dlsym_fn)(void *handle, const char *name);

/* The guest module through the runtime's guest dlopen/dlsym (nvg_backend_guest_dlopen_v1). NULL with why. */
struct nvg_ngx *nvg_ngx_load(nvg_ngx_dlopen_fn dlopen_fn, nvg_ngx_dlsym_fn dlsym_fn, char *why, size_t why_len);
/* Frees the handle (not NGX's process-wide state, which stays with the guest module). */
void nvg_ngx_free(struct nvg_ngx *n);
/* NGX's device extensions (NVSDK_NGX_VULKAN_RequiredExtensions), valid for the module's life. 0 or -1. */
int nvg_ngx_device_extensions(struct nvg_ngx *n, const char *const **exts, uint32_t *count);
/* NVSDK_NGX_VULKAN_Init on the device (caps.ngx must be 1). app_dir: NGX's writable data directory; snippet_dir: where
 * the DLSS snippets are (the runtime's vendor directory). 0, or -1 with why. */
/* 1 once nvg_ngx_start ran on a device (its features live on that VkDevice: B5 cannot move them) */
int nvg_ngx_started(const struct nvg_ngx *n);
int nvg_ngx_start(struct nvg_ngx *n, struct nvg_device *d, PFN_vkGetInstanceProcAddr gipa, const char *app_dir,
                  const char *snippet_dir, char *why, size_t why_len);
/* NGX's answers for one output size, verbatim (the same fields as nvg_mfx.h's struct nvg_mfx_ngx_caps, which this
 * header cannot include: nvg_core.h and nvg_device.h each have a struct nvg_region). */
struct nvg_ngx_mode { uint8_t present; uint32_t opt_w, opt_h, min_w, min_h, max_w, max_h; };
struct nvg_ngx_answers {
    uint32_t out_w, out_h;
    struct nvg_ngx_mode sr[6], rr[6];             /* by NVSDK_NGX_PerfQuality_Value */
    uint8_t sr_available, rr_available;
    int jitter_sign;                              /* nvg_ngx_conventions */
    uint8_t conventions_validated;                /* SR/DLAA: H1 (jitter sign) and H2 (IsHDR) measured on the card */
    uint8_t mask_validated, rr_validated;         /* H3 (reactive mask -> BiasCurrentColorMask), H4 (RR, hardware depth) */
};
/* 0, or -1 when NGX has not started. */
int nvg_ngx_caps(struct nvg_ngx *n, uint32_t out_w, uint32_t out_h, struct nvg_ngx_answers *a);
/* The conventions measured on the card for this driver (metal/docs/13 §6): validated 0 until H1-H6 pass; the
 * MetalFX probe alone may ask for a hypothesis (probe = 1 and NVGMETAL_MFX_PROBE_JITTER=+1/-1) to measure it. */
void nvg_ngx_conventions(struct nvg_ngx_answers *a, int probe);

/* The inputs of one encode: the app's textures (exposure and bias may be NULL). */
struct nvg_ngx_frame_tex {
    struct nvg_texture *color, *depth, *motion, *output, *exposure, *bias;
};
/* One DLSS SR/DLAA evaluate in c (outside any encoder), the feature made on the first call. The textures are moved to
 * GENERAL with the hazard tracker (inputs read, output written, compute stage); nvg-core's state of the current
 * VkCommandBuffer is dropped afterwards (the next recording starts a new part). 0, or -1 with the reason in the command
 * buffer (MTLCommandBufferStatusError). */
/* nvg_mfx_plan_scaler's create parameters and nvg_mfx_eval_scaler's evaluate parameters, copied */
struct nvg_ngx_sr_args {
    uint32_t in_w, in_h, out_w, out_h; int pq; uint32_t flags; uint8_t bias_mask;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure, exposure_scale;
    uint32_t subrect_w, subrect_h; int reset; uint8_t use_exposure_texture;
};
int nvg_ngx_encode_sr(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_sr_args *a,
                      const struct nvg_ngx_frame_tex *t);
/* DLSS Ray Reconstruction (hit may be NULL) and Frame Generation (ui may be NULL). There is no MetalFX API for either
 * before macOS 26: only NVGMetal's own entry (NVGMetalDLSS.h) reaches them. Matrices are row-major, v * M. */
struct nvg_ngx_rr_tex { struct nvg_texture *color, *depth, *motion, *output, *normals, *diffuse, *specular, *roughness, *hit; };
struct nvg_ngx_rr_args {
    uint32_t in_w, in_h, out_w, out_h; int pq; uint32_t flags; uint8_t hw_depth;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure; int reset;
    float world_to_view[16], view_to_clip[16];
};
int nvg_ngx_encode_rr(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_rr_args *a,
                      const struct nvg_ngx_rr_tex *t);
struct nvg_ngx_fg_tex { struct nvg_texture *color, *depth, *motion, *output, *ui; };
struct nvg_ngx_fg_args {
    uint32_t w, h, in_w, in_h; uint8_t hdr, depth_inverted; int reset;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, near_z, far_z, fov_y, aspect;
    float view_to_clip[16], clip_to_view[16];
    uint32_t multi_count, multi_index; uint64_t frame_id;
};
/* 1 when the guest module and NGX offer DLSS-G; multi_max: generated frames per pair at most. */
int nvg_ngx_fg_available(struct nvg_ngx *n, uint32_t *multi_max);
int nvg_ngx_encode_fg(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_fg_args *a,
                      const struct nvg_ngx_fg_tex *t);
/* After the GPU is done with everything the device was given so far. */
void nvg_ngx_feature_release(struct nvg_ngx *n, struct nvg_device *d, struct nvg_ngx_feature *f);
#endif
