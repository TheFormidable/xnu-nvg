/* SPDX-License-Identifier: GPL-3.0-only */
/* CPU check of the pipelines WindowServer makes (NVGMetal P10, F4 "D2"): every function of the system's Metal libraries
 * through the same plan NVGMetal runs before it calls the driver (nvg_shader_compute_plan / nvg_shader_render_plan:
 * AIR -> NVVM -> GLVC with the state keys -> NVIDIA's compiler -> NVuc -> the measured S3 state of the bundle's
 * layouts), then the S3 blob each would be (nvg_s3_blob_build, nvg_s3_blob_build_graphics_state: what
 * nvg_s3_pipeline hands the driver). Linux, the unmodified 620.85.02 libraries, no GPU.
 * Driven by ws_pipelines.py, which picks the function constants, the render states and the vertex/fragment pairs.
 *
 * usage:
 *   ws_pipelines list <metallib> <out dir>
 *       one line per function: "<index>\t<type>\t<name>\t<out dir>/<index>.air" (type: vertex, fragment, kernel, other),
 *       with each function's wrapped AIR written out (nvg_metallib, the frontal's reader)
 *   ws_pipelines run <lib dir> <templates> <dp templates> <compute layout dir> <graphics layout dir> < jobs
 *       one job per line, tab separated:
 *         K <id> <air> <entry> <fc|-|default>   (fc: air2nvvm --fc text; default: --fc-default)
 *         R <id> <vertex air> <vertex entry> <vertex fc> <fragment air> <fragment entry> <fragment fc> <render state>
 *       render state: "<MTLPixelFormat>:<blend 0|1>[,<format>:<blend>...]" (blend 1: Metal's premultiplied source over,
 *       one / one minus source alpha, add, as CoreAnimation composites); every attachment writes all channels.
 *         S <id> <air> <entry> <fc> <vertex|fragment>   one stage alone, to its NVuc (no pair to make a pipeline with)
 *       one result per job on stdout: "<id>\tOK\t<detail>" or "<id>\tFAIL\t<stage>\t<reason>"
 *   WSP_CC=<major>.<minor> (the compute capability NVGMetal reads from the driver) or WSP_CARD=<PCI id>: that generation
 *   ws_pipelines run ... <dump dir> < jobs
 *       the same, and for each job that fails after its stages compiled (S3 state or blob), each stage's NVuc and GLVC
 *       written as <dump dir>/<id>.<stage>.{nvuc,glvc} (id with every character but [A-Za-z0-9._-] as '_'), compiled
 *       again by nvg_shader_stage_nvuc the way the plan does, for whoever measures the missing S3 export
 *   ws_pipelines recipes <lib dir> <templates> <dp templates> <compute layout dir> <graphics layout dir> <recipes.nvgrc>...
 *       every stage an app really compiled (its NVGMetal journal, nvg_shader_recipes.h: the exact functions, function
 *       constants and render states) compiled again for the generation WSP_CC/WSP_CARD names, one line per recipe:
 *       "<journal>\t<entry>\t<stage>\tOK" for each that compiled, then per journal
 *       "RECIPES <journal> recipes N ok N failed N skipped N" (skipped: a journal of other struct sizes, or no AIR).
 *       The refused ones are nvg_shader's records (NVG_REFUSED_DIR=<dir>: <key>.job with the entry and the error):
 *       ws_pipelines_recipes.sh sets a new one per generation and prints them.
 *       Exit 0 when nothing failed, 1 when a recipe failed, 2 when a journal could not be read. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_shader.h"
#include "nvg_s3_blob.h"
#include "nvg_metallib.h"
#include "nvg_shader_recipes.h"

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = l > 0 ? malloc((size_t)l) : NULL;
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)l;
    return b;
}

static void put(const char *dir, const char *id, const char *stage, const char *ext, const uint8_t *b, size_t n)
{
    if (!b || !n) return;
    char name[512], p[1024]; size_t i = 0;
    for (; id[i] && i < sizeof name - 1; i++) {
        char c = id[i];
        name[i] = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ? c : '_';
    }
    name[i] = 0;
    snprintf(p, sizeof p, "%s/%s.%s.%s", dir, name, stage, ext);
    FILE *o = fopen(p, "wb");
    if (!o || fwrite(b, 1, n, o) != n || fclose(o)) fprintf(stderr, "write %s\n", p);
}

static void put_stage(const char *dir, const char *id, const char *stage, const struct nvg_shader_stage *st)
{
    put(dir, id, stage, "nvuc", st->nvuc, st->nvuc_len);
    put(dir, id, stage, "glvc", st->glvc, st->glvc_len);
}

/* a failed job's stages again, as the plan compiles them (it frees them when the S3 state is refused) */
static void dump_kernel(struct nvg_shader *s, const char *dir, const char *id, const struct nvg_shader_fn *fn)
{
    struct nvg_shader_stage k; memset(&k, 0, sizeof k);
    if (!nvg_shader_stage_nvuc(s, fn, AIR2NVVM_KERNEL, NULL, NULL, NULL, &k)) put_stage(dir, id, "kernel", &k);
    nvg_shader_stage_free(&k);
}

