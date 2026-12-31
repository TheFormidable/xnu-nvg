/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core: NGX (DLSS) on an NVGMetal device (nvg_ngx.h). */
#define _POSIX_C_SOURCE 200809L   /* clock_gettime (nvg_queue.h) */
#include "nvg_ngx.h"
#include "nvg_device.h"
#include "nvg_device_internal.h"
#include "nvg_texture.h"
#include "nvg_texture_ext.h"
#include "nvg_texture_pkg.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* native/ngx/v2/nvg_ngx_probe.h v3, spelled out (the guest header pulls in the SDK's conventions, not needed here) */
struct ngx_res { VkImage image; VkImageView view; VkFormat format; uint32_t width, height; };
struct ngx_create { uint32_t in_w, in_h, out_w, out_h; int perf_quality, flags, rr, roughness_mode, depth_type, denoise_mode; };
struct ngx_eval {
    struct ngx_res color, depth, motion, output, exposure, bias;
    struct ngx_res normals, diffuse_albedo, specular_albedo, roughness, specular_hit_distance;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y, pre_exposure, exposure_scale;
    uint32_t subrect_w, subrect_h;
    int reset;
    float world_to_view[16], view_to_clip[16];
    float frame_time_ms;
};
struct ngx_fg_create { uint32_t w, h, in_w, in_h, format; int hdr, depth_inverted; };
struct ngx_fg_eval {
    struct ngx_res color, depth, motion, output, ui;
    float jitter_x, jitter_y, mv_scale_x, mv_scale_y;
    float view_to_clip[16], clip_to_view[16], clip_to_prev[16], prev_to_clip[16];
    float cam_pos[3], cam_up[3], cam_right[3], cam_fwd[3];
    float near_z, far_z, fov_y, aspect;
    int reset, camera_motion_included, depth_inverted, hdr;
    uint32_t multi_count, multi_index;
    uint64_t frame_id;
};
#define NGX_OK(r) (((unsigned)(r) & 0xFFF00000u) != 0xBAD00000u)

struct nvg_ngx {
    int (*api_version)(void);
    int (*required_extensions)(unsigned *, const char ***, unsigned *, const char ***);
    int (*init)(VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, const char *, const char *);
    int (*set_queue_family)(uint32_t);
    int (*available)(int *, int *);
    int (*optimal)(int, unsigned, unsigned, int, unsigned *, unsigned *, unsigned *, unsigned *, unsigned *, unsigned *);
    int (*create)(VkCommandBuffer, const struct ngx_create *, void **);
    int (*evaluate)(VkCommandBuffer, void *, const struct ngx_eval *);
    int (*release)(void *);
    int (*fg_available)(unsigned *);   /* probe API v5; all three or none */
    int (*fg_create)(VkCommandBuffer, const struct ngx_fg_create *, void **);
    int (*fg_evaluate)(VkCommandBuffer, void *, const struct ngx_fg_eval *);
    const char **dev_exts; unsigned n_dev_exts;
    int started, sr, rr;
};
struct nvg_ngx_feature { void *h; struct ngx_create c; struct ngx_fg_create fg; };

static void say(char *why, size_t len, const char *fmt, ...)
{
    if (!why || !len) return;
    va_list ap; va_start(ap, fmt); vsnprintf(why, len, fmt, ap); va_end(ap);
}

