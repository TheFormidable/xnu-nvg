/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the MetalFX -> NGX translation (nvg_mfx.c). No GPU, no NGX: the caps fixture is the optimal-settings
 * table NGX 620.70.06 returned on the RTX 5050 for 1920x1080 (tools/cuinit/runs/s148-ngx3a..e/probe.log, 20 identical runs). */
#include "nvg_mfx.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static struct nvg_mfx_ngx_caps fixture(void)
{
    struct nvg_mfx_ngx_caps c;
    memset(&c, 0, sizeof c);
    c.out_w = 1920; c.out_h = 1080;
    /* "optimal settings 1920x1080 pq N -> 0x1 render WxH (min WxH max WxH)" */
    struct nvg_mfx_ngx_mode perf = { 1, 960, 540, 960, 540, 1920, 1080 }, bal = { 1, 1114, 626, 960, 540, 1920, 1080 },
                            uperf = { 1, 640, 360, 640, 360, 640, 360 }, dlaa = { 1, 1920, 1080, 1901, 1069, 1920, 1080 };
    c.sr[NVG_NGX_PQ_MAX_PERF] = perf; c.sr[NVG_NGX_PQ_BALANCED] = bal;
    c.sr[NVG_NGX_PQ_ULTRA_PERFORMANCE] = uperf; c.sr[NVG_NGX_PQ_DLAA] = dlaa;
    /* pq 2 (Quality) was not queried in those runs: absent, never guessed. pq 4 (UltraQuality) answered 0x0. */
    memcpy(c.rr, c.sr, sizeof c.rr);   /* stand-in for the test only: RR's own table is still to be queried (§6) */
    c.sr_available = c.rr_available = c.fg_available = 1;
    c.fg_multi_frame_max = 3;
    c.jitter_sign = 1;
    return c;
}

static struct nvg_mfx_scaler_desc scaler(uint32_t in_w, uint32_t in_h)
{
    struct nvg_mfx_scaler_desc d;
    memset(&d, 0, sizeof d);
    d.color_fmt = 115; d.depth_fmt = 252; d.motion_fmt = 65; d.output_fmt = 115;   /* RGBA16F, D32F, RG16F, RGBA16F */
    d.in_w = in_w; d.in_h = in_h; d.out_w = 1920; d.out_h = 1080;
    return d;
}

static void mul(const float a[16], const float b[16], float o[16])   /* row-major */
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) { float s = 0; for (int k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c]; o[r * 4 + c] = s; }
}
static void row_times(const float v[4], const float m[16], float o[4])   /* v * M, row-major */
{
    for (int c = 0; c < 4; c++) { o[c] = 0; for (int k = 0; k < 4; k++) o[c] += v[k] * m[k * 4 + c]; }
}

static void test_modes(void)
{
    struct nvg_mfx_ngx_caps c = fixture();
    CHECK(nvg_mfx_pick_mode(c.sr, 960, 540, 960, 540, 1920, 1080) == NVG_NGX_PQ_MAX_PERF, "2x -> Performance");
    CHECK(nvg_mfx_pick_mode(c.sr, 1114, 626, 1114, 626, 1920, 1080) == NVG_NGX_PQ_BALANCED, "1.72x -> Balanced");
    CHECK(nvg_mfx_pick_mode(c.sr, 1280, 720, 1280, 720, 1920, 1080) == NVG_NGX_PQ_BALANCED,
          "1.5x: Quality was not measured, Balanced's range holds 1280x720 and its optimum is the closest");
    CHECK(nvg_mfx_pick_mode(c.sr, 640, 360, 640, 360, 1920, 1080) == NVG_NGX_PQ_ULTRA_PERFORMANCE, "3x -> UltraPerformance");
    CHECK(nvg_mfx_pick_mode(c.sr, 1920, 1080, 1920, 1080, 1920, 1080) == NVG_NGX_PQ_DLAA, "1x -> DLAA");
    CHECK(nvg_mfx_pick_mode(c.sr, 1920, 1080, 1600, 900, 1920, 1080) == -1, "DLAA cannot follow content down to 1600x900");
    CHECK(nvg_mfx_pick_mode(c.sr, 1280, 720, 640, 360, 1920, 1080) == -1, "no mode spans 640..1280 wide content");
    CHECK(nvg_mfx_pick_mode(c.sr, 480, 270, 480, 270, 1920, 1080) == -1, "4x is below every mode");
    c.sr[NVG_NGX_PQ_DLAA].present = 0;
    CHECK(nvg_mfx_pick_mode(c.sr, 1920, 1080, 1920, 1080, 1920, 1080) == -1, "DLAA absent -> none, never a guess");
}

