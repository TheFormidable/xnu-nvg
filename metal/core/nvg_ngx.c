/* SPDX-License-Identifier: Apache-2.0 */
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
    const char **dev_exts; unsigned n_dev_exts;
    int started, sr, rr;
};
struct nvg_ngx_feature { void *h; struct ngx_create c; };

static void say(char *why, size_t len, const char *fmt, ...)
{
    if (!why || !len) return;
    va_list ap; va_start(ap, fmt); vsnprintf(why, len, fmt, ap); va_end(ap);
}

struct nvg_ngx *nvg_ngx_load(nvg_ngx_dlopen_fn dlopen_fn, nvg_ngx_dlsym_fn dlsym_fn, char *why, size_t why_len)
{
    if (!dlopen_fn || !dlsym_fn) { say(why, why_len, "the runtime has no guest dlopen"); return NULL; }
    void *h = dlopen_fn("libnvg_ngx_probe.so");
    if (!h) { say(why, why_len, "libnvg_ngx_probe.so is not in this runtime's vendor pack"); return NULL; }
    struct nvg_ngx *n = calloc(1, sizeof *n);
    if (!n) { say(why, why_len, "out of memory"); return NULL; }
#define S(f, name) if (!(*(void **)&n->f = dlsym_fn(h, name))) { say(why, why_len, "the guest NGX module lacks %s (API v3)", name); free(n); return NULL; }
    S(api_version, "nvg_ngx_probe_api_version") S(required_extensions, "nvg_ngx_probe_required_extensions")
    S(init, "nvg_ngx_probe_init") S(set_queue_family, "nvg_ngx_probe_set_queue_family")
    S(available, "nvg_ngx_probe_mfx_available") S(optimal, "nvg_ngx_probe_mfx_optimal") S(create, "nvg_ngx_probe_mfx_create")
    S(evaluate, "nvg_ngx_probe_mfx_evaluate") S(release, "nvg_ngx_probe_mfx_release")
#undef S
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
     * still DLSS, as in the reference. H4 (RR with hardware depth) is not measured: PENDING. FG is not offered. */
    caps->jitter_sign = 1;
    caps->conventions_validated = 1;
    caps->mask_validated = 1; caps->rr_validated = 0;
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
