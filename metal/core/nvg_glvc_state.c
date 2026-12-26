/* SPDX-License-Identifier: GPL-3.0-only */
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
    out->view_mask = rs->amplification > 1 ? (rs->amplification >= 32 ? 0xffffffffu : (1u << rs->amplification) - 1u) : 0;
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
    out->view_mask = rs->amplification > 1 ? (rs->amplification >= 32 ? 0xffffffffu : (1u << rs->amplification) - 1u) : 0;
    out->mesh_uses_task_shader = rs->object_stage != 0;                                 /* pb35 ctask */
    if (!rs->rasterization) return;                                                     /* c031: all zero */
    for (int w = 0; w < 8; w++) out->dead_output[w] = 0xffffffffu;
    /* the position: w always live (every configuration), x and y with per-sample shading (c033) and as the fragment
     * reads gl_FragCoord.xy (pb30: g.frag behind the mesh stage, the template model-5268); a read of z or w was not
     * measured, so it keeps what it reads live and is reported unmeasured */
    uint32_t pos = 8u | (rs->per_sample ? 3u : 0);
    if (reads) {
        pos |= reads->frag_coord & 0xf;
        if ((reads->frag_coord & ~3u) || reads->point_coord || (reads->builtins & ~NVG_FRAG_READS_PRIMITIVE_ID)) out->unmeasured = 1;
        /* the primitive id: slot 2 component 0 live (pb35 cprim: gp.frag behind gmp.mesh) */
        if (reads->builtins & NVG_FRAG_READS_PRIMITIVE_ID) out->dead_output[0] &= ~(1u << 8);
        for (uint32_t i = 0; i < reads->count && i < 32; i++) {
            uint32_t slot = 19 + reads->in[i].location;                                 /* location L at slot 19 + L (c028) */
            if (slot >= 64) { out->unmeasured = 1; continue; }
            out->dead_output[slot / 8] &= ~((reads->in[i].read & 0xfu) << (4 * (slot % 8)));
        }
    }
    out->dead_output[0] &= ~pos;
}

void nvg_glvc_object_state(struct nvg_glvc_state *out)
{
    memset(out, 0, sizeof *out);
    out->fragment_output_mask = 0xffffffffu;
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
    put(w, "%*s%s:%*s", indent, "", k, len < 16 ? (int)(16 - len) : 1, "");   /* padded to column 16 */
}

static const char *const mode_name[] = { "NVBlendOptUnused", "NVBlendOptNone", "NVBlendOptAlphaZero", "NVBlendOptAlphaAndColorZero" };
static const char *const fmt_name[] = { "NVBlendOptRTFormatUnused", "NVBlendOptRTFormatUnorm8", "NVBlendOptRTFormatUnorm10",
                                        "NVBlendOptRTFormatFP16" };

static const char *const key_names[NVG_GLVC_NKEYS][2] = {
    { "dp", "perSampleShading" }, { "dp", "fragmentOutputMask" }, { "dp", "numDeadOutputMask" }, { "dp", "deadOutputMask" },
    { "dp", "blendOptMode" }, { "dp", "blendOptEpsilon" }, { "dp", "blendOptNumParams" }, { "dp", "blendOptParams" },
    { "dp", "blendOptHasDepthStencilWrites" }, { "cgopts", "vertexMode" }, { "dp", "meshUsesTaskShader" },
    { "dp", "multiviewInShaderViewInstancing" }, { "cgopts", "multiviewMask" }, { "dp", "multiviewViewIndexFromLayer" } };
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
    case NVG_GLVC_MESH_USES_TASK_SHADER:
        key(&w, 2, "meshUsesTaskShader"); put(&w, "%s\n", !frag && s->mesh_uses_task_shader ? "true" : "false"); break;
    case NVG_GLVC_MULTIVIEW_IN_SHADER:
        key(&w, 2, "multiviewInShaderViewInstancing"); put(&w, "%s\n", s->view_mask ? "true" : "false"); break;
    case NVG_GLVC_MULTIVIEW_MASK:
        key(&w, 2, "multiviewMask"); put(&w, "0x%08X\n", frag ? 0u : s->view_mask); break;
    case NVG_GLVC_VIEW_INDEX_FROM_LAYER:   /* the driver's fragments of an instanced multiview pass (oracle omvf): view index = layer input */
        key(&w, 2, "multiviewViewIndexFromLayer"); put(&w, "%s\n", frag && s->view_mask ? "true" : "false"); break;
    default:
        return 0;
    }
    return w.n;
}