static void test_scaler_plan(void)
{
    struct nvg_mfx_ngx_caps c = fixture();
    struct nvg_mfx_scaler_desc d = scaler(960, 540);
    struct nvg_mfx_dlss_plan p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_PENDING && p.feature == NVG_MFX_NGX_SR && p.pq == NVG_NGX_PQ_MAX_PERF,
          "unvalidated conventions keep the plan PENDING (got %d pq %d)", p.check.verdict, p.pq);
    CHECK(p.flags == (NVG_NGX_DLSS_MV_LOW_RES | NVG_NGX_DLSS_IS_HDR), "flags 0x%x", p.flags);
    c.conventions_validated = 1;
    d.depth_reversed = 1; d.auto_exposure = 1;
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK, "validated -> OK (%s)", p.check.why ? p.check.why : "");
    CHECK(p.flags == (NVG_NGX_DLSS_MV_LOW_RES | NVG_NGX_DLSS_IS_HDR | NVG_NGX_DLSS_DEPTH_INVERTED | NVG_NGX_DLSS_AUTO_EXPOSURE),
          "reversed depth and auto exposure flags 0x%x", p.flags);
    CHECK((p.flags & 0x42u) == 0x42u, "includes the probe's validated 0x42 (MVLowRes | AutoExposure)");
    d = scaler(960, 540); d.color_fmt = 80;   /* BGRA8Unorm: LDR */
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK && !(p.flags & NVG_NGX_DLSS_IS_HDR), "8-bit color is not HDR");
    /* dynamic resolution: 1.5x..2x of 1080p = 960..1280 wide inside an input of 1280x720 */
    d = scaler(1280, 720); d.content_props_enabled = 1; d.content_min_scale = 1.5f; d.content_max_scale = 2.0f;
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK && p.content_min_w == 960 && p.content_min_h == 540 && p.pq == NVG_NGX_PQ_BALANCED,
          "dynamic range 960..1280 -> Balanced (got %d pq %d min %ux%u)", p.check.verdict, p.pq, p.content_min_w, p.content_min_h);
    d.content_max_scale = 3.0f;
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_UNSUPPORTED, "640..1280 content: no NGX mode, Apple's implementation keeps it");
    d.content_min_scale = 0.5f;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_INVALID, "min scale below 1");
    d = scaler(1280, 720); d.content_props_enabled = 1; d.content_min_scale = 1.2f; d.content_max_scale = 2.0f;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_INVALID, "content larger than the input texture");
    /* DLAA */
    d = scaler(1920, 1080);
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK && p.pq == NVG_NGX_PQ_DLAA, "1:1 -> DLAA");
    /* refusals */
    d = scaler(960, 540); d.output_fmt = 81;   /* BGRA8Unorm_sRGB: no storage image */
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "sRGB output is not a storage image");
    d = scaler(960, 540); d.motion_fmt = 115;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "RGBA motion refused");
    d = scaler(960, 540); d.depth_fmt = 70;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "RGBA8 depth refused");
    d = scaler(960, 540); d.color_fmt = 186;   /* ASTC_4x4_sRGB: no Vulkan format here */
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "ASTC color refused");
    d = scaler(1920, 1080); d.out_w = 960;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_INVALID, "downscale is invalid");
    d = scaler(960, 540); d.out_w = 2560; d.out_h = 1440;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_INVALID, "caps for another output size");
    c.sr_available = 0;
    d = scaler(960, 540);
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "SR unavailable");
    c.sr_available = 1; c.sr[NVG_NGX_PQ_ULTRA_QUALITY].present = 0;
    d = scaler(1477, 831);   /* 1.3x, UltraQuality's ratio: inside Balanced's measured range */
    p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK && p.pq == NVG_NGX_PQ_BALANCED, "1.3x served by Balanced's range, never by UltraQuality");
}