static void dump_render(struct nvg_shader *s, const char *dir, const char *id, const struct nvg_render_state *rs,
                        const struct nvg_shader_fn *vfn, const struct nvg_shader_fn *ffn)
{
    struct nvg_shader_stage v, f; memset(&v, 0, sizeof v); memset(&f, 0, sizeof f);
    if (!nvg_shader_stage_nvuc(s, ffn, AIR2NVVM_FRAGMENT, rs, NULL, NULL, &f)) {
        put_stage(dir, id, "fragment", &f);
        struct nvg_fragment_reads reads;
        nvg_shader_fragment_reads(&f.info, &reads);
        if (!nvg_shader_stage_nvuc(s, vfn, AIR2NVVM_VERTEX, rs, &reads, f.links, &v)) put_stage(dir, id, "vertex", &v);
    }
    nvg_shader_stage_free(&v); nvg_shader_stage_free(&f);
}

static int list(const char *lib, const char *dir)
{
    size_t n = 0; uint8_t *b = slurp(lib, &n);
    if (!b) { fprintf(stderr, "read %s\n", lib); return 2; }
    struct nvg_mtlb m; const char *why = NULL;
    if (nvg_mtlb_parse(b, n, &m, &why)) { fprintf(stderr, "%s: %s\n", lib, why ? why : "?"); free(b); return 2; }
    for (uint32_t i = 0; i < m.count; i++) {
        const struct nvg_mtlb_function *f = &m.fn[i];
        uint32_t t = nvg_mtlb_function_type(f->kind);
        const char *tn = t == 1 ? "vertex" : t == 2 ? "fragment" : t == 3 ? "kernel" : "other";
        char p[1024]; snprintf(p, sizeof p, "%s/%05u.air", dir, i);
        FILE *o = fopen(p, "wb");
        if (!o || fwrite(f->air, 1, f->air_size, o) != f->air_size || fclose(o)) { fprintf(stderr, "write %s\n", p); return 2; }
        printf("%u\t%s\t%s\t%s\n", i, tn, f->name, p);
    }
    nvg_mtlb_free(&m);
    free(b);
    return 0;
}

static void one_line(char *s) { for (; *s; s++) if (*s == '\n' || *s == '\t') *s = ' '; }

static int render_state(const char *spec, struct nvg_render_state *rs)
{
    memset(rs, 0, sizeof *rs);
    rs->samples = 1; rs->rasterization = 1;
    const char *p = spec;
    while (*p && rs->color_count < 8) {
        unsigned fmt = 0; int blend = 0, used = 0;
        if (sscanf(p, "%u:%d%n", &fmt, &blend, &used) != 2) return -1;
        struct nvg_color_attachment_state *a = &rs->color[rs->color_count++];
        a->pixel_format = fmt; a->write_mask = 0xf; a->blending = blend;
        if (blend) {   /* MTLBlendOperationAdd 0; MTLBlendFactorOne 1, OneMinusSourceAlpha 5 */
            a->rgb_op = a->alpha_op = 0;
            a->src_rgb = a->src_alpha = 1; a->dst_rgb = a->dst_alpha = 5;
        }
        p += used;
        if (*p == ',') p++;
    }
    /* WSP_SAMPLES=<n>, WSP_STENCIL=1, WSP_DEPTH=1: the same pipelines as an app draws them, multisampled or with a depth
     * and stencil attachment it writes (what the driver's compiler adds sections for) */
    const char *e;
    if ((e = getenv("WSP_SAMPLES")) && atoi(e) > 1) rs->samples = (uint32_t)atoi(e);
    if ((e = getenv("WSP_STENCIL")) && *e == '1') rs->stencil_write = 1;
    if ((e = getenv("WSP_DEPTH")) && *e == '1') rs->depth_write = 1;
    return rs->color_count ? 0 : -1;
}