struct nvg_ngx *nvg_ngx_load(nvg_ngx_dlopen_fn dlopen_fn, nvg_ngx_dlsym_fn dlsym_fn, char *why, size_t why_len)
{
    if (!dlopen_fn || !dlsym_fn) { say(why, why_len, "the runtime has no guest dlopen"); return NULL; }
    void *h = dlopen_fn("libnvg_ngx_probe.so");
    if (!h) { say(why, why_len, "the guest dlopen of libnvg_ngx_probe.so failed"); return NULL; }   /* the caller adds the loader's error */
    struct nvg_ngx *n = calloc(1, sizeof *n);
    if (!n) { say(why, why_len, "out of memory"); return NULL; }
#define S(f, name) if (!(*(void **)&n->f = dlsym_fn(h, name))) { say(why, why_len, "the guest NGX module lacks %s (API v3)", name); free(n); return NULL; }
    S(api_version, "nvg_ngx_probe_api_version") S(required_extensions, "nvg_ngx_probe_required_extensions")
    S(init, "nvg_ngx_probe_init") S(set_queue_family, "nvg_ngx_probe_set_queue_family")
    S(available, "nvg_ngx_probe_mfx_available") S(optimal, "nvg_ngx_probe_mfx_optimal") S(create, "nvg_ngx_probe_mfx_create")
    S(evaluate, "nvg_ngx_probe_mfx_evaluate") S(release, "nvg_ngx_probe_mfx_release")
#undef S
    *(void **)&n->fg_available = dlsym_fn(h, "nvg_ngx_probe_mfx_fg_available");   /* older module: no Frame Generation */
    *(void **)&n->fg_create = dlsym_fn(h, "nvg_ngx_probe_mfx_fg_create");
    *(void **)&n->fg_evaluate = dlsym_fn(h, "nvg_ngx_probe_mfx_fg_evaluate");
    if (!n->fg_create || !n->fg_evaluate) n->fg_available = NULL;
    if (n->api_version() < 3) { say(why, why_len, "the guest NGX module is API v%d, v3 is needed", n->api_version()); free(n); return NULL; }
    unsigned ni = 0; const char **ie = NULL;
    int r = n->required_extensions(&ni, &ie, &n->n_dev_exts, &n->dev_exts);
    if (!NGX_OK(r) || !n->n_dev_exts || !n->dev_exts) {
        say(why, why_len, "NVSDK_NGX_VULKAN_RequiredExtensions: 0x%08x", (unsigned)r); free(n); return NULL;
    }
    return n;
}

void nvg_ngx_free(struct nvg_ngx *n) { free(n); }

int nvg_ngx_device_extensions(struct nvg_ngx *n, const char *const **exts, uint32_t *count)
{
    if (!n || !exts || !count) return -1;
    *exts = (const char *const *)n->dev_exts; *count = n->n_dev_exts;
    return 0;
}

int nvg_ngx_started(const struct nvg_ngx *n) { return n && n->started; }
int nvg_ngx_start(struct nvg_ngx *n, struct nvg_device *d, PFN_vkGetInstanceProcAddr gipa, const char *app_dir,
                  const char *snippet_dir, char *why, size_t why_len)
{
    if (!n || !d) { say(why, why_len, "no NGX module or device"); return -1; }
    if (n->started) return 0;
    /* NGX's state is process-wide in the guest module: one VkDevice per process gets it */
    static VkDevice first;
    if (first && first != nvg_device_vk(d)) { say(why, why_len, "NGX already runs on another device of this process"); return -1; }
    if (!nvg_device_caps(d)->ngx) { say(why, why_len, "the device lacks NGX's extensions"); return -1; }
    n->set_queue_family(nvg_pq_family(nvg_device_queue(d)));
    int r = n->init(nvg_device_instance(d), nvg_device_physical(d), nvg_device_vk(d), gipa, nvg_device_gdpa(d), app_dir, snippet_dir);
    if (!NGX_OK(r)) { say(why, why_len, "NVSDK_NGX_VULKAN_Init: 0x%08x", (unsigned)r); return -1; }
    if (n->available(&n->sr, &n->rr)) { say(why, why_len, "NGX capability parameters"); return -1; }
    n->started = 1;
    first = nvg_device_vk(d);
    return 0;
}

