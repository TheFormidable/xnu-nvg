/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: MetalFX temporal scaler -> DLSS SR/DLAA, denoised scaler -> DLSS RR (nvg_frontal_mfx.h). */
#include "nvg_frontal_mfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_mfx.h"
#include "nvg_ngx.h"

struct nvg_fmx_scaler {
    struct nvg_ngx *ngx;
    struct nvg_mfx_scaler_desc desc;
    struct nvg_mfx_ngx_caps caps;
    struct nvg_mfx_dlss_plan plan;
    struct nvg_ngx_feature *feature;
    int depth_reversed;
    int probe;
};

static void copy_caps(const struct nvg_ngx_answers *a, struct nvg_mfx_ngx_caps *c)
{
    memset(c, 0, sizeof *c);
    c->out_w = a->out_w; c->out_h = a->out_h;
    for (int i = 0; i < NVG_NGX_PQ_COUNT; i++) {
        c->sr[i] = (struct nvg_mfx_ngx_mode){ a->sr[i].present, a->sr[i].opt_w, a->sr[i].opt_h, a->sr[i].min_w, a->sr[i].min_h,
                                              a->sr[i].max_w, a->sr[i].max_h };
        c->rr[i] = (struct nvg_mfx_ngx_mode){ a->rr[i].present, a->rr[i].opt_w, a->rr[i].opt_h, a->rr[i].min_w, a->rr[i].min_h,
                                              a->rr[i].max_w, a->rr[i].max_h };
    }
    c->sr_available = a->sr_available; c->rr_available = a->rr_available;
    c->jitter_sign = a->jitter_sign; c->conventions_validated = a->conventions_validated;
    c->mask_validated = a->mask_validated; c->rr_validated = a->rr_validated;
}

int nvg_fmx_ready(struct nvg_ngx *n, int probe, char *why, size_t why_len)
{
    struct nvg_ngx_answers a;
    if (!n || nvg_ngx_caps(n, 1920, 1080, &a)) { snprintf(why, why_len, "NGX has not started on this device"); return 0; }
    nvg_ngx_conventions(&a, probe);
    if (!a.sr_available) { snprintf(why, why_len, "NGX: DLSS Super Resolution is not available"); return 0; }
    if (!a.conventions_validated) { snprintf(why, why_len, "DLSS conventions not validated on the card (metal/docs/13 §6)"); return 0; }
    return 1;
}

int nvg_fmx_rr_ready(struct nvg_ngx *n, int probe, char *why, size_t why_len)
{
    struct nvg_ngx_answers a;
    if (!nvg_fmx_ready(n, probe, why, why_len) || nvg_ngx_caps(n, 1920, 1080, &a)) return 0;
    nvg_ngx_conventions(&a, probe);
    if (!a.rr_available) { snprintf(why, why_len, "NGX: DLSS Ray Reconstruction is not available"); return 0; }
    if (!a.rr_validated) { snprintf(why, why_len, "DLSS RR with hardware depth not validated on the card (H4)"); return 0; }
    return 1;
}

struct nvg_fmx_scaler *nvg_fmx_make(struct nvg_ngx *n, const struct nvg_fmx_desc *d, int depth_reversed, int probe,
                                    char *why, size_t why_len)
{
    struct nvg_ngx_answers a;
    if (!n || !d || nvg_ngx_caps(n, d->out_w, d->out_h, &a)) { snprintf(why, why_len, "NGX has not started"); return NULL; }
    nvg_ngx_conventions(&a, probe);
    struct nvg_fmx_scaler *s = calloc(1, sizeof *s);
    if (!s) { snprintf(why, why_len, "out of memory"); return NULL; }
    s->ngx = n; s->probe = probe; s->depth_reversed = depth_reversed;
    copy_caps(&a, &s->caps);
    struct nvg_mfx_scaler_desc *m = &s->desc;
    m->color_fmt = d->color_fmt; m->depth_fmt = d->depth_fmt; m->motion_fmt = d->motion_fmt; m->output_fmt = d->output_fmt;
    m->in_w = d->in_w; m->in_h = d->in_h; m->out_w = d->out_w; m->out_h = d->out_h;
    m->auto_exposure = d->auto_exposure; m->depth_reversed = (uint8_t)(depth_reversed != 0);
    m->content_props_enabled = d->content_props_enabled;
    m->content_min_scale = d->content_min_scale; m->content_max_scale = d->content_max_scale;
    m->reactive_mask_enabled = d->reactive_mask_enabled; m->reactive_fmt = d->reactive_fmt;
    m->denoised = d->denoised;
    m->normal_fmt = d->normal_fmt; m->diffuse_albedo_fmt = d->diffuse_fmt; m->specular_albedo_fmt = d->specular_fmt;
    m->roughness_fmt = d->roughness_fmt; m->specular_hit_distance_enabled = d->hit_enabled; m->specular_hit_distance_fmt = d->hit_fmt;
    m->denoise_strength_mask_enabled = d->strength_mask_enabled; m->transparency_overlay_enabled = d->overlay_enabled;
    s->plan = nvg_mfx_plan_scaler(m, &s->caps);
    if (s->plan.check.verdict != NVG_OK) {
        snprintf(why, why_len, "%s (verdict %d)", s->plan.check.why ? s->plan.check.why : "?", (int)s->plan.check.verdict);
        free(s);
        return NULL;
    }
    return s;
}

