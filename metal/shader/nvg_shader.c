/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal's shader compiler: AIR -> NVVM -> S3 in one call (nvg_shader.h). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_core.h"
#include "nvg_shader.h"

struct nvg_shader {
    struct nvg_s3_compiler *cc;
    char *templates, *dp_templates;
    char opt[12];
};

static char *dup_str(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
static char *fmt(const char *f, ...) {
    va_list a, b;
    va_start(a, f); va_copy(b, a);
    int n = vsnprintf(NULL, 0, f, a);
    va_end(a);
    char *p = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (p) vsnprintf(p, (size_t)n + 1, f, b);
    va_end(b);
    return p;
}

struct nvg_shader *nvg_shader_create(struct nvg_s3_compiler *cc, const char *templates, const char *dp_templates, int opt) {
    struct nvg_shader *s = calloc(1, sizeof *s);
    if (!s || !cc || !templates || !dp_templates) { free(s); return NULL; }
    s->cc = cc;
    s->templates = dup_str(templates); s->dp_templates = dup_str(dp_templates);
    snprintf(s->opt, sizeof s->opt, "%d", opt);
    if (!s->templates || !s->dp_templates) { nvg_shader_destroy(s); return NULL; }
    return s;
}

void nvg_shader_destroy(struct nvg_shader *s) {
    if (!s) return;
    free(s->templates); free(s->dp_templates); free(s);
}

void nvg_shader_stage_free(struct nvg_shader_stage *st) {
    free(st->nvuc); free(st->glvc); free(st->links); free(st->error);
    memset(st, 0, sizeof *st);
}

static const char *const stage_name[] = { "kernel", "vertex", "fragment", "mesh", "object" };

int nvg_shader_stage_nvuc(struct nvg_shader *s, const struct nvg_shader_fn *fn, int stage, const struct nvg_render_state *rs,
                          const struct nvg_fragment_reads *reads, const char *link, struct nvg_shader_stage *out) {
    memset(out, 0, sizeof *out);
    if (stage < AIR2NVVM_KERNEL || stage > AIR2NVVM_OBJECT || (stage != AIR2NVVM_KERNEL && !rs) || fn->argc < 0) {
        out->error = dup_str("nvg_shader: a graphics stage needs the render state");
        return NVG_SHADER_WRONG_STAGE;
    }
    /* the pipeline-state keys first: the fragment's output mask is also air2nvvm's --output-mask (its twin's reads) */
    struct nvg_glvc_state gs;
    int gstage = NVG_GLVC_PRE_RASTER;
    if (stage == AIR2NVVM_FRAGMENT) { nvg_glvc_fragment_state(rs, &gs); gstage = NVG_GLVC_FRAGMENT; }
    else if (stage == AIR2NVVM_VERTEX || stage == AIR2NVVM_MESH) {
        struct nvg_render_state r = *rs;
        r.object_stage = stage == AIR2NVVM_MESH && rs->object_stage;   /* meshUsesTaskShader: mesh stages only */
        nvg_glvc_pre_raster_state(&r, reads, &gs);
    } else if (stage == AIR2NVVM_OBJECT) nvg_glvc_object_state(&gs);

    const char *a[64]; int n = 0;
    char ls[48], om[16];
    if (fn->entry) { a[n++] = "--entry"; a[n++] = fn->entry; }
    if (fn->local[0]) {
        snprintf(ls, sizeof ls, "%u,%u,%u", fn->local[0], fn->local[1] ? fn->local[1] : 1, fn->local[2] ? fn->local[2] : 1);
        a[n++] = "--local-size"; a[n++] = ls;
    }
    if (stage == AIR2NVVM_FRAGMENT) { snprintf(om, sizeof om, "0x%x", gs.fragment_output_mask); a[n++] = "--output-mask"; a[n++] = om; }
    if (stage == AIR2NVVM_VERTEX || stage == AIR2NVVM_FRAGMENT || stage == AIR2NVVM_MESH) {
        if (link && *link) { a[n++] = "--link"; a[n++] = link; }
        a[n++] = "--link-auto";
    }
    a[n++] = "--templates"; a[n++] = s->templates; a[n++] = "--dp-templates"; a[n++] = s->dp_templates;
    a[n++] = "--opt"; a[n++] = s->opt;
    if (fn->argc > (int)(sizeof a / sizeof *a) - n) { out->error = dup_str("nvg_shader: too many air2nvvm options"); return NVG_SHADER_WRONG_STAGE; }
    for (int i = 0; i < fn->argc; i++) a[n++] = fn->argv[i];

    struct air2nvvm_out t;
    int r = air2nvvm_translate(fn->air, fn->air_len, n, a, &t);
    if (r) {
        out->error = r == AIR2NVVM_REFUSED && t.error ? fmt("air2nvvm: %s", t.error) : fmt("air2nvvm_translate %d", r);
        air2nvvm_out_free(&t);
        return r == AIR2NVVM_NO_MEMORY ? NVG_SHADER_NO_MEMORY : NVG_SHADER_REFUSED;
    }
    out->info = t.info; out->links = t.links; t.links = NULL;
    if (t.info.stage != stage) {
        out->error = fmt("nvg_shader: %s is a %s function, not a %s one", fn->entry ? fn->entry : "the entry",
                         stage_name[t.info.stage], stage_name[stage]);
        air2nvvm_out_free(&t);
        return NVG_SHADER_WRONG_STAGE;
    }
    if (stage == AIR2NVVM_KERNEL) {   /* a compute GLVC keeps the template's state keys (pb28, pb33) */
        out->glvc = t.glvc; out->glvc_len = t.glvc_len; t.glvc = NULL;
    } else {
        size_t cap = t.glvc_len + 65536;
        out->glvc = malloc(cap);
        size_t gn = out->glvc ? nvg_glvc_with_state(t.glvc, t.glvc_len, &gs, gstage, out->glvc, cap) : 0;
        if (!gn || gn > cap) {
            out->error = dup_str(out->glvc ? "nvg_shader: the GLVC lacks a state key (not from the device templates)" : "no memory");
            air2nvvm_out_free(&t);
            return out->glvc ? NVG_SHADER_STATE : NVG_SHADER_NO_MEMORY;
        }
        out->glvc_len = gn;
    }
    air2nvvm_out_free(&t);
    int c = nvg_s3_compile(s->cc, out->glvc, out->glvc_len, &out->nvuc, &out->nvuc_len);
    if (c) { out->error = fmt("nvg_s3_compile %d", c); return c == NVG_S3_COMPILE_NO_MEMORY ? NVG_SHADER_NO_MEMORY : NVG_SHADER_COMPILE; }
    return NVG_SHADER_OK;
}

void nvg_shader_fragment_reads(const struct air2nvvm_info *f, struct nvg_fragment_reads *out) {
    memset(out, 0, sizeof *out);
    out->frag_coord = f->frag_coord; out->point_coord = f->point_coord; out->builtins = f->builtins;
    for (unsigned i = 0; i < f->n_twin && i < 32; i++) { out->in[i].location = f->twin[i].location; out->in[i].read = f->twin[i].read; }
    out->count = f->n_twin < 32 ? f->n_twin : 32;
}

void nvg_shader_twin_output(const struct nvg_render_state *rs, uint8_t *type, uint8_t *size) {
    uint32_t fmt0 = rs && rs->color_count ? rs->color[0].pixel_format : 0;
    const struct nvg_format *f = fmt0 ? nvg_format_lookup(fmt0) : NULL;
    uint32_t comp = fmt0 ? nvg_color_components(fmt0) : 0;
    unsigned k = 0;
    for (uint32_t c = comp; c; c &= c - 1) k++;
    *size = (uint8_t)(k ? k : 1);
    *type = NVG_S3_TWIN_F32;
    if (f && strstr(f->name, "Uint")) *type = NVG_S3_TWIN_U32;
    else if (f && strstr(f->name, "Sint")) *type = NVG_S3_TWIN_I32;
}

void nvg_shader_twin(const struct air2nvvm_info *f, const struct nvg_render_state *rs, struct nvg_s3_twin_spec *out) {
    memset(out, 0, sizeof *out);
    for (unsigned i = 0; i < f->n_twin && i < NVG_S3_TWIN_MAX_INPUTS; i++)
        out->in[out->n_inputs++] = (struct nvg_s3_twin_input){ f->twin[i].location, f->twin[i].size, f->twin[i].read,
                                                              f->twin[i].type, f->twin[i].interp, f->twin[i].aux };
    out->frag_coord = f->frag_coord; out->point_coord = f->point_coord; out->builtins = f->builtins;
    nvg_shader_twin_output(rs, &out->out_type, &out->out_size);
}

static VkResult fail_with(char **error, struct nvg_shader_stage *st, int code) {
    if (error) { *error = st->error; st->error = NULL; }
    (void)code;
    return VK_ERROR_INITIALIZATION_FAILED;
}

VkResult nvg_shader_compute_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci,
                                     const struct nvg_s3_id *layout, const struct nvg_shader_fn *kernel, VkPipeline *out,
                                     char **error) {
    if (error) *error = NULL;
    struct nvg_shader_stage k;
    int r = nvg_shader_stage_nvuc(s, kernel, AIR2NVVM_KERNEL, NULL, NULL, NULL, &k);
    if (r) { VkResult v = fail_with(error, &k, r); nvg_shader_stage_free(&k); return v; }
    VkResult v = nvg_s3_compute_pipeline(c, ci, layout, k.nvuc, k.nvuc_len, k.info.local, k.info.shared_bytes, out);
    if (v && error) {
        struct nvg_s3_stats sst; nvg_s3_ctx_stats(c, &sst);
        *error = fmt("nvg_s3_compute_pipeline %d: %s", (int)v, sst.why ? sst.why : "?");
    }
    nvg_shader_stage_free(&k);
    return v;
}

