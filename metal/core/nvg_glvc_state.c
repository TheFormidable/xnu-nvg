/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core: the pipeline-state keys of a GLVC from a Metal render pipeline (nvg_glvc_state.h). Each rule below is the
 * pb32 measurement it comes from; metal/core/test_core.c checks the output byte for byte against the driver's text of
 * every pb32 configuration (metal/caps/glvc-state-pb32.txt). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "nvg_core.h"
#include "nvg_glvc_state.h"

enum { MTL_BLEND_COLOR = 11, MTL_ONE_MINUS_BLEND_COLOR = 12, MTL_OP_MAX = 4 };
enum { MTL_RGBA8_UNORM = 70, MTL_RGBA8_UNORM_SRGB = 71, MTL_BGRA8_UNORM = 80, MTL_RGB10A2_UNORM = 90, MTL_RGBA16_FLOAT = 115 };

uint32_t nvg_color_components(uint32_t mtl)
{
    const struct nvg_format *f = nvg_format_lookup(mtl);
    if (!f || (f->cls != NVG_FMT_PLAIN && f->cls != NVG_FMT_APPLE) || (f->flags & (NVG_FMT_HAS_DEPTH | NVG_FMT_HAS_STENCIL)))
        return 0;
    /* the channel letters before the first other character: RG11B10Float, BGR10A2Unorm, B5G6R5Unorm, BGRA10_XR */
    uint32_t c = 0;
    for (const char *p = f->name; *p; p++) {
        if (*p >= '0' && *p <= '9') continue;
        if (*p == 'R') c |= 1; else if (*p == 'G') c |= 2; else if (*p == 'B') c |= 4; else if (*p == 'A') c |= 8;
        else break;
    }
    return c;
}

/* MTLColorWriteMask (R 8, G 4, B 2, A 1) as components (R 1, G 2, B 4, A 8) */
static uint32_t write_components(uint32_t m)
{
    return (m & NVG_MTL_WRITE_RED ? 1u : 0) | (m & NVG_MTL_WRITE_GREEN ? 2u : 0) | (m & NVG_MTL_WRITE_BLUE ? 4u : 0) |
           (m & NVG_MTL_WRITE_ALPHA ? 8u : 0);
}

/* The blend states pb32 put through the driver, with what it wrote for each; anything else blending is None, Unused. */
static const struct {
    uint32_t fmt, src_rgb, dst_rgb, rgb_op, src_a, dst_a, a_op;
    uint8_t mode, format;
} measured[] = {
#define ALPHA NVG_MTL_BLEND_SOURCE_ALPHA, NVG_MTL_BLEND_ONE_MINUS_SOURCE_ALPHA, NVG_MTL_BLEND_OP_ADD, \
              NVG_MTL_BLEND_SOURCE_ALPHA, NVG_MTL_BLEND_ONE_MINUS_SOURCE_ALPHA, NVG_MTL_BLEND_OP_ADD
#define ADDITIVE NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_OP_ADD, NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_OP_ADD
    { MTL_RGBA8_UNORM, ALPHA, NVG_BLENDOPT_ALPHA_ZERO, NVG_BLENDFMT_UNORM8 },                    /* c001 */
    { MTL_BGRA8_UNORM, ALPHA, NVG_BLENDOPT_ALPHA_ZERO, NVG_BLENDFMT_UNORM8 },                    /* c009 */
    { MTL_RGB10A2_UNORM, ALPHA, NVG_BLENDOPT_ALPHA_ZERO, NVG_BLENDFMT_UNORM10 },                /* c011 */
    { MTL_RGBA8_UNORM_SRGB, ALPHA, NVG_BLENDOPT_NONE, NVG_BLENDFMT_UNUSED },                    /* c010 */
    { MTL_RGBA8_UNORM, ADDITIVE, NVG_BLENDOPT_ALPHA_AND_COLOR_ZERO, NVG_BLENDFMT_UNORM8 },      /* c013 */
    { MTL_RGBA16_FLOAT, ADDITIVE, NVG_BLENDOPT_ALPHA_AND_COLOR_ZERO, NVG_BLENDFMT_FP16 },       /* c006 */
    { MTL_RGBA8_UNORM, MTL_BLEND_COLOR, MTL_ONE_MINUS_BLEND_COLOR, NVG_MTL_BLEND_OP_ADD,        /* c014 */
      NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_ZERO, NVG_MTL_BLEND_OP_ADD, NVG_BLENDOPT_NONE, NVG_BLENDFMT_UNORM8 },
    { MTL_RGBA8_UNORM, NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_ZERO, MTL_OP_MAX,                       /* c015 */
      NVG_MTL_BLEND_ONE, NVG_MTL_BLEND_ZERO, MTL_OP_MAX, NVG_BLENDOPT_NONE, NVG_BLENDFMT_UNUSED },
#undef ALPHA
#undef ADDITIVE
};