int nvg_glvc_view(const uint8_t *g, size_t n, struct nvg_glvc_view *v)
{
    if (n < 28 || g[0] != 4 || g[1] || g[2] || g[3]) return -1;
    uint32_t bc = (uint32_t)g[12] | (uint32_t)g[13] << 8 | (uint32_t)g[14] << 16 | (uint32_t)g[15] << 24;
    const uint8_t *nul = memchr(g + 24, 0, n - 24);
    if (!nul || bc > n - (size_t)(nul - g) - 1) return -1;
    v->yaml_end = (size_t)(nul - g);
    v->bc_len = bc;
    return 0;
}

/* the extent [a, z) of "  key:" and its continuation lines (three or more spaces) in section sec of y[0, n) */
static int key_extent(const char *y, size_t n, const char *sec, const char *k, size_t *a, size_t *z)
{
    size_t sl = strlen(sec), kl = strlen(k), i = 0, in = 0;
    while (i < n) {
        const char *eol = memchr(y + i, '\n', n - i);
        size_t next = eol ? (size_t)(eol - y) + 1 : n;
        if (y[i] != ' ' && y[i] != '\n') in = next - i > sl && !memcmp(y + i, sec, sl) && y[i + sl] == ':';
        else if (in && next - i > kl + 3 && y[i + 1] == ' ' && y[i + 2] != ' ' && !memcmp(y + i + 2, k, kl) && y[i + 2 + kl] == ':') {
            size_t j = next;
            while (j + 3 <= n && y[j] == ' ' && y[j + 1] == ' ' && y[j + 2] == ' ') {
                const char *nl = memchr(y + j, '\n', n - j);
                j = nl ? (size_t)(nl - y) + 1 : n;
            }
            *a = i; *z = j;
            return 0;
        }
        i = next;
    }
    return -1;
}

size_t nvg_glvc_with_state(const uint8_t *glvc, size_t n, const struct nvg_glvc_state *s, int stage, uint8_t *out, size_t cap)
{
    struct nvg_glvc_view v;
    if (nvg_glvc_view(glvc, n, &v)) return 0;
    const char *y = (const char *)glvc + 24;
    size_t yn = v.yaml_end - 24;
    struct span { size_t a, z; int k; } r[NVG_GLVC_NKEYS];
    int nr = 0;
    for (int k = 0; k < NVG_GLVC_NKEYS; k++) {
        char probe[8];
        size_t a, z;
        int want = nvg_glvc_state_block(s, stage, k, probe, sizeof probe) != 0;
        if (key_extent(y, yn, nvg_glvc_key_section(k), nvg_glvc_key_name(k), &a, &z)) {
            if (want) return 0;              /* the stage has this key and the GLVC lacks it */
            continue;
        }
        r[nr].a = a; r[nr].z = z; r[nr].k = want ? k : -1;   /* a key the stage does not have is removed */
        nr++;
    }
    for (int i = 1; i < nr; i++)                              /* in YAML order */
        for (int j = i; j > 0 && r[j].a < r[j - 1].a; j--) { struct span t = r[j]; r[j] = r[j - 1]; r[j - 1] = t; }
    size_t o = 0, at = 0;
#define EMIT(src, len) do { size_t l_ = (len); if (o + l_ <= cap) memcpy(out + o, (src), l_); o += l_; } while (0)
    EMIT(glvc, 24);
    for (int i = 0; i < nr; i++) {
        EMIT(y + at, r[i].a - at);
        if (r[i].k >= 0) {
            char blk[2048];
            size_t l = nvg_glvc_state_block(s, stage, r[i].k, blk, sizeof blk);
            if (l >= sizeof blk) return 0;
            EMIT(blk, l);
        }
        at = r[i].z;
    }
    EMIT(y + at, yn - at);
    EMIT(glvc + v.yaml_end, n - v.yaml_end);                  /* NUL, tables, bitcode */
#undef EMIT
    return o;
}
