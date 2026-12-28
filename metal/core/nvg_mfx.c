/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: MetalFX -> NGX translation (nvg_mfx.h, 2508c38b:docs/historico/diseno/13-puente-metalfx-ngx.md). */
#include "nvg_mfx.h"
#include <math.h>
#include <string.h>

static struct nvg_check verdict(enum nvg_verdict v, const char *why) { struct nvg_check c = { v, why }; return c; }

static int is_float_color(uint32_t mtl)
{
    switch (mtl) {
    case 92: case 93: case 115: case 125: return 1;   /* RG11B10Float, RGB9E5Float, RGBA16Float, RGBA32Float */
    default: return 0;
    }
}
static int is_motion(uint32_t mtl) { return mtl == 65 || mtl == 105; }   /* RG16Float, RG32Float */
static int is_depth(uint32_t mtl)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    if (!f || !f->vk || !(f->vk_features & NVG_VK_SAMPLED)) return 0;
    return (f->flags & NVG_FMT_HAS_DEPTH) || mtl == 55 || mtl == 25;   /* or a linear depth in R32Float / R16Float */
}
static int sampled(uint32_t mtl)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    return f && f->vk && (f->vk_features & NVG_VK_SAMPLED);
}
static int storage(uint32_t mtl)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    return f && f->vk && (f->vk_features & NVG_VK_STORAGE);
}
static uint32_t ceil_div_scale(uint32_t out, float scale) { return (uint32_t)ceilf((float)out / scale - 1e-4f); }

int nvg_mfx_pick_mode(const struct nvg_mfx_ngx_mode modes[NVG_NGX_PQ_COUNT], uint32_t in_w, uint32_t in_h,
                      uint32_t min_w, uint32_t min_h, uint32_t out_w, uint32_t out_h)
{
    if (!in_w || !in_h || min_w > in_w || min_h > in_h) return -1;
    if (in_w == out_w && in_h == out_h) {
        const struct nvg_mfx_ngx_mode *m = &modes[NVG_NGX_PQ_DLAA];
        return m->present && min_w >= m->min_w && min_h >= m->min_h && in_w <= m->max_w && in_h <= m->max_h
                   ? NVG_NGX_PQ_DLAA : -1;
    }
    int best = -1;
    uint64_t best_d = UINT64_MAX;
    for (int pq = 0; pq < NVG_NGX_PQ_COUNT; pq++) {
        const struct nvg_mfx_ngx_mode *m = &modes[pq];
        if (pq == NVG_NGX_PQ_DLAA || !m->present || !m->opt_w || !m->opt_h) continue;
        if (min_w < m->min_w || min_h < m->min_h || in_w > m->max_w || in_h > m->max_h) continue;
        uint64_t d = (uint64_t)(m->opt_w > in_w ? m->opt_w - in_w : in_w - m->opt_w) +
                     (uint64_t)(m->opt_h > in_h ? m->opt_h - in_h : in_h - m->opt_h);
        if (d < best_d) { best_d = d; best = pq; }
    }
    return best;
}