/* WSP_NVUC_DIR=<dir>: every stage that compiled, as <dir>/<id>.<stage>.nvuc (the census of the opcodes a generation emits) */
static void keep_nvuc(const char *id, const char *stage, const uint8_t *uc, size_t n) {
    const char *d = getenv("WSP_NVUC_DIR");
    if (!d || !uc || !n) return;
    char p[1400], safe[600]; size_t k = 0;
    for (; id[k] && k + 1 < sizeof safe; k++) safe[k] = (isalnum((unsigned char)id[k]) || strchr("._-", id[k])) ? id[k] : '_';
    safe[k] = 0;
    snprintf(p, sizeof p, "%s/%s.%s.nvuc", d, safe, stage);
    FILE *f = fopen(p, "wb"); if (f) { fwrite(uc, 1, n, f); fclose(f); }
}

static int fc_args(char *fc, const char **argv)
{
    if (!strcmp(fc, "-")) return 0;
    if (!strcmp(fc, "default")) { argv[0] = "--fc-default"; return 1; }   /* every unset constant as 0 (classification) */
    argv[0] = "--fc"; argv[1] = fc;
    return 2;
}

/* recipes: each stage that compiled (nvg_shader_on_compiled) as one line; the refused ones are the records nvg_shader
 * keeps in NVG_REFUSED_DIR (<key>.job: stage, options, error), listed after each journal */
static const char *journal_name;
static void recipe_ok(void *ctx, int stage, const struct nvg_shader_fn *fn, const struct nvg_render_state *rs,
                      const struct nvg_fragment_reads *reads, const char *link)
{
    (void)ctx; (void)rs; (void)reads; (void)link;
    printf("%s\t%s\t%d\tOK\n", journal_name, fn && fn->entry ? fn->entry : "?", stage);
    fflush(stdout);
}