VkResult nvg_shader_render_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci,
                                    const struct nvg_s3_id *layout, const struct nvg_render_state *rs,
                                    const struct nvg_shader_fn *object, const struct nvg_shader_fn *vertex_or_mesh, int mesh,
                                    const struct nvg_shader_fn *fragment, VkPipeline *out, char **error) {
    if (error) *error = NULL;
    if ((object && !mesh) || !rs->object_stage != !object) {
        if (error) *error = dup_str("nvg_shader: an object function goes with a mesh function, and rs->object_stage says so");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    struct nvg_shader_stage f, v, o;
    memset(&v, 0, sizeof v); memset(&o, 0, sizeof o);
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
    int r = nvg_shader_stage_nvuc(s, fragment, AIR2NVVM_FRAGMENT, rs, NULL, NULL, &f);
    if (r) { res = fail_with(error, &f, r); goto done; }
    struct nvg_fragment_reads reads;
    nvg_shader_fragment_reads(&f.info, &reads);
    r = nvg_shader_stage_nvuc(s, vertex_or_mesh, mesh ? AIR2NVVM_MESH : AIR2NVVM_VERTEX, rs, &reads, f.links, &v);
    if (r) { res = fail_with(error, &v, r); goto done; }
    if (object && (r = nvg_shader_stage_nvuc(s, object, AIR2NVVM_OBJECT, rs, NULL, NULL, &o))) { res = fail_with(error, &o, r); goto done; }
    struct nvg_s3_twin_spec twin;
    nvg_shader_twin(&f.info, rs, &twin);
    res = object ? nvg_s3_task_pipeline(c, ci, layout, o.nvuc, o.nvuc_len, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, out)
                 : nvg_s3_graphics_pipeline(c, ci, layout, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, out);
    if (res && error) {
        struct nvg_s3_stats sst; nvg_s3_ctx_stats(c, &sst);
        *error = fmt("%s %d: %s", object ? "nvg_s3_task_pipeline" : "nvg_s3_graphics_pipeline", (int)res, sst.why ? sst.why : "?");
    }
done:
    nvg_shader_stage_free(&f); nvg_shader_stage_free(&v); nvg_shader_stage_free(&o);
    return res;
}