static void fill_modes(struct nvg_ngx *n, int rr, uint32_t w, uint32_t h, struct nvg_ngx_mode *m)
{
    for (int pq = 0; pq < 6; pq++) {
        unsigned ow = 0, oh = 0, mnw = 0, mnh = 0, mxw = 0, mxh = 0;
        int r = n->optimal(rr, w, h, pq, &ow, &oh, &mnw, &mnh, &mxw, &mxh);
        m[pq].present = NGX_OK(r) && ow && oh;   /* 0x0: the mode does not exist on this driver (UltraQuality) */
        m[pq].opt_w = ow; m[pq].opt_h = oh; m[pq].min_w = mnw; m[pq].min_h = mnh; m[pq].max_w = mxw; m[pq].max_h = mxh;
    }
}

int nvg_ngx_caps(struct nvg_ngx *n, uint32_t out_w, uint32_t out_h, struct nvg_ngx_answers *caps)
{
    if (!n || !n->started || !caps) return -1;
    memset(caps, 0, sizeof *caps);
    caps->out_w = out_w; caps->out_h = out_h;
    caps->sr_available = (uint8_t)n->sr; caps->rr_available = (uint8_t)n->rr;
    if (n->sr) fill_modes(n, 0, out_w, out_h, caps->sr);
    if (n->rr) fill_modes(n, 1, out_w, out_h, caps->rr);
    nvg_ngx_conventions(caps, 0);
    return 0;
}

void nvg_ngx_conventions(struct nvg_ngx_answers *caps, int probe)
{
    /* The card round of metal/docs/13 §6 for driver 620.70.06 + DLSS 310.9.16 (the runtime pack pins both), RTX 5050,
     * 18-dic (rt_probe with probe API 4, s148-ngx4): H1 PASS, DLSS's InJitterOffset is minus the sample's offset from
     * the pixel centre (MAE 0.024 against 0.177 with the other sign), which is MetalFX's own jitterOffset (WWDC22
     * 10103: sample (0.625, 0.78) in a pixel centred at (0.5, 0.5) is jitter (-0.125, -0.28)): sign +1. H2 PASS, a
     * float colour with values past 1 wants IsHDR (MAE 0.026 against 0.293). SR and DLAA are on. H3 (22-dic,
     * 620.85.02, tools/nvgmetal_mfx.m): the reactive mask goes to BiasCurrentColorMask and runs clean but changes nothing:
     * DLSS's transformer models ignore that hint by NVIDIA's design (Programming Guide 3.15), so a scaler with a mask is
     * still DLSS, as in the reference. H4 (28-dic, 620.85.02, MetalTest dlss_rr_*: DLAA, Quality, Performance and hardware
     * depth, 48-64 frames with 60 % noise, error 0.008-0.010 against 0.10-0.15 noisy, 0 Xid): RR is on. H5, H6 (31-dic, nvgmetal_metal4fx: the
     * generated frame halfway for motion right and down, motion scale 32, both depth conventions, UI composed or held,
     * 0 Xid): FG is on. */
    caps->jitter_sign = 1;
    caps->conventions_validated = 1;
    caps->mask_validated = 1; caps->rr_validated = 1;
    if (probe) {
        const char *e = getenv("NVGMETAL_MFX_PROBE_JITTER");
        if (e && (!strcmp(e, "+1") || !strcmp(e, "1") || !strcmp(e, "-1"))) {
            caps->jitter_sign = e[0] == '-' ? -1 : 1;
            caps->conventions_validated = 1;   /* the probe measures the hypothesis it was given, nothing else does */
            caps->mask_validated = caps->rr_validated = 1;
        }
    }
}

static struct ngx_res res_of(const struct nvg_texture *t, int storage)
{
    struct ngx_res r = { 0 };
    if (!t) return r;
    r.image = t->image;
    r.view = storage ? nvg_texture_storage_view(t) : nvg_texture_sampled_view(t);
    r.format = t->format; r.width = t->desc.width; r.height = t->desc.height;
    return r;
}