/* the frame's properties checked against the plan (made again if depthReversed changed before the first encode) */
static int frame_eval(struct nvg_fmx_scaler *s, const struct nvg_fmx_frame *f, struct nvg_mfx_dlss_eval *out, char *why, size_t why_len)
{
    if ((f->depth_reversed != 0) != (s->depth_reversed != 0)) {
        /* DepthInverted is a create flag: before the first encode the plan is made again; after it, NGX would need a new
         * feature while the GPU may still use the old one, so that case is refused with its reason */
        if (s->feature) { snprintf(why, why_len, "depthReversed changed after the first encode: make a new scaler"); return -1; }
        struct nvg_mfx_scaler_desc m = s->desc;
        m.depth_reversed = f->depth_reversed;
        struct nvg_mfx_dlss_plan p = nvg_mfx_plan_scaler(&m, &s->caps);
        if (p.check.verdict != NVG_OK) { snprintf(why, why_len, "depthReversed changed: %s", p.check.why ? p.check.why : "?"); return -1; }
        s->desc = m; s->plan = p; s->depth_reversed = f->depth_reversed;
    }
    struct nvg_mfx_scaler_frame fr;
    memset(&fr, 0, sizeof fr);
    fr.jitter_x = f->jitter_x; fr.jitter_y = f->jitter_y; fr.mv_scale_x = f->mv_scale_x; fr.mv_scale_y = f->mv_scale_y;
    fr.pre_exposure = f->pre_exposure; fr.reset = f->reset;
    fr.content_w = f->content_w; fr.content_h = f->content_h; fr.has_exposure_texture = f->has_exposure_texture;
    memcpy(fr.world_to_view, f->world_to_view, sizeof fr.world_to_view);
    memcpy(fr.view_to_clip, f->view_to_clip, sizeof fr.view_to_clip);
    *out = nvg_mfx_eval_scaler(&s->plan, &fr, &s->caps);
    if (out->check.verdict != NVG_OK) { snprintf(why, why_len, "%s", out->check.why ? out->check.why : "evaluate refused"); return -1; }
    return 0;
}

int nvg_fmx_encode(struct nvg_fmx_scaler *s, struct nvg_cmd *c, const struct nvg_fmx_frame *f, const struct nvg_ngx_frame_tex *t,
                   char *why, size_t why_len)
{
    struct nvg_mfx_dlss_eval e;
    if (s->desc.denoised) { snprintf(why, why_len, "a denoised scaler encodes with nvg_fmx_encode_rr"); return -1; }
    if (frame_eval(s, f, &e, why, why_len)) return -1;
    const struct nvg_mfx_dlss_plan *p = &s->plan;
    struct nvg_ngx_sr_args a = { p->in_w, p->in_h, p->out_w, p->out_h, p->pq, p->flags, p->bias_mask,
                                 e.jitter_x, e.jitter_y, e.mv_scale_x, e.mv_scale_y, e.pre_exposure, e.exposure_scale,
                                 e.subrect_w, e.subrect_h, e.reset, e.use_exposure_texture };
    if (nvg_ngx_encode_sr(s->ngx, c, &s->feature, &a, t)) { snprintf(why, why_len, "DLSS encode failed (see the command buffer's error)"); return -1; }
    return 0;
}

int nvg_fmx_encode_rr(struct nvg_fmx_scaler *s, struct nvg_cmd *c, const struct nvg_fmx_frame *f, const struct nvg_ngx_rr_tex *t,
                      char *why, size_t why_len)
{
    struct nvg_mfx_dlss_eval e;
    if (!s->desc.denoised) { snprintf(why, why_len, "not a denoised scaler"); return -1; }
    if (frame_eval(s, f, &e, why, why_len)) return -1;
    const struct nvg_mfx_dlss_plan *p = &s->plan;
    struct nvg_ngx_rr_args a;
    memset(&a, 0, sizeof a);
    a.in_w = p->in_w; a.in_h = p->in_h; a.out_w = p->out_w; a.out_h = p->out_h; a.pq = p->pq; a.flags = p->flags;
    a.hw_depth = p->depth_type == NVG_NGX_DEPTH_HW;
    a.jitter_x = e.jitter_x; a.jitter_y = e.jitter_y; a.mv_scale_x = e.mv_scale_x; a.mv_scale_y = e.mv_scale_y;
    a.pre_exposure = e.pre_exposure; a.reset = e.reset;
    memcpy(a.world_to_view, e.world_to_view, sizeof a.world_to_view);
    memcpy(a.view_to_clip, e.view_to_clip, sizeof a.view_to_clip);
    if (nvg_ngx_encode_rr(s->ngx, c, &s->feature, &a, t)) { snprintf(why, why_len, "DLSS RR encode failed (see the command buffer's error)"); return -1; }
    return 0;
}

void nvg_fmx_free(struct nvg_fmx_scaler *s, struct nvg_device *d)
{
    if (!s) return;
    if (s->feature) nvg_ngx_feature_release(s->ngx, d, s->feature);
    free(s);
}

int nvg_fmx_perspective(float fov_y_rad, float aspect, float n, float f, int reversed, float m[16], float inv[16])
{
    return nvg_mfx_perspective(fov_y_rad, aspect, n, f, reversed, m, inv);
}