static int run(int argc, char **argv)
{
    if (argc < 7) return 2;
    const int recipes = !strcmp(argv[1], "recipes");
    const char *dump = !recipes && argc == 8 ? argv[7] : NULL;
    char p[1024];
    void *lookup = NULL, *getif = NULL;
    const size_t al = strlen(argv[2]);
    if (al > 6 && !strcmp(argv[2] + al - 6, ".dylib")) {
        /* macOS: the facade (libnvg_vulkan.dylib) maps the Linux libraries; no GPU, no RM (nvg_loader.c) */
        setenv("NVG_OFFLINE_COMPILE", "1", 1);
        void *f = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        void *(*vs)(const char *, const char *) = f ? (void *(*)(const char *, const char *))dlsym(f, "nvg_backend_vendor_symbol_v1") : NULL;
        if (vs) { lookup = vs("libnvidia-glvkspirv.so.620.85.02", "__nvvm_p9Q27wN5qg");
                  getif = vs("libnvidia-gpucomp.so.620.85.02", "nvGetCompilerInterface"); }
        if (!lookup || !getif) {
            const char *(*err)(void) = f ? (const char *(*)(void))dlsym(f, "nvg_backend_error_v1") : NULL;
            fprintf(stderr, "facade: %s\n", !f ? dlerror() : err ? err() : "no vendor symbols"); return 2;
        }
    } else {
        snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.85.02", argv[2]);
        void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL);
        snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.85.02", argv[2]);
        void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL);
        if (!gc || !gv) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 2; }
        lookup = dlsym(gv, "__nvvm_p9Q27wN5qg"); getif = dlsym(gc, "nvGetCompilerInterface");
    }
    struct nvg_s3_compiler *cc = nvg_s3_compiler_create((nvg_s3_lookup_fn)lookup, (nvg_s3_getif_fn)getif);
    struct nvg_shader *s = cc ? nvg_shader_create(cc, argv[3], argv[4], getenv("WSP_OPT") ? atoi(getenv("WSP_OPT")) : 2) : NULL;
    if (!s) { fprintf(stderr, "compiler refused\n"); return 2; }
    /* WSP_CARD=<PCI device id>: compile for that card's generation (0x2882: RTX 4060); none: the RTX 50 */
    if (getenv("WSP_CARD")) nvg_shader_set_card(s, (uint32_t)strtoul(getenv("WSP_CARD"), NULL, 0));
    /* WSP_CC=<major>.<minor>: the compute capability the driver reports (VK_NV_cuda_kernel_launch), as NVGMetal takes it */
    if (getenv("WSP_CC")) { char *e; unsigned ma = (unsigned)strtoul(getenv("WSP_CC"), &e, 10); unsigned mi = *e == '.' ? (unsigned)strtoul(e + 1, NULL, 10) : 0;
        if (!nvg_shader_set_arch(s, ma, mi)) { fprintf(stderr, "ws_pipelines: no NVVM family for compute capability %u.%u\n", ma, mi); return 2; } }
    /* the bundle's layouts, as nvg_frontal_open sets them (Resources/compute-layout, Resources/graphics-layout) */
    char r1[1024], r2[1024], r3[1024];
    snprintf(r1, sizeof r1, "%s/rules.txt", argv[5]); snprintf(r2, sizeof r2, "%s/layout.txt", argv[5]);
    if (nvg_shader_set_compute_layout(s, r1, r2)) { fprintf(stderr, "compute layout %s\n", argv[5]); return 2; }
    snprintf(r1, sizeof r1, "%s/rules.txt", argv[6]); snprintf(r2, sizeof r2, "%s/vertex.txt", argv[6]);
    snprintf(r3, sizeof r3, "%s/fragment.txt", argv[6]);
    if (nvg_shader_set_graphics_layout(s, r1, r2, r3)) { fprintf(stderr, "graphics layout %s\n", argv[6]); return 2; }
    if (recipes) {
        int rc = 0;
        nvg_shader_on_compiled(s, recipe_ok, NULL);
        for (int i = 7; i < argc; i++) {
            struct nvg_recipes_warm_stats st;
            journal_name = argv[i];
            if (nvg_recipes_warm(argv[i], s, NULL, NULL, NULL, NULL, &st)) {
                printf("RECIPES %s unreadable\n", argv[i]); rc = 2; continue;
            }
            printf("RECIPES %s recipes %u ok %u failed %u skipped %u\n", argv[i], st.recipes, st.done, st.failed, st.skipped);
            if (st.failed && rc == 0) rc = 1;
        }
        nvg_shader_destroy(s); nvg_s3_compiler_destroy(cc);
        return rc;
    }

    char *line = NULL; size_t cap = 0;
    while (getline(&line, &cap, stdin) > 0) {
        line[strcspn(line, "\n")] = 0;
        char *f[10]; int nf = 0;
        for (char *t = line, *sv = NULL; nf < 10 && (t = strtok_r(nf ? NULL : t, "\t", &sv)); ) f[nf++] = t;
        if (nf < 5) continue;
        char *err = NULL; VkResult v; size_t bn = 0;
        static uint8_t blob[1 << 22];   /* 4 MiB: the largest S3 blob of these libraries is far below */
        if (!strcmp(f[0], "K")) {
            size_t an = 0; uint8_t *air = slurp(f[2], &an);
            if (!air) { printf("%s\tFAIL\tinput\tread %s\n", f[1], f[2]); fflush(stdout); continue; }
            const char *a[2]; int na = fc_args(f[4], a);
            struct nvg_shader_fn fn = { air, an, f[3], { 0, 0, 0 }, na, a };
            struct nvg_shader_stage k; uint8_t st[NVG_S3_STATE_SIZE]; int has = 0;
            v = nvg_shader_compute_plan(s, &fn, &k, st, &has, &err);
            if (v) {
                if (err) one_line(err);
                printf("%s\tFAIL\tplan\t%s\n", f[1], err ? err : "?");
                if (dump && v == VK_ERROR_FEATURE_NOT_PRESENT) dump_kernel(s, dump, f[1], &fn);
            }
            else {
                bn = sizeof blob;
                int br = has ? nvg_s3_blob_build(k.nvuc, k.nvuc_len, st, k.info.local[0], k.info.local[1], k.info.local[2], k.info.shared_bytes, blob, &bn) : -1;
                uint32_t kind = 0;
                if (br == NVG_S3_UNSUPPORTED && nvg_s3_nvuc_unknown_kind(k.nvuc, k.nvuc_len, &kind))
                    printf("%s\tFAIL\tblob\tkernel NVuc has section kind 0x%x, which no S3 export of compute has shown\n", f[1], kind);
                else if (br) printf("%s\tFAIL\tblob\tnvg_s3_blob_build %d%s\n", f[1], br, has ? "" : " (no measured state)");
                else printf("%s\tOK\tnvuc %zu blob %zu local %u,%u,%u tg %u use 0x%x\n", f[1], k.nvuc_len, bn, k.info.local[0],
                            k.info.local[1], k.info.local[2], k.info.shared_bytes, k.use);
                keep_nvuc(f[1], "kernel", k.nvuc, k.nvuc_len);
                if (br && dump) put_stage(dump, f[1], "kernel", &k);
                nvg_shader_stage_free(&k);
            }
            free(air);
        } else if (!strcmp(f[0], "R") && nf >= 9) {
            size_t vn = 0, fnn = 0; uint8_t *va = slurp(f[2], &vn), *fa = slurp(f[5], &fnn);
            struct nvg_render_state rs;
            if (!va || !fa || render_state(f[8], &rs)) { printf("%s\tFAIL\tinput\tbad job\n", f[1]); free(va); free(fa); fflush(stdout); continue; }
            const char *av[2], *af[2]; int nav = fc_args(f[4], av), naf = fc_args(f[7], af);
            struct nvg_shader_fn vfn = { va, vn, f[3], { 0, 0, 0 }, nav, av }, ffn = { fa, fnn, f[6], { 0, 0, 0 }, naf, af };
            struct nvg_shader_stage vs, fs; struct nvg_s3_twin_spec tw; uint8_t vst[NVG_S3_STATE_SIZE], fst[NVG_S3_STATE_SIZE];
            int has = 0;
            v = nvg_shader_render_plan(s, &rs, &vfn, &ffn, &vs, &fs, &tw, vst, fst, &has, &err);
            if (v) {
                if (err) one_line(err);
                printf("%s\tFAIL\tplan\t%s\n", f[1], err ? err : "?");
                if (dump && v == VK_ERROR_FEATURE_NOT_PRESENT) dump_render(s, dump, f[1], &rs, &vfn, &ffn);
            }
            else {
                size_t b1 = sizeof blob;
                int br = has ? nvg_s3_blob_build_graphics_state(vs.nvuc, vs.nvuc_len, vst, blob, &b1) : -1;
                bn = sizeof blob;
                const char *which = "vertex";
                if (!br) { which = "fragment"; br = nvg_s3_blob_build_graphics_state(fs.nvuc, fs.nvuc_len, fst, blob, &bn); }
                uint32_t kind = 0;
                int uk = br == NVG_S3_UNSUPPORTED && nvg_s3_nvuc_unknown_kind(!strcmp(which, "vertex") ? vs.nvuc : fs.nvuc,
                                                                            !strcmp(which, "vertex") ? vs.nvuc_len : fs.nvuc_len, &kind);
                if (br && uk) printf("%s\tFAIL\tblob\t%s NVuc has section kind 0x%x, which no S3 export of that stage has shown\n", f[1], which, kind);
                else if (br) printf("%s\tFAIL\tblob\t%s nvg_s3_blob_build_graphics_state %d%s\n", f[1], which, br, has ? "" : " (no measured state)");
                else printf("%s\tOK\tvertex nvuc %zu blob %zu fragment nvuc %zu blob %zu links %s\n", f[1], vs.nvuc_len, b1, fs.nvuc_len, bn,
                            fs.links && *fs.links ? fs.links : "-");
                keep_nvuc(f[1], "vertex", vs.nvuc, vs.nvuc_len); keep_nvuc(f[1], "fragment", fs.nvuc, fs.nvuc_len);
                if (br && dump) { put_stage(dump, f[1], "vertex", &vs); put_stage(dump, f[1], "fragment", &fs); }
                nvg_shader_stage_free(&vs); nvg_shader_stage_free(&fs);
            }
            free(va); free(fa);
        } else if (!strcmp(f[0], "S") && nf >= 6) {
            /* one render stage alone (a library with a lone vertex or fragment function: Dawn, SPIRV-Cross, ANGLE): the
             * stage as the plan compiles it, to its NVuc, BGRA8 with blending for a fragment, every vertex output live */
            size_t an = 0; uint8_t *air = slurp(f[2], &an);
            struct nvg_render_state rs;
            if (!air || render_state("80:1", &rs)) { printf("%s\tFAIL\tinput\tread %s\n", f[1], f[2]); free(air); fflush(stdout); continue; }
            const char *a[2]; int na = fc_args(f[4], a);
            struct nvg_shader_fn fn = { air, an, f[3], { 0, 0, 0 }, na, a };
            const int frag = !strcmp(f[5], "fragment");
            struct nvg_shader_stage st; memset(&st, 0, sizeof st);
            int r = nvg_shader_stage_nvuc(s, &fn, frag ? AIR2NVVM_FRAGMENT : AIR2NVVM_VERTEX, &rs, NULL, NULL, &st);
            if (r) { char *e = st.error ? strdup(st.error) : NULL; if (e) one_line(e); printf("%s\tFAIL\tstage\t%s\n", f[1], e ? e : "?"); free(e); }
            else {
                keep_nvuc(f[1], f[5], st.nvuc, st.nvuc_len);
                struct nvg_s3_mem m; int mr = nvg_s3_nvuc_memory(st.nvuc, st.nvuc_len, &m);
                uint32_t kind = 0;   /* a section the packer would refuse (nvg_s3_blob_pack), as the R jobs check */
                if (nvg_s3_nvuc_unknown_kind(st.nvuc, st.nvuc_len, &kind))
                    printf("%s\tFAIL\tblob\t%s NVuc has section kind 0x%x, which no S3 export of that stage has shown\n", f[1], f[5], kind);
                else
                    printf("%s\tOK\t%s alone: nvuc %zu memory %d%s\n", f[1], f[5], st.nvuc_len, mr, mr == 0 && m.unknown_op ? " (an unknown opcode, taken as touching memory)" : "");
            }
            nvg_shader_stage_free(&st);
            free(air);
        } else printf("%s\tFAIL\tinput\tunknown job %s\n", f[1], f[0]);
        free(err);
        fflush(stdout);
    }
    free(line);
    nvg_shader_destroy(s); nvg_s3_compiler_destroy(cc);
    return 0;
}

int main(int argc, char **argv)
{
    setenv("NVG_REFUSED_DIR", "0", 0);   /* the sweep lists its refusals itself: no replay records */
    if (argc == 4 && !strcmp(argv[1], "list")) return list(argv[2], argv[3]);
    if ((argc == 7 || argc == 8) && !strcmp(argv[1], "run")) return run(argc, argv);
    if (argc >= 8 && !strcmp(argv[1], "recipes")) return run(argc, argv);
    fprintf(stderr, "usage: ws_pipelines list <metallib> <dir> | run <lib dir> <templates> <dp templates> <compute layout> <graphics layout> [dump dir] < jobs | recipes <lib dir> <templates> <dp templates> <compute layout> <graphics layout> <recipes.nvgrc>...\n");
    return 2;
}