/* the textures in GENERAL with their hazards (slot `out` written), and the command buffer to record NGX in */
static VkCommandBuffer begin_encode(struct nvg_cmd *c, struct nvg_texture *const *all, int n_all, int out)
{
    struct nvg_hz_use u[10]; size_t nu = 0;
    for (int i = 0; i < n_all; i++) {
        if (!all[i]) continue;
        nvg_tex_pin(c, all[i]);
        u[nu++] = nvg_texture_use(all[i], 0, 1, 0, 1, NVG_STAGE_COMPUTE_SHADER,
                                  i == out ? NVG_ACCESS_SHADER_WRITE | NVG_ACCESS_SHADER_READ : NVG_ACCESS_SHADER_READ, NVG_LAYOUT_GENERAL);
    }
    if (c->error || nvg_cmd_point(c, u, nu)) return VK_NULL_HANDLE;
    return nvg_cb_vk(c->cb);
}
static int ready(struct nvg_ngx *n, struct nvg_cmd *c)
{
    if (c->error) return 0;
    if (!n || !n->started) { nvg_cmd_fail(c, -1, "DLSS: NGX has not started on this device"); return 0; }
    if (c->in_compute) { nvg_cmd_fail(c, -1, "DLSS: encode with a compute encoder open"); return 0; }
    return 1;
}
static int end_encode(struct nvg_cmd *c, int r, const char *what)
{
    nvg_cb_split_next(c->cb);   /* NGX's pipelines and descriptors are now bound in the VkCommandBuffer */
    c->bound = VK_NULL_HANDLE;
    if (!NGX_OK(r)) { nvg_cmd_fail(c, -1, "DLSS: %s: 0x%08x", what, (unsigned)r); return -1; }
    return 0;
}

int nvg_ngx_encode_rr(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_rr_args *p,
                      const struct nvg_ngx_rr_tex *t)
{
    if (!ready(n, c)) return -1;
    if (!n->rr || !p || !t || !t->color || !t->depth || !t->motion || !t->output || !t->normals || !t->diffuse || !t->specular ||
        !t->roughness) { nvg_cmd_fail(c, -1, "DLSS RR: not available or a texture is missing"); return -1; }
    struct nvg_texture *all[9] = { t->color, t->depth, t->motion, t->output, t->normals, t->diffuse, t->specular, t->roughness, t->hit };
    VkCommandBuffer vk = begin_encode(c, all, 9, 3);
    if (!vk) return -1;
    struct ngx_eval ev;
    memset(&ev, 0, sizeof ev);
    ev.color = res_of(t->color, 0); ev.depth = res_of(t->depth, 0); ev.motion = res_of(t->motion, 0);
    ev.output = res_of(t->output, 1); ev.normals = res_of(t->normals, 0); ev.diffuse_albedo = res_of(t->diffuse, 0);
    ev.specular_albedo = res_of(t->specular, 0); ev.roughness = res_of(t->roughness, 0);
    ev.specular_hit_distance = res_of(t->hit, 0);
    ev.jitter_x = p->jitter_x; ev.jitter_y = p->jitter_y; ev.mv_scale_x = p->mv_scale_x; ev.mv_scale_y = p->mv_scale_y;
    ev.pre_exposure = p->pre_exposure; ev.exposure_scale = 1.0f; ev.subrect_w = p->in_w; ev.subrect_h = p->in_h; ev.reset = p->reset;
    memcpy(ev.world_to_view, p->world_to_view, sizeof ev.world_to_view);
    memcpy(ev.view_to_clip, p->view_to_clip, sizeof ev.view_to_clip);
    if (!*feature) {
        struct nvg_ngx_feature *f = calloc(1, sizeof *f);
        if (!f) { nvg_cmd_fail(c, -1, "DLSS RR: out of memory"); return -1; }
        /* roughness unpacked (0), depth linear (0) or hardware (1), DLUnified denoise (1) */
        f->c = (struct ngx_create){ p->in_w, p->in_h, p->out_w, p->out_h, p->pq, (int)p->flags, 1, 0, p->hw_depth, 1 };
        int r = n->create(vk, &f->c, &f->h);
        if (!NGX_OK(r) || !f->h) { free(f); return end_encode(c, r, "RR CreateFeature"); }
        *feature = f;
    }
    return end_encode(c, n->evaluate(vk, (*feature)->h, &ev), "RR EvaluateFeature");
}