static void test_rr_plan(void)
{
    struct nvg_mfx_ngx_caps c = fixture();
    c.conventions_validated = 1; c.rr_validated = 1;
    struct nvg_mfx_scaler_desc m = scaler(960, 540);
    CHECK(nvg_mfx_plan_scaler(&m, &c).check.verdict == NVG_OK, "SR on with H1/H2 measured");
    m.reactive_mask_enabled = 1; m.reactive_fmt = 10;
    CHECK(nvg_mfx_plan_scaler(&m, &c).check.verdict == NVG_PENDING, "reactive mask pending until H3 is measured");
    c.mask_validated = 1;
    CHECK(nvg_mfx_plan_scaler(&m, &c).check.verdict == NVG_OK, "reactive mask once H3 is measured");
    c.mask_validated = 0;
    struct nvg_mfx_scaler_desc d = scaler(960, 540);
    d.denoised = 1;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_INVALID, "RR without guide buffers");
    d.normal_fmt = 115; d.diffuse_albedo_fmt = 70; d.specular_albedo_fmt = 70; d.roughness_fmt = 25;
    struct nvg_mfx_dlss_plan p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(p.check.verdict == NVG_OK && p.feature == NVG_MFX_NGX_RR && p.roughness_mode == NVG_NGX_ROUGHNESS_UNPACKED &&
          p.depth_type == NVG_NGX_DEPTH_HW && p.denoise_mode == NVG_NGX_DENOISE_DL_UNIFIED, "RR plan");
    c.rr_validated = 0;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_PENDING, "RR pending until H4 is measured");
    c.rr_validated = 1;
    d.transparency_overlay_enabled = 1;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_PENDING, "transparency overlay pending");
    d.transparency_overlay_enabled = 0; d.denoise_strength_mask_enabled = 1;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_PENDING, "strength mask pending");
    d.denoise_strength_mask_enabled = 0; c.rr_available = 0;
    CHECK(nvg_mfx_plan_scaler(&d, &c).check.verdict == NVG_UNSUPPORTED, "RR unavailable");
}

static void test_scaler_eval(void)
{
    struct nvg_mfx_ngx_caps c = fixture();
    c.conventions_validated = 1;
    struct nvg_mfx_scaler_desc d = scaler(1280, 720);
    d.content_props_enabled = 1; d.content_min_scale = 1.5f; d.content_max_scale = 2.0f;
    struct nvg_mfx_dlss_plan p = nvg_mfx_plan_scaler(&d, &c);
    struct nvg_mfx_scaler_frame f;
    memset(&f, 0, sizeof f);
    f.jitter_x = 0.25f; f.jitter_y = -0.125f; f.mv_scale_x = 1280.0f; f.mv_scale_y = -720.0f; f.pre_exposure = 1.0f;
    f.content_w = 1100; f.content_h = 619; f.reset = 1; f.has_exposure_texture = 1;
    struct nvg_mfx_dlss_eval e = nvg_mfx_eval_scaler(&p, &f, &c);
    CHECK(e.check.verdict == NVG_OK && e.subrect_w == 1100 && e.subrect_h == 619 && e.reset == 1, "dynamic subrect");
    CHECK(e.jitter_x == 0.25f && e.jitter_y == -0.125f && e.mv_scale_x == 1280.0f && e.mv_scale_y == -720.0f,
          "jitter and motion scale pass through with sign +1");
    CHECK(e.use_exposure_texture && e.exposure_scale == 1.0f, "exposure texture used without auto exposure");
    c.jitter_sign = -1;
    e = nvg_mfx_eval_scaler(&p, &f, &c);
    CHECK(e.jitter_x == -0.25f && e.jitter_y == 0.125f, "jitter sign -1");
    c.jitter_sign = 0;
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_INVALID, "jitter sign must be chosen");
    c.jitter_sign = 1;
    f.content_w = 900;
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_INVALID, "content below the descriptor's range");
    f.content_w = 1300;
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_INVALID, "content above the input texture");
    f.content_w = 1100; f.pre_exposure = 0.0f;
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_INVALID, "preExposure 0");
    f.pre_exposure = 1.0f; f.jitter_x = NAN;
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_INVALID, "NaN jitter");
    /* auto exposure ignores the exposure texture, as MetalFX documents */
    d.auto_exposure = 1; p = nvg_mfx_plan_scaler(&d, &c); f.jitter_x = 0.0f;
    e = nvg_mfx_eval_scaler(&p, &f, &c);
    CHECK(e.check.verdict == NVG_OK && !e.use_exposure_texture, "auto exposure: no exposure texture");
    /* a refused plan stays refused at encode */
    d.motion_fmt = 115; p = nvg_mfx_plan_scaler(&d, &c);
    CHECK(nvg_mfx_eval_scaler(&p, &f, &c).check.verdict == NVG_UNSUPPORTED, "refusal carries to encode");
}

