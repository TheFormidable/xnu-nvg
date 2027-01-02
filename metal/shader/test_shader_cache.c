/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of NVGMetal's pipeline cache (nvg_shader_cache.c) and of how nvg_shader uses it (Linux or macOS, no GPU,
 * no NVIDIA library). nvg_shader.c is linked as it ships; air2nvvm_translate and nvg_s3_compile are test doubles that
 * count their calls and give deterministic output (the GLVCs are real ones from the pb blobs, so the real state-key
 * code runs on them). What this proves is the cache's logic: a stage is translated and compiled once per distinct input,
 * across "processes" (a new nvg_shader and cache over the same directory), and never served for another input or
 * identity. That NVIDIA's compiler gives the same NVuc is check_shader.sh's job, on the real libraries.
 *
 * usage: test_shader_cache <vertex GLVC> <fragment GLVC>  (made from the device templates: they carry the state keys;
 *        test_core.sh passes shader/nvvm_graphics/pb/payload/mesh/mt.glvc and fp.glvc) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nvg_shader.h"
#include "nvg_shader_cache.h"
#include "nvg_shader_recipes.h"
#include "nvg_s3_blob.h"
#include "nvg_s3_compile.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = l > 0 ? malloc((size_t)l) : NULL;
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)l;
    return b;
}

/* ==== the doubles =================================================================================================== */
static unsigned n_translate, n_compile;
static uint8_t *vert_glvc, *frag_glvc;
static size_t vert_len, frag_len;

/* the fake AIR is text: "<stage> <anything>"; stage 0 kernel, 1 vertex, 2 fragment */
int air2nvvm_translate(const void *air, size_t air_len, int argc, const char *const *argv, struct air2nvvm_out *out) {
    memset(out, 0, sizeof *out);
    n_translate++;
    int stage = air_len ? ((const char *)air)[0] - '0' : -1;
    int with_templates = 0;
    for (int i = 0; i < argc; i++) if (!strcmp(argv[i], "--templates")) with_templates = 1;
    if (stage < 0 || stage > 2) { out->error = strdup("[test] unknown stage"); return AIR2NVVM_REFUSED; }
    out->info.stage = stage;
    out->info.local[0] = 32; out->info.local[1] = out->info.local[2] = 1;
    out->info.shared_bytes = 16 * (uint32_t)air_len;
    if (stage == AIR2NVVM_FRAGMENT) { out->info.n_twin = 1; out->info.twin[0].location = 0; out->info.twin[0].read = 1; out->info.twin[0].size = 4; }
    if (stage != AIR2NVVM_KERNEL) out->links = strdup("color=0");
    if (!with_templates) return AIR2NVVM_OK;
    const uint8_t *g = stage == AIR2NVVM_FRAGMENT ? frag_glvc : vert_glvc;
    size_t gl = stage == AIR2NVVM_FRAGMENT ? frag_len : vert_len;
    /* a kernel's GLVC: the vertex one with the AIR appended, so different AIR gives a different "compile" */
    out->glvc = malloc(gl + air_len);
    memcpy(out->glvc, g, gl);
    if (stage == AIR2NVVM_KERNEL) memcpy(out->glvc + gl, air, air_len);
    out->glvc_len = gl + (stage == AIR2NVVM_KERNEL ? air_len : 0);
    out->reflect = strdup("{\"buffer_mask\":3}");
    return AIR2NVVM_OK;
}
void air2nvvm_out_free(struct air2nvvm_out *o) {
    free(o->bitcode); free(o->glvc); free(o->reflect); free(o->error); free(o->links);
    memset(o, 0, sizeof *o);
}
int nvg_s3_compile_info(struct nvg_s3_compiler *c, const uint8_t *glvc, size_t len, uint8_t **nvuc, size_t *nvuc_len,
                        struct nvg_s3_compile_info *info) {
    (void)c;
    if (info) info->bank0_16 = 3;
    n_compile++;
    struct nvg_sha256 s;
    nvg_sha256_init(&s); nvg_sha256_update(&s, glvc, len);
    *nvuc = malloc(36); memcpy(*nvuc, "NVuc", 4); nvg_sha256_final(&s, *nvuc + 4); *nvuc_len = 36;
    return 0;
}
/* never reached: only nvg_shader_stage_nvuc runs here */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#define NEVER(...) { (void)0; fprintf(stderr, "unexpected call\n"); abort(); }
VkResult nvg_s3_compute_pipeline(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *l,
                                 const uint8_t *n, size_t nl, const uint32_t lo[3], uint32_t t, VkPipeline *o) NEVER()