int nvg_ngx_fg_available(struct nvg_ngx *n, uint32_t *multi_max)
{
    unsigned m = 0;
    if (!n || !n->started || !n->fg_available || !n->fg_available(&m)) return 0;
    if (multi_max) *multi_max = m;
    return 1;
}

static void identity4(float m[16]) { memset(m, 0, 16 * sizeof(float)); m[0] = m[5] = m[10] = m[15] = 1.0f; }

int nvg_ngx_encode_fg(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_fg_args *p,
                      const struct nvg_ngx_fg_tex *t)
{
    if (!ready(n, c)) return -1;
    if (!nvg_ngx_fg_available(n, NULL) || !p || !t || !t->color || !t->depth || !t->motion || !t->output) {
        nvg_cmd_fail(c, -1, "DLSS FG: not available or a texture is missing"); return -1;
    }
    struct nvg_texture *all[5] = { t->color, t->depth, t->motion, t->output, t->ui };
    VkCommandBuffer vk = begin_encode(c, all, 5, 3);
    if (!vk) return -1;
    struct ngx_fg_eval ev;
    memset(&ev, 0, sizeof ev);
    ev.color = res_of(t->color, 0); ev.depth = res_of(t->depth, 0); ev.motion = res_of(t->motion, 0);
    ev.output = res_of(t->output, 1); ev.ui = res_of(t->ui, 0);
    ev.jitter_x = p->jitter_x; ev.jitter_y = p->jitter_y; ev.mv_scale_x = p->mv_scale_x; ev.mv_scale_y = p->mv_scale_y;
    memcpy(ev.view_to_clip, p->view_to_clip, sizeof ev.view_to_clip);
    memcpy(ev.clip_to_view, p->clip_to_view, sizeof ev.clip_to_view);
    identity4(ev.clip_to_prev); identity4(ev.prev_to_clip);   /* no camera pose: the motion vectors carry all movement */
    ev.cam_up[1] = 1.0f; ev.cam_right[0] = 1.0f; ev.cam_fwd[2] = 1.0f;
    ev.near_z = p->near_z; ev.far_z = p->far_z; ev.fov_y = p->fov_y; ev.aspect = p->aspect;
    ev.reset = p->reset; ev.camera_motion_included = 1; ev.depth_inverted = p->depth_inverted; ev.hdr = p->hdr;
    ev.multi_count = p->multi_count; ev.multi_index = p->multi_index; ev.frame_id = p->frame_id;
    if (!*feature) {
        struct nvg_ngx_feature *f = calloc(1, sizeof *f);
        if (!f) { nvg_cmd_fail(c, -1, "DLSS FG: out of memory"); return -1; }
        f->fg = (struct ngx_fg_create){ p->w, p->h, p->in_w, p->in_h, (uint32_t)t->color->format, p->hdr, p->depth_inverted };
        int r = n->fg_create(vk, &f->fg, &f->h);
        if (!NGX_OK(r) || !f->h) { free(f); return end_encode(c, r, "FG CreateFeature"); }
        *feature = f;
    }
    return end_encode(c, n->fg_evaluate(vk, (*feature)->h, &ev), "FG EvaluateFeature");
}