struct nvg_mfx_dlss_plan nvg_mfx_plan_scaler(const struct nvg_mfx_scaler_desc *d, const struct nvg_mfx_ngx_caps *caps)
{
    struct nvg_mfx_dlss_plan p;
    memset(&p, 0, sizeof p);
    p.pq = -1;
    if (!d || !caps) { p.check = verdict(NVG_INVALID, "no descriptor or no NGX caps"); return p; }
    p.feature = d->denoised ? NVG_MFX_NGX_RR : NVG_MFX_NGX_SR;
    p.in_w = d->in_w; p.in_h = d->in_h; p.out_w = d->out_w; p.out_h = d->out_h;
    if (!d->in_w || !d->in_h || !d->out_w || !d->out_h)
        { p.check = verdict(NVG_INVALID, "input and output sizes must be set"); return p; }
    if (d->out_w < d->in_w || d->out_h < d->in_h)
        { p.check = verdict(NVG_INVALID, "a temporal scaler's output cannot be smaller than its input"); return p; }
    if (!d->color_fmt || !d->depth_fmt || !d->motion_fmt || !d->output_fmt)
        { p.check = verdict(NVG_INVALID, "color, depth, motion and output formats must be set"); return p; }
    if (d->denoised && (!d->normal_fmt || !d->diffuse_albedo_fmt || !d->specular_albedo_fmt || !d->roughness_fmt))
        { p.check = verdict(NVG_INVALID, "a denoised scaler needs normal, diffuse/specular albedo and roughness formats"); return p; }
    if (caps->out_w != d->out_w || caps->out_h != d->out_h)
        { p.check = verdict(NVG_INVALID, "NGX caps were queried for another output size"); return p; }
    /* content range: MetalFX scales are output / input content, per axis */
    p.content_min_w = d->in_w; p.content_min_h = d->in_h;
    if (d->content_props_enabled) {
        float lo = d->content_min_scale, hi = d->content_max_scale;
        if (!(lo >= 1.0f) || !(hi >= lo) || !isfinite(hi))
            { p.check = verdict(NVG_INVALID, "inputContentMinScale/MaxScale must satisfy 1 <= min <= max"); return p; }
        uint32_t mw = ceil_div_scale(d->out_w, hi), mh = ceil_div_scale(d->out_h, hi);
        uint32_t xw = ceil_div_scale(d->out_w, lo), xh = ceil_div_scale(d->out_h, lo);
        if (xw > d->in_w || xh > d->in_h)
            { p.check = verdict(NVG_INVALID, "inputContentMinScale allows content larger than the input texture"); return p; }
        p.content_min_w = mw; p.content_min_h = mh;
    }
    if (d->denoised ? !caps->rr_available : !caps->sr_available) {
        p.check = verdict(NVG_UNSUPPORTED, d->denoised ? "NGX: DLSS Ray Reconstruction is not available on this device"
                                                       : "NGX: DLSS Super Resolution is not available on this device");
        return p;
    }
    if (!sampled(d->color_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: color format has no sampled Vulkan equivalent"); return p; }
    if (!is_depth(d->depth_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: depth must be a sampled depth or R32/R16 float format"); return p; }
    if (!is_motion(d->motion_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: motion vectors must be RG16Float or RG32Float"); return p; }
    if (!storage(d->output_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: output format is not a storage image on this GPU"); return p; }
    if (d->reactive_mask_enabled && !sampled(d->reactive_fmt))
        { p.check = verdict(NVG_UNSUPPORTED, "NGX: reactive mask format has no sampled Vulkan equivalent"); return p; }
    if (d->denoised) {
        if (!sampled(d->normal_fmt) || !sampled(d->diffuse_albedo_fmt) || !sampled(d->specular_albedo_fmt) || !sampled(d->roughness_fmt))
            { p.check = verdict(NVG_UNSUPPORTED, "NGX: a guide buffer format has no sampled Vulkan equivalent"); return p; }
        if (d->specular_hit_distance_enabled && !sampled(d->specular_hit_distance_fmt))
            { p.check = verdict(NVG_UNSUPPORTED, "NGX: specular hit distance format has no sampled Vulkan equivalent"); return p; }
        if (d->transparency_overlay_enabled)
            { p.check = verdict(NVG_PENDING, "transparency overlay -> DLSS-D not mapped yet (metal/docs/13 §3)"); return p; }
        if (d->denoise_strength_mask_enabled)
            { p.check = verdict(NVG_PENDING, "denoise strength mask has no DLSS-D input mapped yet (metal/docs/13 §3)"); return p; }
        p.roughness_mode = NVG_NGX_ROUGHNESS_UNPACKED;   /* MetalFX passes roughness in its own texture */
        p.depth_type = NVG_NGX_DEPTH_HW;                 /* MetalFX passes the depth buffer, not linear depth */
        p.denoise_mode = NVG_NGX_DENOISE_DL_UNIFIED;
    }
    const struct nvg_mfx_ngx_mode *modes = d->denoised ? caps->rr : caps->sr;
    p.pq = nvg_mfx_pick_mode(modes, d->in_w, d->in_h, p.content_min_w, p.content_min_h, d->out_w, d->out_h);
    if (p.pq < 0) {
        p.check = verdict(NVG_UNSUPPORTED, d->in_w == d->out_w && d->in_h == d->out_h
                                               ? "NGX: DLAA is not available for this size or content range"
                                               : "NGX: no DLSS mode covers this input size and content range");
        return p;
    }
    p.flags = NVG_NGX_DLSS_MV_LOW_RES;                   /* MetalFX motion is at input resolution */
    if (d->depth_reversed) p.flags |= NVG_NGX_DLSS_DEPTH_INVERTED;
    if (d->auto_exposure) p.flags |= NVG_NGX_DLSS_AUTO_EXPOSURE;
    if (is_float_color(d->color_fmt)) p.flags |= NVG_NGX_DLSS_IS_HDR;
    p.bias_mask = d->reactive_mask_enabled ? 1 : 0;
    p.check = !caps->conventions_validated ? verdict(NVG_PENDING, "conventions not validated on the card (metal/docs/13 §6)")
            : d->denoised && !caps->rr_validated ? verdict(NVG_PENDING, "DLSS RR with hardware depth not validated on the card (H4)")
            : d->reactive_mask_enabled && !caps->mask_validated
                ? verdict(NVG_PENDING, "reactive mask -> BiasCurrentColorMask not validated on the card (H3)")
                : verdict(NVG_OK, NULL);
    return p;
}

void nvg_mfx_matrix_from_simd(const float simd[16], float dlss[16])
{
    /* simd_float4x4 is four columns: element (row r, col c) at c*4 + r, used as M * v. DLSS takes row-major N used
     * as v * N, so N = M^T, whose element (r, c) at r*4 + c is M(c, r), stored by simd at r*4 + c: same floats. */
    memmove(dlss, simd, 16 * sizeof(float));
}

struct nvg_mfx_dlss_eval nvg_mfx_eval_scaler(const struct nvg_mfx_dlss_plan *p, const struct nvg_mfx_scaler_frame *f,
                                             const struct nvg_mfx_ngx_caps *caps)
{
    struct nvg_mfx_dlss_eval e;
    memset(&e, 0, sizeof e);
    if (!p || !f || !caps) { e.check = verdict(NVG_INVALID, "no plan, frame or caps"); return e; }
    if (p->check.verdict != NVG_OK && p->check.verdict != NVG_PENDING) { e.check = p->check; return e; }
    if (caps->jitter_sign != 1 && caps->jitter_sign != -1) { e.check = verdict(NVG_INVALID, "jitter sign must be +1 or -1"); return e; }
    if (!isfinite(f->jitter_x) || !isfinite(f->jitter_y) || fabsf(f->jitter_x) > 1.0f || fabsf(f->jitter_y) > 1.0f)
        { e.check = verdict(NVG_INVALID, "jitter offset must be a finite sub-pixel offset"); return e; }
    if (!isfinite(f->mv_scale_x) || !isfinite(f->mv_scale_y))
        { e.check = verdict(NVG_INVALID, "motion vector scale must be finite"); return e; }
    if (!(f->pre_exposure > 0.0f) || !isfinite(f->pre_exposure))
        { e.check = verdict(NVG_INVALID, "preExposure must be positive"); return e; }
    if (f->content_w < p->content_min_w || f->content_h < p->content_min_h || f->content_w > p->in_w || f->content_h > p->in_h)
        { e.check = verdict(NVG_INVALID, "inputContentWidth/Height outside the descriptor's range"); return e; }
    e.jitter_x = (float)caps->jitter_sign * f->jitter_x;
    e.jitter_y = (float)caps->jitter_sign * f->jitter_y;
    e.mv_scale_x = f->mv_scale_x;                        /* both APIs: pixels, current -> previous position */
    e.mv_scale_y = f->mv_scale_y;
    e.pre_exposure = f->pre_exposure;
    e.exposure_scale = 1.0f;
    e.reset = f->reset ? 1 : 0;
    e.subrect_w = f->content_w; e.subrect_h = f->content_h;
    e.use_exposure_texture = f->has_exposure_texture && !(p->flags & NVG_NGX_DLSS_AUTO_EXPOSURE);
    if (p->feature == NVG_MFX_NGX_RR) {
        nvg_mfx_matrix_from_simd(f->world_to_view, e.world_to_view);
        nvg_mfx_matrix_from_simd(f->view_to_clip, e.view_to_clip);
    }
    e.check = p->check;
    return e;
}

/* ---------------- frame interpolation ---------------- */

struct nvg_mfx_fg_plan nvg_mfx_plan_fi(const struct nvg_mfx_fi_desc *d, const struct nvg_mfx_ngx_caps *caps)
{
    struct nvg_mfx_fg_plan p;
    memset(&p, 0, sizeof p);
    if (!d || !caps) { p.check = verdict(NVG_INVALID, "no descriptor or no NGX caps"); return p; }
    if (!d->in_w || !d->in_h || !d->out_w || !d->out_h)
        { p.check = verdict(NVG_INVALID, "input and output sizes must be set"); return p; }
    if (d->in_w > d->out_w || d->in_h > d->out_h)
        { p.check = verdict(NVG_INVALID, "motion and depth cannot be larger than the output"); return p; }
    if (!d->color_fmt || !d->depth_fmt || !d->motion_fmt || !d->output_fmt)
        { p.check = verdict(NVG_INVALID, "color, depth, motion and output formats must be set"); return p; }
    if (!caps->fg_available)
        { p.check = verdict(NVG_UNSUPPORTED, "NGX: DLSS Frame Generation is not available on this device"); return p; }
    const struct nvg_format *cf = nvg_format_lookup(d->color_fmt);
    if (!cf || !cf->vk || !(cf->vk_features & NVG_VK_SAMPLED))
        { p.check = verdict(NVG_UNSUPPORTED, "NGX: color format has no sampled Vulkan equivalent"); return p; }
    if (d->output_fmt != d->color_fmt)
        { p.check = verdict(NVG_PENDING, "DLSS-G writes in the backbuffer's format: a converting copy is not implemented"); return p; }
    if (!storage(d->output_fmt))
        { p.check = verdict(NVG_UNSUPPORTED, "NGX: output format is not a storage image on this GPU"); return p; }
    if (!is_depth(d->depth_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: depth must be a sampled depth or R32/R16 float format"); return p; }
    if (!is_motion(d->motion_fmt)) { p.check = verdict(NVG_UNSUPPORTED, "NGX: motion vectors must be RG16Float or RG32Float"); return p; }
    if (d->ui_fmt && !sampled(d->ui_fmt))
        { p.check = verdict(NVG_UNSUPPORTED, "NGX: UI format has no sampled Vulkan equivalent"); return p; }
    p.width = d->out_w; p.height = d->out_h; p.internal_w = d->in_w; p.internal_h = d->in_h;
    p.backbuffer_vk_format = cf->vk;
    p.multi_frame_count = 1;
    p.color_hdr = (uint8_t)is_float_color(d->color_fmt);
    /* The MetalFX interpolator does not exist before macOS 26; H5/H6 are not measured. The plan stays inspectable. */
    p.check = caps->conventions_validated && caps->fg_validated ? verdict(NVG_OK, NULL)
                                                                : verdict(NVG_PENDING, "DLSS-G is not offered on this stack (H5, H6 not measured)");
    return p;
}

int nvg_mfx_perspective(float fov_y_rad, float aspect, float n, float f, int reversed, float m[16], float inv[16])
{
    if (!(fov_y_rad > 0.0f) || !(fov_y_rad < 3.14159f) || !(aspect > 0.0f) || !(n > 0.0f) || !(f > n) || !isfinite(f))
        return -1;
    float yscale = 1.0f / tanf(fov_y_rad * 0.5f), xscale = yscale / aspect;
    /* +z forward, w = z (the probe's convention), z_clip / w in [0, 1]; reversed maps near to 1 and far to 0 */
    float A = reversed ? -n / (f - n) : f / (f - n);
    float B = reversed ? n * f / (f - n) : -n * f / (f - n);
    memset(m, 0, 16 * sizeof(float));
    memset(inv, 0, 16 * sizeof(float));
    m[0] = xscale; m[5] = yscale; m[10] = A; m[11] = 1.0f; m[14] = B;
    inv[0] = 1.0f / xscale; inv[5] = 1.0f / yscale; inv[11] = 1.0f / B; inv[14] = 1.0f; inv[15] = -A / B;
    return 0;
}

static void identity(float m[16]) { memset(m, 0, 16 * sizeof(float)); m[0] = m[5] = m[10] = m[15] = 1.0f; }

struct nvg_mfx_fg_eval nvg_mfx_eval_fi(const struct nvg_mfx_fg_plan *p, const struct nvg_mfx_fi_frame *f,
                                       uint64_t frame_id, const struct nvg_mfx_ngx_caps *caps)
{
    struct nvg_mfx_fg_eval e;
    memset(&e, 0, sizeof e);
    if (!p || !f || !caps) { e.check = verdict(NVG_INVALID, "no plan, frame or caps"); return e; }
    if (p->check.verdict != NVG_OK && p->check.verdict != NVG_PENDING) { e.check = p->check; return e; }
    if (caps->jitter_sign != 1 && caps->jitter_sign != -1) { e.check = verdict(NVG_INVALID, "jitter sign must be +1 or -1"); return e; }
    if (!(f->fov_deg > 0.0f && f->fov_deg < 180.0f))
        { e.check = verdict(NVG_INVALID, "fieldOfView must be in (0, 180) degrees"); return e; }
    e.fov_rad = f->fov_deg * (3.14159265358979f / 180.0f);
    if (nvg_mfx_perspective(e.fov_rad, f->aspect, f->near_plane, f->far_plane, f->depth_reversed, e.view_to_clip, e.clip_to_view))
        { e.check = verdict(NVG_INVALID, "aspectRatio, nearPlane and farPlane must describe a perspective frustum"); return e; }
    if (!isfinite(f->jitter_x) || !isfinite(f->jitter_y) || fabsf(f->jitter_x) > 1.0f || fabsf(f->jitter_y) > 1.0f)
        { e.check = verdict(NVG_INVALID, "jitter offset must be a finite sub-pixel offset"); return e; }
    identity(e.clip_to_prev_clip); identity(e.prev_clip_to_clip); identity(e.clip_to_lens_clip);
    e.aspect = f->aspect; e.near_plane = f->near_plane; e.far_plane = f->far_plane;
    e.jitter_x = (float)caps->jitter_sign * f->jitter_x;
    e.jitter_y = (float)caps->jitter_sign * f->jitter_y;
    e.mv_scale_x = f->mv_scale_x; e.mv_scale_y = f->mv_scale_y;
    e.depth_inverted = f->depth_reversed ? 1u : 0u;
    e.camera_motion_included = 1;                        /* MetalFX motion vectors carry the whole motion */
    e.reset = f->reset ? 1u : 0u;
    e.color_hdr = p->color_hdr;
    e.multi_frame_count = 1; e.multi_frame_index = 1;
    e.frame_id = frame_id;
    e.ui = !f->has_ui ? NVG_MFX_UI_NONE : f->ui_composited ? NVG_MFX_UI_IN_BACKBUFFER : NVG_MFX_UI_COMPOSE;
    if (e.ui == NVG_MFX_UI_COMPOSE)
        { e.check = verdict(NVG_PENDING, "UI not composited: DLSS-G needs the final backbuffer; the compose pass is not implemented"); return e; }
    e.check = p->check;
    return e;
}