static void test_matrices(void)
{
    /* simd_float4x4 memory -> DLSS: a column-major M used as M * v equals the same floats used as v * N, row-major */
    float simd[16], dlss[16];
    for (int i = 0; i < 16; i++) simd[i] = (float)(i * 3 % 7) - 2.5f + (float)i;
    nvg_mfx_matrix_from_simd(simd, dlss);
    float v[4] = { 0.5f, -1.0f, 2.0f, 1.0f }, a[4], b[4];
    for (int r = 0; r < 4; r++) { a[r] = 0; for (int c = 0; c < 4; c++) a[r] += simd[c * 4 + r] * v[c]; }   /* M * v */
    row_times(v, dlss, b);                                                                            /* v * N */
    int same = 1;
    for (int i = 0; i < 4; i++) same &= fabsf(a[i] - b[i]) < 1e-5f;
    CHECK(same, "simd M*v == DLSS v*N");

    float m[16], inv[16], id[16];
    const float n = 0.1f, f = 1000.0f;
    for (int rev = 0; rev < 2; rev++) {
        CHECK(!nvg_mfx_perspective(1.5707964f, 16.0f / 9.0f, n, f, rev, m, inv), "perspective");
        mul(m, inv, id);
        int ok = 1;
        for (int i = 0; i < 16; i++) ok &= fabsf(id[i] - ((i % 5) == 0 ? 1.0f : 0.0f)) < 1e-3f;
        CHECK(ok, "P * P^-1 == I (reversed %d)", rev);
        float pn[4] = { 0, 0, n, 1 }, pf[4] = { 0, 0, f, 1 }, cn[4], cf[4];
        row_times(pn, m, cn); row_times(pf, m, cf);
        CHECK(fabsf(cn[2] / cn[3] - (rev ? 1.0f : 0.0f)) < 1e-4f && fabsf(cf[2] / cf[3] - (rev ? 0.0f : 1.0f)) < 1e-4f,
              "near/far map to %s (reversed %d)", rev ? "1/0" : "0/1", rev);
    }
    /* 90 degrees and 16:9 is the probe's matrix (validated FG run) with its aspect */
    nvg_mfx_perspective(1.5707964f, 16.0f / 9.0f, n, f, 0, m, inv);
    CHECK(fabsf(m[0] - 9.0f / 16.0f) < 1e-5f && fabsf(m[5] - 1.0f) < 1e-5f && m[11] == 1.0f &&
          fabsf(m[10] - f / (f - n)) < 1e-6f && fabsf(m[14] + n * f / (f - n)) < 1e-4f, "matches the probe's perspective()");
    CHECK(nvg_mfx_perspective(0.0f, 1.0f, n, f, 0, m, inv) && nvg_mfx_perspective(1.0f, 1.0f, f, n, 0, m, inv) &&
          nvg_mfx_perspective(1.0f, 0.0f, n, f, 0, m, inv), "degenerate frusta refused");
}