int nvg_ngx_encode_sr(struct nvg_ngx *n, struct nvg_cmd *c, struct nvg_ngx_feature **feature, const struct nvg_ngx_sr_args *p,
                      const struct nvg_ngx_frame_tex *t)
{
    if (c->error) return -1;
    if (!n || !n->started) { nvg_cmd_fail(c, -1, "MetalFX: NGX has not started on this device"); return -1; }
    if (c->in_compute) { nvg_cmd_fail(c, -1, "MetalFX: encode with a compute encoder open"); return -1; }
    if (!p || !t || !t->color || !t->depth || !t->motion || !t->output) {
        nvg_cmd_fail(c, -1, "MetalFX: DLSS SR needs color, depth, motion and output textures"); return -1;
    }
    struct nvg_texture *all[6] = { t->color, t->depth, t->motion, t->output, t->exposure, t->bias };
    struct nvg_hz_use u[6]; size_t nu = 0;
    for (int i = 0; i < 6; i++) {
        if (!all[i]) continue;
        nvg_tex_pin(c, all[i]);
        u[nu++] = nvg_texture_use(all[i], 0, 1, 0, 1, NVG_STAGE_COMPUTE_SHADER,
                                  i == 3 ? NVG_ACCESS_SHADER_WRITE | NVG_ACCESS_SHADER_READ : NVG_ACCESS_SHADER_READ, NVG_LAYOUT_GENERAL);
    }
    if (c->error) return -1;
    struct ngx_eval ev;
    memset(&ev, 0, sizeof ev);
    ev.color = res_of(t->color, 0); ev.depth = res_of(t->depth, 0); ev.motion = res_of(t->motion, 0);
    ev.output = res_of(t->output, 1);
    if (!ev.output.view) { nvg_cmd_fail(c, -1, "MetalFX: the output texture lacks MTLTextureUsageShaderWrite"); return -1; }
    if (t->exposure && p->use_exposure_texture) ev.exposure = res_of(t->exposure, 0);
    if (t->bias && p->bias_mask) ev.bias = res_of(t->bias, 0);
    ev.jitter_x = p->jitter_x; ev.jitter_y = p->jitter_y; ev.mv_scale_x = p->mv_scale_x; ev.mv_scale_y = p->mv_scale_y;
    ev.pre_exposure = p->pre_exposure; ev.exposure_scale = p->exposure_scale;
    ev.subrect_w = p->subrect_w; ev.subrect_h = p->subrect_h; ev.reset = p->reset;
    if (nvg_cmd_point(c, u, nu)) return -1;
    VkCommandBuffer vk = nvg_cb_vk(c->cb);
    if (!*feature) {
        struct nvg_ngx_feature *f = calloc(1, sizeof *f);
        if (!f) { nvg_cmd_fail(c, -1, "MetalFX: out of memory"); return -1; }
        f->c = (struct ngx_create){ p->in_w, p->in_h, p->out_w, p->out_h, p->pq, (int)p->flags, 0, 0, 0, 0 };
        int r = n->create(vk, &f->c, &f->h);
        if (!NGX_OK(r) || !f->h) { free(f); nvg_cb_split_next(c->cb); nvg_cmd_fail(c, -1, "MetalFX: DLSS CreateFeature: 0x%08x", (unsigned)r); return -1; }
        *feature = f;
    }
    int r = n->evaluate(vk, (*feature)->h, &ev);
    nvg_cb_split_next(c->cb);   /* NGX's pipelines and descriptors are now bound in vk */
    c->bound = VK_NULL_HANDLE;
    if (!NGX_OK(r)) { nvg_cmd_fail(c, -1, "MetalFX: DLSS EvaluateFeature: 0x%08x", (unsigned)r); return -1; }
    return 0;
}

void nvg_ngx_feature_release(struct nvg_ngx *n, struct nvg_device *d, struct nvg_ngx_feature *f)
{
    if (!n || !f) return;
    struct nvg_pq *pq = nvg_device_queue(d);
    nvg_pq_wait_retired(pq, nvg_pq_committed(pq), 2000000000ull);   /* NGX frees its own resources now */
    n->release(f->h);
    free(f);
}