void nvg_glvc_fragment_state(const struct nvg_render_state *rs, struct nvg_glvc_state *out)
{
    memset(out, 0, sizeof *out);
    out->has_depth_stencil_writes = rs->depth_write || rs->stencil_write;               /* c023, c025, c026; c024 not */
    out->per_sample_shading = rs->per_sample != 0;                                      /* c033 (4x) */
    if (rs->per_sample && rs->samples <= 1) out->unmeasured = 1;
    /* the blend optimizations were measured with one sample, no alpha to coverage, no depth or stencil writes and no
     * per-sample shading; under anything else the driver may weigh them differently, and None is always correct */
    int plain = rs->samples <= 1 && !rs->alpha_to_coverage && !out->has_depth_stencil_writes && !rs->per_sample;
    uint32_t n = rs->color_count > 8 ? 8 : rs->color_count;
    for (uint32_t t = 0; t < 8; t++) {
        out->blend_mode[t] = NVG_BLENDOPT_UNUSED;
        out->blend_format[t] = NVG_BLENDFMT_UNUSED;
        if (t >= n) continue;                                                           /* c000: past the count */
        const struct nvg_color_attachment_state *a = &rs->color[t];
        uint32_t comps = nvg_color_components(a->pixel_format);
        out->fragment_output_mask |= (comps & write_components(a->write_mask)) << (4 * t);   /* c002-c005, c020-c022 */
        if (!a->write_mask) continue;                                                   /* c020 target 6: Unused */
        out->blend_mode[t] = NVG_BLENDOPT_NONE;                                         /* c021: even without a format */
        if (!a->blending) continue;
        int hit = 0;
        if (plain && comps && write_components(a->write_mask) == 0xf)                   /* measured with every channel written */
            for (size_t i = 0; i < sizeof measured / sizeof *measured; i++)
                if (measured[i].fmt == a->pixel_format && measured[i].src_rgb == a->src_rgb && measured[i].dst_rgb == a->dst_rgb &&
                    measured[i].rgb_op == a->rgb_op && measured[i].src_a == a->src_alpha && measured[i].dst_a == a->dst_alpha &&
                    measured[i].a_op == a->alpha_op) {
                    out->blend_mode[t] = measured[i].mode;
                    out->blend_format[t] = measured[i].format;
                    hit = 1;
                    break;
                }
        if (!hit) out->unmeasured = 1;
    }
}

void nvg_glvc_pre_raster_state(const struct nvg_render_state *rs, const struct nvg_fragment_reads *reads, struct nvg_glvc_state *out)
{
    memset(out, 0, sizeof *out);
    out->fragment_output_mask = 0xffffffffu;
    if (!rs->rasterization) return;                                                     /* c031: all zero */
    for (int w = 0; w < 8; w++) out->dead_output[w] = 0xffffffffu;
    /* the position: w always live (every configuration), x and y with per-sample shading (c033); z and a read of the
     * fragment's position were not swept, so a read of it keeps what it reads live and is reported unmeasured */
    uint32_t pos = 8u | (rs->per_sample ? 3u : 0);
    if (reads) {
        pos |= reads->frag_coord & 0xf;
        if (reads->frag_coord || reads->point_coord || reads->builtins) out->unmeasured = 1;
        for (uint32_t i = 0; i < reads->count && i < 32; i++) {
            uint32_t slot = 19 + reads->in[i].location;                                 /* location L at slot 19 + L (c028) */
            if (slot >= 64) { out->unmeasured = 1; continue; }
            out->dead_output[slot / 8] &= ~((reads->in[i].read & 0xfu) << (4 * (slot % 8)));
        }
    }
    out->dead_output[0] &= ~pos;
}