static void test_fi(void)
{
    struct nvg_mfx_ngx_caps c = fixture();
    struct nvg_mfx_fi_desc d;
    memset(&d, 0, sizeof d);
    d.color_fmt = 80; d.output_fmt = 80; d.depth_fmt = 252; d.motion_fmt = 65; d.ui_fmt = 80;
    d.in_w = 960; d.in_h = 540; d.out_w = 1920; d.out_h = 1080;
    struct nvg_mfx_fg_plan p = nvg_mfx_plan_fi(&d, &c);
    CHECK(p.check.verdict == NVG_PENDING && p.width == 1920 && p.internal_w == 960 && p.backbuffer_vk_format == 44 &&
          p.multi_frame_count == 1 && !p.color_hdr, "FG plan (BGRA8 -> VK_FORMAT_B8G8R8A8_UNORM 44), 2x only");
    c.conventions_validated = 1;
    CHECK(nvg_mfx_plan_fi(&d, &c).check.verdict == NVG_PENDING, "FG stays off with SR's conventions alone");
    c.fg_validated = 1;   /* the mapping itself, as a test only: the stack never sets it */
    p = nvg_mfx_plan_fi(&d, &c);
    CHECK(p.check.verdict == NVG_OK, "validated FG plan");
    struct nvg_mfx_fi_frame f;
    memset(&f, 0, sizeof f);
    f.fov_deg = 90.0f; f.aspect = 16.0f / 9.0f; f.near_plane = 0.1f; f.far_plane = 1000.0f; f.delta_time_s = 1.0f / 60;
    f.mv_scale_x = 1.0f; f.mv_scale_y = 1.0f; f.has_ui = 1; f.ui_composited = 1;
    struct nvg_mfx_fg_eval e = nvg_mfx_eval_fi(&p, &f, 7, &c);
    CHECK(e.check.verdict == NVG_OK && fabsf(e.fov_rad - 1.5707964f) < 1e-6f && e.camera_motion_included == 1 &&
          e.frame_id == 7 && e.multi_frame_count == 1 && e.ui == NVG_MFX_UI_IN_BACKBUFFER, "FG eval, degrees -> radians");
    CHECK(e.clip_to_prev_clip[0] == 1.0f && e.clip_to_prev_clip[15] == 1.0f && e.clip_to_prev_clip[1] == 0.0f, "identity camera motion");
    f.ui_composited = 0;
    CHECK(nvg_mfx_eval_fi(&p, &f, 8, &c).check.verdict == NVG_PENDING, "uncomposited UI pending (compose pass)");
    f.has_ui = 0; f.depth_reversed = 1;
    e = nvg_mfx_eval_fi(&p, &f, 9, &c);
    CHECK(e.check.verdict == NVG_OK && e.ui == NVG_MFX_UI_NONE && e.depth_inverted == 1, "no UI, reversed depth");
    f.fov_deg = 180.0f;
    CHECK(nvg_mfx_eval_fi(&p, &f, 10, &c).check.verdict == NVG_INVALID, "fov 180 refused");
    f.fov_deg = 60.0f; f.near_plane = 0.0f;
    CHECK(nvg_mfx_eval_fi(&p, &f, 10, &c).check.verdict == NVG_INVALID, "near 0 refused");
    d.output_fmt = 115;
    CHECK(nvg_mfx_plan_fi(&d, &c).check.verdict == NVG_PENDING, "output format differs from color: pending");
    d.output_fmt = 80; d.in_w = 2560;
    CHECK(nvg_mfx_plan_fi(&d, &c).check.verdict == NVG_INVALID, "motion larger than output");
    d.in_w = 960; c.fg_available = 0;
    CHECK(nvg_mfx_plan_fi(&d, &c).check.verdict == NVG_UNSUPPORTED, "FG unavailable");
    c.fg_available = 1; d.color_fmt = d.output_fmt = 115;
    p = nvg_mfx_plan_fi(&d, &c);
    CHECK(p.check.verdict == NVG_OK && p.color_hdr && p.backbuffer_vk_format == 97, "HDR backbuffer RGBA16F (97)");
}

int main(void)
{
    test_modes();
    test_scaler_plan();
    test_rr_plan();
    test_scaler_eval();
    test_matrices();
    test_fi();
    printf("nvg_mfx: %d checks, %d failures\n", checks, fails);
    if (!fails) printf("MFX_NGX_TRANSLATION PASS (host only: nothing here is validated on the card)\n");
    return fails != 0;
}