VkResult nvg_s3_compute_pipeline_state(struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci, const struct nvg_s3_id *l,
                                       const uint8_t *n, size_t nl, const uint32_t lo[3], const uint8_t *st, VkPipeline *o) NEVER()
VkResult nvg_s3_graphics_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *l,
                                  const uint8_t *v, size_t vl, const uint8_t *f, size_t fl, const struct nvg_s3_twin_spec *t,
                                  VkPipeline *o) NEVER()
VkResult nvg_s3_task_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *l,
                              const uint8_t *a, size_t al, const uint8_t *m, size_t ml, const uint8_t *f, size_t fl,
                              const struct nvg_s3_twin_spec *t, VkPipeline *o) NEVER()
VkResult nvg_s3_task_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *l,
                                    const uint8_t *a, size_t al, const uint8_t *m, size_t ml, const uint8_t *f, size_t fl,
                                    const struct nvg_s3_twin_spec *t, const uint8_t *as, const uint8_t *ms, const uint8_t *fs,
                                    VkPipeline *o) NEVER()
void nvg_s3_ctx_stats(const struct nvg_s3_ctx *c, struct nvg_s3_stats *s) NEVER()
void nvg_s3_state_compute_used(uint8_t st[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t sh,
                               const struct nvg_s3_use *u) NEVER()
void nvg_s3_state_graphics_used(uint8_t st[NVG_S3_STATE_SIZE], int g, int s) NEVER()
void nvg_s3_state_graphics_mem(uint8_t st[NVG_S3_STATE_SIZE], int f, const struct nvg_s3_mem *m) NEVER()
void nvg_s3_state_fragment_interlock(uint8_t st[NVG_S3_STATE_SIZE]) NEVER()
int nvg_s3_nvuc_memory(const uint8_t *uc, size_t len, struct nvg_s3_mem *m) NEVER()
int nvg_s3_nvuc_unknown_kind(const uint8_t *uc, size_t len, uint32_t *kind) { (void)uc; (void)len; (void)kind; return 0; }
VkResult nvg_s3_graphics_pipeline_state(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *l,
                                        const uint8_t *v, size_t vl, const uint8_t *f, size_t fl, const struct nvg_s3_twin_spec *t,
                                        const uint8_t *vs, const uint8_t *fs, VkPipeline *o) NEVER()
int nvg_s3_state_tess_eval(uint8_t st[NVG_S3_STATE_SIZE], const struct nvg_s3_tess *t, int g) NEVER()
VkResult nvg_s3_tess_pipeline(struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_s3_id *l,
                              const struct nvg_s3_tess_spec *sp, const uint8_t *e, size_t el, const uint8_t *f, size_t fl,
                              const struct nvg_s3_twin_spec *t, const uint8_t *es, const uint8_t *fs, VkPipeline *o) NEVER()
#pragma GCC diagnostic pop

/* ==== helpers ======================================================================================================= */
static void count_told(void *rctx, const char *entry, int stage, int result, const char *error)
{
    unsigned *t = rctx;
    (void)stage;
    if (entry && entry[0] && result == NVG_SHADER_OK && !error) t[0]++; else t[1]++;
}
static int stop_after_two(void *ctx) { return ++*(int *)ctx > 2; }
static void p11(struct nvg_render_state *rs, uint32_t write_mask) {
    memset(rs, 0, sizeof *rs);
    rs->color_count = 1; rs->color[0].pixel_format = 53; rs->color[0].write_mask = write_mask;
    rs->samples = 1; rs->rasterization = 1;
}
static int stage(struct nvg_shader *s, const char *air, int st, const struct nvg_render_state *rs, const char *link,
                 const char *fc, struct nvg_shader_stage *out) {
    const char *argv[2] = { "--fc", fc };
    struct nvg_shader_fn fn = { air, strlen(air), "main0", { 0, 0, 0 }, fc ? 2 : 0, argv };
    struct nvg_fragment_reads reads;
    memset(&reads, 0, sizeof reads);
    return nvg_shader_stage_nvuc(s, &fn, st, rs, st == AIR2NVVM_VERTEX ? &reads : NULL, link, out);
}
static int count_files(const char *dir, const char *suffix) {
    DIR *d = opendir(dir);
    int n = 0;
    if (!d) return -1;
    for (struct dirent *e; (e = readdir(d));) {
        size_t a = strlen(e->d_name), b = strlen(suffix);
        if (a >= b && !strcmp(e->d_name + a - b, suffix)) n++;
    }
    closedir(d);
    return n;
}
static void hexs(const uint8_t *b, char *o) { for (int i = 0; i < 32; i++) snprintf(o + 2 * i, 3, "%02x", b[i]); }

static void test_sha256(void) {
    static const struct { const char *in; const char *hex; } v[] = {
        { "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        { "abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" },
        { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" } };
    for (unsigned i = 0; i < 3; i++) {
        struct nvg_sha256 s; uint8_t d[32]; char h[65];
        nvg_sha256_init(&s); nvg_sha256_update(&s, v[i].in, strlen(v[i].in)); nvg_sha256_final(&s, d); hexs(d, h);
        CHECK(!strcmp(h, v[i].hex));
    }
    /* one million 'a', fed in uneven pieces */
    struct nvg_sha256 s; uint8_t d[32]; char h[65], a[997];
    memset(a, 'a', sizeof a);
    nvg_sha256_init(&s);
    for (size_t left = 1000000; left;) { size_t k = left < sizeof a ? left : sizeof a; nvg_sha256_update(&s, a, k); left -= k; }
    nvg_sha256_final(&s, d); hexs(d, h);
    CHECK(!strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

int main(int argc, char **argv) {
    setenv("NVG_REFUSED_DIR", "0", 0);
    if (argc != 3) { fprintf(stderr, "usage: %s <vertex GLVC> <fragment GLVC>\n", argv[0]); return 2; }
    char p[8192];
    vert_glvc = slurp(argv[1], &vert_len); frag_glvc = slurp(argv[2], &frag_len);
    if (!vert_glvc || !frag_glvc) { fprintf(stderr, "cannot read %s or %s\n", argv[1], argv[2]); return 2; }
    test_sha256();

    char base[] = "/tmp/nvg-sc-test.XXXXXX";
    if (!mkdtemp(base)) { perror("mkdtemp"); return 2; }
    char tdir[4200], tdir2[4200];
    snprintf(tdir, sizeof tdir, "%s/templates", base);
    mkdir(tdir, 0700);
    snprintf(p, sizeof p, "%s/comp.yaml", tdir);
    FILE *f = fopen(p, "w"); fputs("one\n", f); fclose(f);
    uint8_t uuid[16] = { 1, 2, 3 };
    struct nvg_sc_id id, id2, id3;
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, NULL, 0, 0x10de, 0x2d05, 1, uuid, &id));
    CHECK(!nvg_shader_cache_identity("build-2", 7, tdir, NULL, NULL, 0, 0x10de, 0x2d05, 1, uuid, &id2));
    CHECK(memcmp(id.b, id2.b, 32));   /* another build */
    f = fopen(p, "w"); fputs("two\n", f); fclose(f);
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, NULL, 0, 0x10de, 0x2d05, 1, uuid, &id3));
    CHECK(memcmp(id.b, id3.b, 32));   /* other template contents */
    f = fopen(p, "w"); fputs("one\n", f); fclose(f);
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, NULL, 0, 0x10de, 0x2d05, 1, uuid, &id3));
    CHECK(!memcmp(id.b, id3.b, 32));  /* same again: same identity */
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, NULL, 0, 0x10de, 0x2d05, 2, uuid, &id3));
    CHECK(memcmp(id.b, id3.b, 32));   /* another driver */
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, NULL, 1, 0x10de, 0x2d05, 1, uuid, &id3));
    CHECK(memcmp(id.b, id3.b, 32));   /* the tessellation layout: other rules, other words */
    snprintf(tdir2, sizeof tdir2, "%s/layout", base);
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, tdir2, 0, 0x10de, 0x2d05, 1, uuid, &id3));
    CHECK(!memcmp(id.b, id3.b, 32));  /* an absent compute layout hashes as absent */
    mkdir(tdir2, 0700);
    CHECK(!nvg_shader_cache_identity("build-1", 7, tdir, NULL, tdir2, 0, 0x10de, 0x2d05, 1, uuid, &id3));
    CHECK(memcmp(id.b, id3.b, 32));   /* ...and appears when measured */

    /* the app cache directory; a stale identity's directory next to it is cleared */
    char app[4200], dir[4400], stale[4400];
    snprintf(app, sizeof app, "%s/apps/Asphalt8", base);
    snprintf(stale, sizeof stale, "%s/%064d", app, 7);
    char mk[4400]; snprintf(mk, sizeof mk, "%s/apps", base); mkdir(mk, 0700); mkdir(app, 0700); mkdir(stale, 0700);
    snprintf(p, sizeof p, "%s/old.nvgsc", stale); f = fopen(p, "w"); fputs("x", f); fclose(f);
    char keep[4400]; snprintf(keep, sizeof keep, "%s/notours", app); mkdir(keep, 0700);
    CHECK(!nvg_shader_cache_app_dir(app, &id, dir, sizeof dir));
    struct stat st;
    CHECK(stat(stale, &st) != 0);   /* removed */
    CHECK(stat(keep, &st) == 0);    /* not ours: left alone */
    CHECK(stat(dir, &st) == 0 && S_ISDIR(st.st_mode));

    /* ---- nvg_shader with the app cache ---------------------------------------------------------------------------- */
    struct nvg_shader_cache *c = nvg_shader_cache_create(&id, dir, 0);
    struct nvg_shader *s = nvg_shader_create((struct nvg_s3_compiler *)1, "/bundle/templates", "/bundle/dp", 2);
    CHECK(c && s);
    nvg_shader_set_cache(s, c);
    struct nvg_shader_stage a, b;
    CHECK(stage(s, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &a) == NVG_SHADER_OK);
    CHECK(n_compile == 1 && n_translate == 1 && a.glvc);
    CHECK(stage(s, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK);
    CHECK(n_compile == 1 && n_translate == 1);   /* a hit: neither translated nor compiled */
    CHECK(!b.glvc && b.nvuc_len == a.nvuc_len && !memcmp(a.nvuc, b.nvuc, a.nvuc_len));
    CHECK(!memcmp(&a.info.local, &b.info.local, sizeof a.info.local) && a.info.shared_bytes == b.info.shared_bytes);
    CHECK(a.reads_table == 1 && b.reads_table == 1 && a.use == b.use);
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, "0=1", &b) == NVG_SHADER_OK);
    CHECK(n_compile == 2 && n_translate == 2);   /* other constants: another key, translated and compiled again */
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "0 kernel B", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK);
    CHECK(n_translate == 3 && n_compile == 3 && memcmp(a.nvuc, b.nvuc, a.nvuc_len));   /* other AIR */
    nvg_shader_stage_free(&b);
    CHECK(count_files(dir, ".nvgsc") == 3);   /* the reflection entries come below */
    {   /* a refused stage is kept for replay once (NVG_REFUSED_DIR): its module and its job; "0" keeps none */
        char rd[4300]; snprintf(rd, sizeof rd, "%s/refused", base);
        setenv("NVG_REFUSED_DIR", rd, 1);
        const unsigned t0 = (unsigned)n_translate;
        CHECK(stage(s, "9 refused", AIR2NVVM_KERNEL, NULL, NULL, "0=2", &b) == NVG_SHADER_REFUSED && (unsigned)n_translate == t0 + 1);
        nvg_shader_stage_free(&b);
        CHECK(stage(s, "9 refused", AIR2NVVM_KERNEL, NULL, NULL, "0=2", &b) == NVG_SHADER_REFUSED);
        nvg_shader_stage_free(&b);
        CHECK(count_files(rd, ".job") == 1 && count_files(rd, ".air") == 1);
        CHECK(stage(s, "9 refused", AIR2NVVM_KERNEL, NULL, NULL, "0=3", &b) == NVG_SHADER_REFUSED);
        nvg_shader_stage_free(&b);
        CHECK(count_files(rd, ".job") == 2);
        DIR *d = opendir(rd); struct dirent *e; char job[8700] = "";
        while (d && (e = readdir(d))) if (strstr(e->d_name, ".job")) snprintf(job, sizeof job, "%s/%s", rd, e->d_name);
        if (d) closedir(d);
        char jt[8192] = ""; FILE *jf = fopen(job, "r");
        if (jf) { jt[fread(jt, 1, sizeof jt - 1, jf)] = 0; fclose(jf); }
        CHECK(strstr(jt, "stage kernel\n") && strstr(jt, "arg --fc\n") && strstr(jt, "error air2nvvm: [test] unknown stage") &&
              strstr(jt, "arg @templates\n"));
        const char *ra[2] = { "--entry", "f" };
        nvg_shader_keep_refused("9 reflect", 9, 2, ra, "reflection", "air2nvvm: [test]");   /* the frontal's own reflection */
        nvg_shader_keep_refused("9 reflect", 9, 2, ra, "reflection", "air2nvvm: [test]");
        CHECK(count_files(rd, ".job") == 3 && count_files(rd, ".air") == 3);
        setenv("NVG_REFUSED_DIR", "0", 1);
        CHECK(stage(s, "9 refused", AIR2NVVM_KERNEL, NULL, NULL, "0=4", &b) == NVG_SHADER_REFUSED);
        nvg_shader_stage_free(&b);
        CHECK(count_files(rd, ".job") == 3);
    }

    /* a kernel's reflection alone (what a compute pipeline reads before it compiles): stored once, and not confused
     * with the stage of the same AIR */
    {
        const char *argv[2] = { "--fc", "1=2" };
        struct nvg_shader_fn fn = { "0 kernel A", 10, "main0", { 0, 0, 0 }, 0, argv };
        struct air2nvvm_info i1, i2;
        char *err = NULL;
        unsigned tr = n_translate, kc = n_compile;
        CHECK(nvg_shader_function_info(s, &fn, &i1, &err) == NVG_SHADER_OK && n_translate == tr + 1);
        CHECK(nvg_shader_function_info(s, &fn, &i2, &err) == NVG_SHADER_OK && n_translate == tr + 1 && n_compile == kc);
        CHECK(!memcmp(&i1, &i2, sizeof i1) && i1.shared_bytes == 160);
        fn.argc = 2;
        CHECK(nvg_shader_function_info(s, &fn, &i2, &err) == NVG_SHADER_OK && n_translate == tr + 2);
        struct nvg_shader_stage st;
        CHECK(stage(s, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &st) == NVG_SHADER_OK && st.nvuc_len == 36 && n_translate == tr + 2);
        nvg_shader_stage_free(&st);
    }

    /* graphics: the fragment's write mask (a state key) and the vertex's links are part of the key */
    struct nvg_render_state rs1, rs2;
    p11(&rs1, 1); p11(&rs2, 15);
    unsigned t0 = n_translate;
    CHECK(stage(s, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK && b.links && !strcmp(b.links, "color=0"));
    if (b.error) fprintf(stderr, "fragment: %s\n", b.error);
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK && b.links && !strcmp(b.links, "color=0"));
    CHECK(n_translate == t0 + 1 && b.info.n_twin == 1);   /* the hit keeps the reflection the twin needs */
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "2 frag", AIR2NVVM_FRAGMENT, &rs2, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t0 + 2);
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=0", NULL, &b) == NVG_SHADER_OK && n_translate == t0 + 3);
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=1", NULL, &b) == NVG_SHADER_OK && n_translate == t0 + 4);
    nvg_shader_stage_free(&b);
    CHECK(stage(s, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=0", NULL, &b) == NVG_SHADER_OK && n_translate == t0 + 4);
    nvg_shader_stage_free(&b);

    /* ---- a new process: another nvg_shader (bundle moved: other template paths) and cache over the same directory -- */
    struct nvg_shader_cache *c2 = nvg_shader_cache_create(&id, dir, 0);
    struct nvg_shader *s2 = nvg_shader_create((struct nvg_s3_compiler *)1, "/moved/templates", "/moved/dp", 2);
    nvg_shader_set_cache(s2, c2);
    unsigned t1 = n_translate, k1 = n_compile;
    CHECK(stage(s2, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t1 && n_compile == k1);
    CHECK(!memcmp(a.nvuc, b.nvuc, a.nvuc_len));
    nvg_shader_stage_free(&b);
    struct nvg_sc_stats ss;
    nvg_shader_cache_stats(c2, &ss);
    CHECK(ss.hits == 1 && ss.misses == 0);
    /* another optimization level is another key */
    struct nvg_shader *s3 = nvg_shader_create((struct nvg_s3_compiler *)1, "/moved/templates", "/moved/dp", 0);
    nvg_shader_set_cache(s3, c2);
    CHECK(stage(s3, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t1 + 1);
    nvg_shader_stage_free(&b);
    nvg_shader_destroy(s3);
    /* another identity over the same directory (a damaged mix-up): nothing matches, the entries are not served */
    struct nvg_shader_cache *c3 = nvg_shader_cache_create(&id2, dir, 0);
    nvg_shader_set_cache(s2, c3);
    CHECK(stage(s2, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t1 + 2);
    nvg_shader_stage_free(&b);
    nvg_shader_cache_destroy(c3);
    nvg_shader_set_cache(s2, c2);
    /* damaged files: each is a miss, removed, made and stored again (every file is damaged; the 7 keys below are
     * touched, the opt-0 one is not) */
    {
        int before = count_files(dir, ".nvgsc");
        DIR *d = opendir(dir);
        for (struct dirent *e; (e = readdir(d));) {
            if (!strstr(e->d_name, ".nvgsc")) continue;
            char victim[8192]; snprintf(victim, sizeof victim, "%s/%s", dir, e->d_name);
            size_t n; uint8_t *fb = slurp(victim, &n);
            fb[60] ^= 0x40;
            f = fopen(victim, "wb"); fwrite(fb, 1, n, f); fclose(f); free(fb);
        }
        closedir(d);
        unsigned tb = n_translate;
        const char *airs[] = { "0 kernel A", "0 kernel B" };
        for (int i = 0; i < 2; i++) { CHECK(stage(s2, airs[i], AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b); }
        CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs2, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=0", NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=1", NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, "0=1", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        nvg_shader_cache_stats(c2, &ss);
        CHECK(ss.bad == 7 && n_translate == tb + 7);
        CHECK(count_files(dir, ".nvgsc") == before);
        /* and now they are sound again */
        unsigned tc = n_translate;
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=1", NULL, &b) == NVG_SHADER_OK && n_translate == tc); nvg_shader_stage_free(&b);
    }
    /* C-038: an entry cut short (a write interrupted by a crash or a full disk) proves itself incomplete by its length and
     * hash: a miss, translated again, never read */
    {
        DIR *d = opendir(dir);
        int cut = 0;
        for (struct dirent *e; (e = readdir(d));) {
            if (!strstr(e->d_name, ".nvgsc")) continue;
            char victim[8192]; snprintf(victim, sizeof victim, "%s/%s", dir, e->d_name);
            size_t n; uint8_t *fb = slurp(victim, &n);
            f = fopen(victim, "wb"); fwrite(fb, 1, n / 2, f); fclose(f); free(fb);
            cut++;
        }
        closedir(d);
        CHECK(cut > 0);
        struct nvg_sc_stats s0;
        nvg_shader_cache_stats(c2, &s0);
        unsigned tc = n_translate;
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=1", NULL, &b) == NVG_SHADER_OK && n_translate == tc + 1);
        nvg_shader_stage_free(&b);
        nvg_shader_cache_stats(c2, &ss);
        CHECK(ss.bad == s0.bad + 1);
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=1", NULL, &b) == NVG_SHADER_OK && n_translate == tc + 1);   /* whole again */
        nvg_shader_stage_free(&b);
        /* the rest made whole again for the archive checks below */
        const char *airs[] = { "0 kernel A", "0 kernel B" };
        for (int i = 0; i < 2; i++) { CHECK(stage(s2, airs[i], AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b); }
        CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs2, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "1 vert", AIR2NVVM_VERTEX, &rs1, "color=0", NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(s2, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, "0=1", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
    }

    /* ---- archives (MTLBinaryArchive) ------------------------------------------------------------------------------- */
    struct nvg_shader_cache *ar = nvg_shader_cache_create(&id, NULL, 0), *empty = nvg_shader_cache_create(&id, NULL, 0);
    struct nvg_shader_scope rec = { NULL, 0, ar, 0, NULL };
    nvg_shader_scope_push(&rec);
    unsigned t2 = n_translate;
    CHECK(stage(s2, "0 kernel A", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t2);   /* app cache hit, recorded */
    nvg_shader_stage_free(&b);
    CHECK(stage(s2, "0 kernel C", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t2 + 1);   /* compiled, recorded */
    nvg_shader_stage_free(&b);
    {   /* a nested scope without its own record keeps recording into the outer one */
        struct nvg_shader_cache *in[1] = { empty };
        struct nvg_shader_scope inner = { in, 1, NULL, 0, NULL };
        nvg_shader_scope_push(&inner);
        CHECK(inner.record == ar);
        CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK);
        nvg_shader_stage_free(&b);
        nvg_shader_scope_pop(&inner);
    }
    nvg_shader_scope_pop(&rec);
    nvg_shader_cache_stats(ar, &ss);
    CHECK(ss.entries == 3);
    size_t an = nvg_shader_cache_serialize(ar, NULL, 0);
    uint8_t *ab = malloc(an);
    CHECK(nvg_shader_cache_serialize(ar, ab, an) == an);
    struct nvg_shader_cache *ar2 = nvg_shader_cache_create(&id, NULL, 0), *ar3 = nvg_shader_cache_create(&id2, NULL, 0);
    CHECK(nvg_shader_cache_load(ar2, ab, an) == NVG_SC_OK);
    CHECK(nvg_shader_cache_load(ar3, ab, an) == NVG_SC_STALE);
    ab[an / 2] ^= 1;
    struct nvg_shader_cache *ar4 = nvg_shader_cache_create(&id, NULL, 0);
    CHECK(nvg_shader_cache_load(ar4, ab, an) == NVG_SC_BAD);
    nvg_shader_cache_stats(ar4, &ss);
    CHECK(ss.entries == 0);
    CHECK(nvg_shader_cache_load(ar4, (const uint8_t *)"NVGMBA01", 8) == NVG_SC_BAD);
    free(ab);
    /* FailOnBinaryArchiveMiss: the loaded archive serves without the app cache and without compiling; a miss fails */
    nvg_shader_set_cache(s2, NULL);
    struct nvg_shader_cache *look[2] = { empty, ar2 };
    struct nvg_shader_scope fom = { look, 2, NULL, 1, NULL };
    nvg_shader_scope_push(&fom);
    unsigned t3 = n_translate, k3 = n_compile;
    CHECK(stage(s2, "0 kernel C", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t3 && n_compile == k3);
    nvg_shader_stage_free(&b);
    CHECK(stage(s2, "2 frag", AIR2NVVM_FRAGMENT, &rs1, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t3);
    nvg_shader_stage_free(&b);
    CHECK(stage(s2, "0 kernel B", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_ARCHIVE_MISS && b.error && strstr(b.error, "FailOnBinaryArchiveMiss"));
    CHECK(n_translate == t3);
    nvg_shader_stage_free(&b);
    nvg_shader_scope_pop(&fom);
    /* without FailOnBinaryArchiveMiss a miss compiles */
    fom.fail_on_miss = 0;
    nvg_shader_scope_push(&fom);
    CHECK(stage(s2, "0 kernel B", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK && n_translate == t3 + 1);
    nvg_shader_stage_free(&b);
    nvg_shader_scope_pop(&fom);

    /* the app cache's size limit: stores stop, compiles go on */
    struct nvg_shader_cache *tiny = nvg_shader_cache_create(&id, dir, 1);
    nvg_shader_set_cache(s2, tiny);
    CHECK(stage(s2, "0 kernel D", AIR2NVVM_KERNEL, NULL, NULL, NULL, &b) == NVG_SHADER_OK);
    nvg_shader_stage_free(&b);
    nvg_shader_cache_stats(tiny, &ss);
    CHECK(ss.failed_stores == 1 && ss.stores == 0);

    /* ---- recipes (D1): what was compiled is compiled again for a new identity before anyone asks --------------- */
    {
        char jp[4400], rdir[4400];
        snprintf(jp, sizeof jp, "%s/recipes.nvgrc", app);
        struct nvg_recipes *rj = nvg_recipes_open(jp);
        CHECK(rj && nvg_recipes_count(rj) == 0);
        struct nvg_shader_cache *rc = nvg_shader_cache_create(&id, dir, 0);
        struct nvg_shader *rs1 = nvg_shader_create((struct nvg_s3_compiler *)1, "/bundle/templates", "/bundle/dp", 2);
        nvg_shader_set_cache(rs1, rc);
        nvg_shader_on_compiled(rs1, nvg_recipes_note, rj);
        struct nvg_render_state r11;
        p11(&r11, 0xf);
        const unsigned t0 = n_translate, c0 = n_compile;
        CHECK(stage(rs1, "0 kernel R1", AIR2NVVM_KERNEL, NULL, NULL, "3=7", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(rs1, "1 vertex R2", AIR2NVVM_VERTEX, &r11, "2 fragment R3", NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(rs1, "2 fragment R3", AIR2NVVM_FRAGMENT, &r11, NULL, NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(n_compile == c0 + 3 && nvg_recipes_count(rj) == 3);
        CHECK(stage(rs1, "0 kernel R1", AIR2NVVM_KERNEL, NULL, NULL, "3=7", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(n_compile == c0 + 3 && nvg_recipes_count(rj) == 3);   /* a hit records nothing */
        nvg_recipes_close(rj);
        rj = nvg_recipes_open(jp);                                   /* another process: the journal's recipes are known */
        CHECK(rj && nvg_recipes_count(rj) == 3);
        nvg_shader_on_compiled(rs1, nvg_recipes_note, rj);
        CHECK(stage(rs1, "2 fragment R3", AIR2NVVM_FRAGMENT, &r11, NULL, "9=1", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(nvg_recipes_count(rj) == 4);
        nvg_recipes_close(rj);
        nvg_shader_destroy(rs1); nvg_shader_cache_destroy(rc);
        /* a new NVGMetal (identity id2): its cache is empty, the journal survives the old identity's removal */
        char d2[4400];
        CHECK(!nvg_shader_cache_app_dir(app, &id2, d2, sizeof d2));
        CHECK(count_files(dir, ".nvgsc") <= 0 && stat(jp, &st) == 0);   /* the old identity's directory is gone */
        snprintf(rdir, sizeof rdir, "%s", d2);
        struct nvg_shader_cache *rc2 = nvg_shader_cache_create(&id2, rdir, 0);
        struct nvg_shader *rs2 = nvg_shader_create((struct nvg_s3_compiler *)1, "/bundle/templates", "/bundle/dp", 2);
        nvg_shader_set_cache(rs2, rc2);
        rj = nvg_recipes_open(jp);
        nvg_shader_on_compiled(rs2, nvg_recipes_note, rj);
        struct nvg_recipes_warm_stats ws;
        const unsigned c1 = n_compile;
        CHECK(nvg_recipes_warm(jp, rs2, NULL, NULL, NULL, NULL, &ws) == 0);
        CHECK(ws.recipes == 4 && ws.done == 4 && !ws.failed && !ws.skipped && !ws.stopped);
        CHECK(n_compile == c1 + 4 && count_files(rdir, ".nvgsc") == 4 && nvg_recipes_count(rj) == 4);
        /* the app's own requests are hits now */
        const unsigned t1 = n_translate;
        CHECK(stage(rs2, "1 vertex R2", AIR2NVVM_VERTEX, &r11, "2 fragment R3", NULL, &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(stage(rs2, "0 kernel R1", AIR2NVVM_KERNEL, NULL, NULL, "3=7", &b) == NVG_SHADER_OK); nvg_shader_stage_free(&b);
        CHECK(n_translate == t1 && n_compile == c1 + 4);
        /* warming again compiles nothing */
        CHECK(nvg_recipes_warm(jp, rs2, NULL, NULL, NULL, NULL, &ws) == 0 && ws.done == 4 && n_compile == c1 + 4);
        /* replay tells each recipe (ws_pipelines recipes: an app's journal checked for another generation) */
        unsigned told[2] = { 0, 0 };
        CHECK(nvg_recipes_replay(jp, rs2, NULL, NULL, NULL, NULL, &ws, count_told, told) == 0 && ws.done == 4);
        CHECK(told[0] == 4 && told[1] == 0);
        (void)t0;
        /* stop() between recipes */
        int calls = 0;
        CHECK(nvg_recipes_warm(jp, rs2, NULL, NULL, stop_after_two, &calls, &ws) == 0 && ws.stopped && ws.done == 2);
        /* a journal of a build with other struct sizes is not replayed, and is started anew when opened */
        nvg_recipes_close(rj);
        FILE *jf = fopen(jp, "r+b");
        uint32_t other = 1; fseek(jf, 8, SEEK_SET); fwrite(&other, 4, 1, jf); fclose(jf);
        CHECK(nvg_recipes_warm(jp, rs2, NULL, NULL, NULL, NULL, &ws) == 0 && ws.skipped == 4 && ws.done == 0);
        rj = nvg_recipes_open(jp);
        CHECK(rj && nvg_recipes_count(rj) == 0);
        nvg_recipes_close(rj);
        /* no journal: nothing to read */
        CHECK(nvg_recipes_warm("/nonexistent/recipes.nvgrc", rs2, NULL, NULL, NULL, NULL, &ws) == -1);
        nvg_shader_destroy(rs2); nvg_shader_cache_destroy(rc2);
    }

    nvg_shader_stage_free(&a);
    nvg_shader_destroy(s); nvg_shader_destroy(s2);
    nvg_shader_cache_destroy(c); nvg_shader_cache_destroy(c2); nvg_shader_cache_destroy(tiny);
    nvg_shader_cache_destroy(ar); nvg_shader_cache_destroy(ar2); nvg_shader_cache_destroy(ar3); nvg_shader_cache_destroy(ar4);
    nvg_shader_cache_destroy(empty);
    free(vert_glvc); free(frag_glvc);
    char rm[4300]; snprintf(rm, sizeof rm, "rm -rf '%s'", base);
    if (system(rm)) fprintf(stderr, "note: could not remove %s\n", base);
    printf("test_shader_cache: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