/* LLVM YAML I/O, as the driver's GLVC writer: a key padded to 16 columns, flow sequences wrapped past column 70 */
struct w { char *p; size_t cap, n; };
#if defined(__GNUC__)
static void put(struct w *w, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#endif
static void put(struct w *w, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(w->n < w->cap ? w->p + w->n : NULL, w->n < w->cap ? w->cap - w->n : 0, fmt, ap);
    va_end(ap);
    if (k > 0) w->n += (size_t)k;
}
static void key(struct w *w, int indent, const char *k)
{
    size_t len = strlen(k);
    put(w, "%*s%s:%s", indent, "", k, len < 16 ? "                " + len : " ");
}

static const char *const mode_name[] = { "NVBlendOptUnused", "NVBlendOptNone", "NVBlendOptAlphaZero", "NVBlendOptAlphaAndColorZero" };
static const char *const fmt_name[] = { "NVBlendOptRTFormatUnused", "NVBlendOptRTFormatUnorm8", "NVBlendOptRTFormatUnorm10",
                                        "NVBlendOptRTFormatFP16" };

static const char *const key_names[NVG_GLVC_NKEYS][2] = {
    { "dp", "perSampleShading" }, { "dp", "fragmentOutputMask" }, { "dp", "numDeadOutputMask" }, { "dp", "deadOutputMask" },
    { "dp", "blendOptMode" }, { "dp", "blendOptEpsilon" }, { "dp", "blendOptNumParams" }, { "dp", "blendOptParams" },
    { "dp", "blendOptHasDepthStencilWrites" }, { "cgopts", "vertexMode" } };
const char *nvg_glvc_key_section(int k) { return k >= 0 && k < NVG_GLVC_NKEYS ? key_names[k][0] : NULL; }
const char *nvg_glvc_key_name(int k) { return k >= 0 && k < NVG_GLVC_NKEYS ? key_names[k][1] : NULL; }

size_t nvg_glvc_state_block(const struct nvg_glvc_state *s, int stage, int k, char *out, size_t cap)
{
    struct w w = { out, cap, 0 };
    if (cap) out[0] = 0;
    int frag = stage == NVG_GLVC_FRAGMENT;
    switch (k) {
    case NVG_GLVC_PER_SAMPLE_SHADING:
        key(&w, 2, "perSampleShading"); put(&w, "%s\n", s->per_sample_shading ? "true" : "false"); break;
    case NVG_GLVC_FRAGMENT_OUTPUT_MASK:
        key(&w, 2, "fragmentOutputMask"); put(&w, "0x%08X\n", frag ? s->fragment_output_mask : 0xffffffffu); break;
    case NVG_GLVC_NUM_DEAD_OUTPUT_MASK:
        key(&w, 2, "numDeadOutputMask"); put(&w, "0x%08X\n", 8u); break;
    case NVG_GLVC_DEAD_OUTPUT_MASK: {
        key(&w, 2, "deadOutputMask");
        size_t line = 0, start = w.n;          /* the block starts a line; start is the flow sequence's column */
        put(&w, "[ ");
        for (int i = 0; i < 8; i++) {
            if (i) put(&w, ", ");
            if (w.n - line > 70) { put(&w, "\n"); line = w.n; put(&w, "%*s  ", (int)start, ""); }
            put(&w, "%u", frag ? 0u : s->dead_output[i]);
        }
        put(&w, " ]\n");
        break;
    }
    case NVG_GLVC_BLEND_OPT_MODE:
        key(&w, 2, "blendOptMode"); put(&w, "NVBlendOptNone\n"); break;
    case NVG_GLVC_BLEND_OPT_EPSILON:
        key(&w, 2, "blendOptEpsilon"); put(&w, "0x%08X\n", 0u); break;
    case NVG_GLVC_BLEND_OPT_NUM_PARAMS:
        key(&w, 2, "blendOptNumParams"); put(&w, "%d\n", frag ? 8 : 0); break;
    case NVG_GLVC_BLEND_OPT_PARAMS:
        if (!frag) return 0;
        key(&w, 2, "blendOptParams"); put(&w, "\n");
        for (int t = 0; t < 8; t++) {
            put(&w, "    - "); key(&w, 0, "mode"); put(&w, "%s\n", mode_name[s->blend_mode[t] & 3]);
            key(&w, 6, "format"); put(&w, "%s\n", fmt_name[s->blend_format[t] & 3]);
        }
        break;
    case NVG_GLVC_BLEND_OPT_HAS_DS_WRITES:
        key(&w, 2, "blendOptHasDepthStencilWrites"); put(&w, "%s\n", frag && s->has_depth_stencil_writes ? "true" : "false"); break;
    case NVG_GLVC_VERTEX_MODE:
        key(&w, 2, "vertexMode"); put(&w, "NVVM_VERTEX_MODE_AB\n"); break;
    default:
        return 0;
    }
    return w.n;
}
