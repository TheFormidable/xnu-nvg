/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal's shader compiler: AIR -> NVVM -> S3 in one call (nvg_shader.h). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nvg_shared_place.h"
#include "nvg_core.h"
#include "nvg_shader.h"
#include "nvg_shader_cache.h"
#include "../../shader/nvvm_graphics/interpose/layout_resolve.h"   /* lr_load, lr_resolve (the hook's own) */
#include "nvg_s3_blob.h"   /* nvg_s3_state_compute_used, nvg_s3_state_graphics_used, nvg_s3_nvuc_memory */
#include "nvg_s3_compile.h"
#include "../../include/nvg_log.h"

struct nvg_shader {
    struct nvg_s3_compiler *cc;
    char *templates, *dp_templates;
    const char *arch;   /* NULL: the templates' own (RTX 50) */
    char arch_buf[40];
    char opt[12];
    /* nvg_shader_set_compute_layout: the resolved record words of kernels (CONTRACT §11e) */
    struct lr_rules rules; struct lr_layout layout; uint32_t *layout_mem[32]; int has_layout;
    /* nvg_shader_set_graphics_layout: the same for vertex ([0], model 0) and fragment ([1], model 4) stages (pb41), [2] the evaluation's */
    struct lr_rules grules; struct lr_layout glayout[4]; uint32_t *glayout_mem[4][32]; int has_glayout;
    int has_tess_layout;              /* nvg_shader_set_tess_layout: glayout[2], the tessellation evaluation stage's (model 2) */
    uint8_t tess_sum[32];
    int has_object_layout;            /* nvg_shader_set_object_layout: glayout[3], an object function's (task, model 5267) */
    uint8_t object_sum[32];
    uint8_t glayout_sum[32];          /* SHA-256 of the three files: part of a vertex or fragment stage's cache key */
    struct nvg_shader_cache *cache;   /* the app cache (nvg_shader_set_cache), or NULL */
    nvg_shader_compiled_fn on_compiled; void *on_compiled_ctx;   /* nvg_shader_on_compiled */
};

void nvg_shader_set_cache(struct nvg_shader *s, struct nvg_shader_cache *c) { s->cache = c; }
void nvg_shader_on_compiled(struct nvg_shader *s, nvg_shader_compiled_fn fn, void *ctx) { s->on_compiled = fn; s->on_compiled_ctx = ctx; }

/* the archives of the pipeline being made on this thread (nvg_shader_cache.h) */
static _Thread_local struct nvg_shader_scope *scope_top;
void nvg_shader_scope_push(struct nvg_shader_scope *sc) {
    sc->prev = scope_top;
    if (!sc->record && scope_top) sc->record = scope_top->record;
    scope_top = sc;
}
void nvg_shader_scope_pop(struct nvg_shader_scope *sc) { if (scope_top == sc) scope_top = (struct nvg_shader_scope *)sc->prev; }

static char *dup_str(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));

static void layout_free(struct nvg_shader *s) {
    for (unsigned i = 0; i < 32; i++) { free(s->layout_mem[i]); s->layout_mem[i] = NULL; }
    free(s->rules.r);
    memset(&s->rules, 0, sizeof s->rules); memset(&s->layout, 0, sizeof s->layout);
    s->has_layout = 0;
}

static void glayout_free(struct nvg_shader *s) {
    for (unsigned k = 0; k < 4; k++)
        for (unsigned i = 0; i < 32; i++) { free(s->glayout_mem[k][i]); s->glayout_mem[k][i] = NULL; }
    free(s->grules.r);
    memset(&s->grules, 0, sizeof s->grules); memset(s->glayout, 0, sizeof s->glayout);
    s->has_glayout = 0; s->has_tess_layout = 0; s->has_object_layout = 0;
}

/* the ICD's descriptor layout entries as the air2nvvm hook's NVG_AIR2NVVM_LOWERDUMP wrote them (N-5-main.lower.txt):
 * "layout set S count C", then "layout set S binding B: <36 hex words>" for every entry that is not all zero */
static int layout_parse(struct lr_layout *lay, uint32_t **mem, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[1024]; int ok = 1;
    while (ok && fgets(line, sizeof line, f)) {
        unsigned set, cnt, b; int used = 0;
        if (sscanf(line, "layout set %u count %u", &set, &cnt) == 2 && !strstr(line, "binding")) {
            if (set >= 32 || cnt > 4096 || mem[set]) { ok = 0; break; }
            mem[set] = calloc(cnt ? (size_t)cnt * 36 : 1, sizeof(uint32_t));
            if (!mem[set]) { ok = 0; break; }
            lay->count[set] = cnt; lay->entries[set] = mem[set];
            if (set + 1 > lay->nsets) lay->nsets = set + 1;
        } else if (sscanf(line, "layout set %u binding %u:%n", &set, &b, &used) == 2 && used) {
            if (set >= 32 || !mem[set] || b >= lay->count[set]) { ok = 0; break; }
            const char *q = line + used;
            for (unsigned k = 0; k < 36; k++) {
                char *e; unsigned long v = strtoul(q, &e, 16);
                if (e == q) { ok = 0; break; }
                mem[set][36u * b + k] = (uint32_t)v; q = e;
            }
        }
    }
    fclose(f);
    return ok && lay->nsets ? 0 : -1;
}

int nvg_shader_set_compute_layout(struct nvg_shader *s, const char *rules, const char *lowerdump) {
    layout_free(s);
    if (!rules || !lowerdump) return 0;
    if (lr_load(rules, &s->rules) || !s->rules.n || layout_parse(&s->layout, s->layout_mem, lowerdump)) { layout_free(s); return -1; }
    s->has_layout = 1;
    return 0;
}

/* a file's name-free contents into h (length-prefixed); -1 when it cannot be read */
static int sha256_file(struct nvg_sha256 *h, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    struct nvg_sha256 fh; nvg_sha256_init(&fh);
    unsigned char buf[16384]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) nvg_sha256_update(&fh, buf, n);
    int bad = ferror(f); fclose(f);
    if (bad) return -1;
    uint8_t d[32]; nvg_sha256_final(&fh, d);
    nvg_sha256_field(h, d, sizeof d);
    return 0;
}

int nvg_shader_set_graphics_layout(struct nvg_shader *s, const char *rules, const char *vertex, const char *fragment) {
    glayout_free(s);
    if (!rules || !vertex || !fragment) return 0;
    if (lr_load(rules, &s->grules) || !s->grules.n || layout_parse(&s->glayout[0], s->glayout_mem[0], vertex) ||
        layout_parse(&s->glayout[1], s->glayout_mem[1], fragment)) { glayout_free(s); return -1; }
    /* the cache identity hashes the compute layout's directory but not this one: its contents go in the stage key */
    struct nvg_sha256 h; nvg_sha256_init(&h);
    nvg_sha256_field(&h, "nvg_shader graphics layout 1", 28);
    if (sha256_file(&h, rules) || sha256_file(&h, vertex) || sha256_file(&h, fragment)) { glayout_free(s); return -1; }
    nvg_sha256_final(&h, s->glayout_sum);
    s->has_glayout = 1;
    return 0;
}

/* the resolved words of a GLVC's type records (CONTRACT §11e): records right after the YAML's NUL, their count the
 * u32 at +4, 66 u32 each; -1 with the reason in note */
/* The NVG_SHADER_USE_* bits of one resource of a kernel's reflection in the compute layout: its binding's descriptor
 * kind there (entry word 1 + model, model 5: word 6) names its constant bank (nvg_s3_blob.h nvg_s3_use) */
static uint32_t res_bank(const struct lr_layout *lay, const char *kind, size_t kind_len, uint32_t set, uint32_t binding) {
#define IS(k) (kind_len == sizeof k - 1 && !memcmp(kind, k, kind_len))
    if (IS("push") || IS("shared")) return 0;
    if (IS("table")) return NVG_SHADER_USE_TABLE;
#undef IS
    if (set >= lay->nsets || !lay->entries[set] || binding >= lay->count[set]) return NVG_SHADER_USE_UNMEASURED;
    const uint32_t *e = lay->entries[set] + 36u * binding;
    switch (e[0] == 1 ? e[6] : 0) {
    case 0x30: return NVG_SHADER_USE_BANK0;
    case 1: return NVG_SHADER_USE_BANK3;
    case 2: return NVG_SHADER_USE_BANK4;
    default: return NVG_SHADER_USE_UNMEASURED;
    }
}
/* the banks of every resource a kernel's reflection lists ({"kind":"K","global":"G","set":S,"binding":B,...}) */
static uint32_t reflect_banks(const struct lr_layout *lay, const char *reflect) {
    const char *rs = reflect ? strstr(reflect, "\"resources\":[") : NULL;
    const char *re = rs ? strstr(rs, "],\"") : NULL;
    if (!rs || !re) return NVG_SHADER_USE_UNMEASURED;
    uint32_t u = 0;
    for (const char *k = rs; (k = strstr(k, "{\"kind\":\"")) && k < re; k += 9) {
        const char *v = k + 9, *q = strchr(v, '"');
        const char *ss = strstr(v, "\"set\":"), *bs = strstr(v, "\"binding\":");
        if (!q || !ss || !bs || ss > re || bs > re) return u | NVG_SHADER_USE_UNMEASURED;
        u |= res_bank(lay, v, (size_t)(q - v), (uint32_t)strtoul(ss + 6, NULL, 10), (uint32_t)strtoul(bs + 10, NULL, 10));
    }
    return u;
}


static int resolve_records(uint8_t *glvc, size_t len, uint32_t model, const struct lr_layout *lay, const struct lr_rules *rules,
                           char *note, size_t cap, uint32_t *shared_span) {
    const uint8_t *z = len > 24 ? memchr(glvc + 24, 0, len - 24) : NULL;
    uint32_t nrec = 0;
    if (z) memcpy(&nrec, glvc + 4, 4);
    size_t at = z ? (size_t)(z - glvc) + 1 : 0;
    uint32_t *rec = z && at + 264u * (size_t)nrec <= len ? malloc(264u * (size_t)nrec + 4) : NULL;   /* aligned */
    if (!rec) { snprintf(note, cap, "no record table in the GLVC"); return -1; }
    memcpy(rec, glvc + at, 264u * (size_t)nrec);
    int k = lr_resolve(rec, nrec, model, lay, rules, note, cap);
    if (k >= 0 && shared_span) *shared_span = nvg_place_shared(rec, nrec);
    if (k >= 0) memcpy(glvc + at, rec, 264u * (size_t)nrec);
    free(rec);
    return k < 0 ? -1 : 0;
}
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

void nvg_shader_set_card(struct nvg_shader *s, uint32_t device_id) {
    switch (device_id >> 8) {   /* PCI device ids by generation (NVIDIA's supported-gpus.json); only the RTX 5050 is verified */
    case 0x1e: case 0x1f: case 0x21: s->arch = "NVVM_ARCH_TURING_7_5"; break;
    case 0x22: case 0x24: case 0x25: s->arch = "NVVM_ARCH_AMPERE_8_6"; break;
    case 0x26: case 0x27: case 0x28: s->arch = "NVVM_ARCH_ADA_8_9"; break;
    default: s->arch = NULL; break;
    }
}

int nvg_shader_set_arch(struct nvg_shader *s, uint32_t major, uint32_t minor) {
    /* the families of libnvidia-gpucomp 620.85.02's NVVM_ARCH_* names, by compute capability major (8.9 is Ada) */
    const char *fam = major == 7 ? "TURING" : major == 8 ? (minor == 9 ? "ADA" : "AMPERE") : major == 9 ? "HOPPER"
                    : major >= 10 && major <= 12 ? "BLACKWELL" : NULL;
    if (!s || !fam) return 0;
    snprintf(s->arch_buf, sizeof s->arch_buf, "NVVM_ARCH_%s_%u_%u", fam, major, minor);
    s->arch = major == 12 && minor == 0 ? NULL : s->arch_buf;   /* 12.0: the templates' own card, the RTX 50 */
    return 1;
}

void nvg_shader_destroy(struct nvg_shader *s) {
    if (!s) return;
    layout_free(s); glayout_free(s);
    free(s->templates); free(s->dp_templates); free(s);
}

void nvg_shader_stage_free(struct nvg_shader_stage *st) {
    free(st->nvuc); free(st->glvc); free(st->links); free(st->error);
    memset(st, 0, sizeof *st);
}

int nvg_shader_set_object_layout(struct nvg_shader *s, const char *object) {
    if (!s->has_glayout || !object) return -1;
    for (unsigned i = 0; i < 32; i++) { free(s->glayout_mem[3][i]); s->glayout_mem[3][i] = NULL; }
    memset(&s->glayout[3], 0, sizeof s->glayout[3]); s->has_object_layout = 0;
    if (layout_parse(&s->glayout[3], s->glayout_mem[3], object)) return -1;
    struct nvg_sha256 h; nvg_sha256_init(&h);
    nvg_sha256_field(&h, "nvg_shader object layout 1", 26);
    if (sha256_file(&h, object)) return -1;
    nvg_sha256_final(&h, s->object_sum);
    s->has_object_layout = 1;
    return 0;
}

static const char *const stage_name[] = { "kernel", "vertex", "fragment", "mesh", "object" };

int nvg_shader_set_tess_layout(struct nvg_shader *s, const char *tese) {
    if (!s->has_glayout || !tese) return -1;
    for (unsigned i = 0; i < 32; i++) { free(s->glayout_mem[2][i]); s->glayout_mem[2][i] = NULL; }
    memset(&s->glayout[2], 0, sizeof s->glayout[2]); s->has_tess_layout = 0;
    if (layout_parse(&s->glayout[2], s->glayout_mem[2], tese)) return -1;
    struct nvg_sha256 h; nvg_sha256_init(&h);
    nvg_sha256_field(&h, "nvg_shader tess layout 1", 24);
    if (sha256_file(&h, tese)) return -1;
    nvg_sha256_final(&h, s->tess_sum);
    s->has_tess_layout = 1;
    return 0;
}

/* The key of one stage's result: everything nvg_shader_stage_nvuc's output depends on besides the identity (the
 * templates' and compute layout's contents, the binary, the driver: nvg_shader_cache_identity). The template paths are
 * left out (their contents are in the identity, so moving the bundle keeps the cache). */
static void stage_key(const struct nvg_shader *s, int stage, int gstage, const struct nvg_glvc_state *gs, int argc,
                      const char *const *argv, const void *air, size_t air_len, uint8_t key[32]) {
    struct nvg_sha256 h;
    nvg_sha256_init(&h);
    nvg_sha256_field(&h, "nvg_shader stage 3", 18);   /* 3: threadgroup stride; 2: location globals, switch lowering, spill retry */
    nvg_sha256_u32(&h, (uint32_t)stage);
    nvg_sha256_u32(&h, (uint32_t)(stage == AIR2NVVM_KERNEL ? s->has_layout : 0));
    if (stage != AIR2NVVM_KERNEL) {   /* the GLVC's state keys, field by field (no padding bytes) */
        nvg_sha256_u32(&h, (uint32_t)gstage);
        nvg_sha256_u32(&h, gs->fragment_output_mask);
        nvg_sha256_u32(&h, (uint32_t)gs->per_sample_shading); nvg_sha256_u32(&h, (uint32_t)gs->has_depth_stencil_writes);
        nvg_sha256_field(&h, gs->blend_mode, sizeof gs->blend_mode); nvg_sha256_field(&h, gs->blend_format, sizeof gs->blend_format);
        for (unsigned i = 0; i < 8; i++) nvg_sha256_u32(&h, gs->dead_output[i]);
        nvg_sha256_u32(&h, (uint32_t)gs->mesh_uses_task_shader); nvg_sha256_u32(&h, (uint32_t)gs->unmeasured);
        /* the graphics layout's resolved words (nvg_shader_set_graphics_layout): with or without, and which */
        nvg_sha256_u32(&h, (uint32_t)s->has_glayout);
        if (s->has_glayout) nvg_sha256_field(&h, s->glayout_sum, sizeof s->glayout_sum);
        nvg_sha256_u32(&h, (uint32_t)s->has_tess_layout);
        if (s->has_tess_layout) nvg_sha256_field(&h, s->tess_sum, sizeof s->tess_sum);
        nvg_sha256_u32(&h, (uint32_t)s->has_object_layout);
        if (s->has_object_layout) nvg_sha256_field(&h, s->object_sum, sizeof s->object_sum);
    }
    nvg_sha256_u32(&h, (uint32_t)argc);
    for (int i = 0; i < argc; i++) {
        nvg_sha256_field(&h, argv[i], strlen(argv[i]));
        if ((!strcmp(argv[i], "--templates") || !strcmp(argv[i], "--dp-templates")) && i + 1 < argc) i++;
    }
    nvg_sha256_field(&h, air, air_len);
    nvg_sha256_final(&h, key);
}

/* a stored result into out (taking the entry's buffers) */
static void from_entry(struct nvg_shader_stage *out, struct nvg_sc_entry *e) {
    out->info = e->info; out->use = e->use; out->reads_table = (e->use & NVG_SHADER_USE_TABLE) != 0;
    out->links = e->links; out->nvuc = e->nvuc; out->nvuc_len = e->nvuc_len;
    e->links = NULL; e->nvuc = NULL;
}

/* ---- refused stages, kept for replay (Isaac 17-dic, auditoría causa 3: the shaders apps build at run time) ----
 * Every stage the translator or the compiler refuses in a real process is written, once, to NVG_REFUSED_DIR (default
 * $HOME/Library/Caches/com.theformidable.nvgmetal/refused; "0" turns it off): <key>.air (the function's module as given)
 * and <key>.job (stage, air2nvvm's options, the pipeline-state keys, the error). tools/replay_refused.sh replays them
 * with air2nvvm in the cloud, so a refusal an app hit at run time joins the sweep. At most 512 records. */
struct stage_capture { int n, stage, gstage, have; const char *sname; const char *a[66]; struct nvg_glvc_state gs; };
/* At max records the oldest go (.job and .air), so new refusals keep being recorded (a full folder stopped them: PB7) */
static void refused_evict(const char *dir, unsigned max) {
    for (;;) {
        unsigned count = 0;
        time_t oldest_t = 0;
        char oldest[80] = "";
        DIR *dd = opendir(dir);
        if (!dd) return;
        struct dirent *e;
        while ((e = readdir(dd))) {
            const char *dot = strrchr(e->d_name, '.');
            if (!dot || strcmp(dot, ".job") || dot - e->d_name != 64) continue;
            char p[1300];
            struct stat st;
            snprintf(p, sizeof p, "%.1000s/%.69s", dir, e->d_name);
            if (stat(p, &st)) continue;
            count++;
            if (!oldest[0] || st.st_mtime < oldest_t) { oldest_t = st.st_mtime; snprintf(oldest, sizeof oldest, "%.64s", e->d_name); }
        }
        closedir(dd);
        if (count < max || !oldest[0]) return;
        char p[1300];
        snprintf(p, sizeof p, "%.1000s/%s.job", dir, oldest);
        if (unlink(p)) return;
        snprintf(p, sizeof p, "%.1000s/%s.air", dir, oldest);
        unlink(p);
    }
}
static void refused_capture(const struct nvg_shader_fn *fn, const struct stage_capture *cp, int r, const char *error) {
    if (!cp->have || r == NVG_SHADER_OK || r == NVG_SHADER_NO_MEMORY || r == NVG_SHADER_ARCHIVE_MISS || !fn->air || !fn->air_len) return;
    const char *env = getenv("NVG_REFUSED_DIR");
    if (env && (!*env || !strcmp(env, "0"))) return;
    char dir[1100];
    if (env) snprintf(dir, sizeof dir, "%.1000s", env);
    else {
        const char *home = getenv("HOME");
        if (!home || !*home) return;
        char up[1024]; if (strlen(home) > 900) return;
        snprintf(up, sizeof up, "%s/Library/Caches/com.theformidable.nvgmetal", home);
        mkdir(up, 0755);
        snprintf(dir, sizeof dir, "%.1000s/refused", up);
    }
    mkdir(dir, 0755);
    uint8_t key[32];
    {   /* the record's name: the stage, its options and its module (the bundle's template paths left out) */
        struct nvg_sha256 h;
        nvg_sha256_init(&h);
        nvg_sha256_field(&h, "nvg_shader refused 1", 20);
        nvg_sha256_field(&h, cp->sname, strlen(cp->sname));
        nvg_sha256_u32(&h, (uint32_t)cp->gstage);
        nvg_sha256_field(&h, &cp->gs, sizeof cp->gs);
        for (int i = 0; i < cp->n; i++) {
            nvg_sha256_field(&h, cp->a[i], strlen(cp->a[i]));
            if ((!strcmp(cp->a[i], "--templates") || !strcmp(cp->a[i], "--dp-templates")) && i + 1 < cp->n) i++;
        }
        nvg_sha256_field(&h, fn->air, fn->air_len);
        nvg_sha256_final(&h, key);
    }
    char hex[65]; for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", key[i]);
    char path[1300];
    snprintf(path, sizeof path, "%s/%s.job", dir, hex);
    struct stat sb;
    if (!stat(path, &sb)) return;   /* recorded before */
    refused_evict(dir, 512);
    snprintf(path, sizeof path, "%s/%s.air", dir, hex);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t done = 0;
    while (done < fn->air_len) { ssize_t k = write(fd, (const uint8_t *)fn->air + done, fn->air_len - done); if (k <= 0) break; done += (size_t)k; }
    close(fd);
    if (done != fn->air_len) { unlink(path); return; }
    snprintf(path, sizeof path, "%s/%s.job", dir, hex);
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "stage %s\ngstage %d\nresult %d\n", cp->sname, cp->gstage, r);
    for (int i = 0; i < cp->n; i++) {
        if ((!strcmp(cp->a[i], "--templates") || !strcmp(cp->a[i], "--dp-templates")) && i + 1 < cp->n) {
            fprintf(f, "arg %s\narg @%s\n", cp->a[i], cp->a[i] + 2); i++; continue;   /* the bundle's: replaced on replay */
        }
        fprintf(f, "arg %s\n", cp->a[i]);
    }
    fprintf(f, "state ");
    for (size_t i = 0; i < sizeof cp->gs; i++) fprintf(f, "%02x", ((const uint8_t *)&cp->gs)[i]);
    fprintf(f, "\nerror %s\n", error ? error : "?");
    fclose(f);
}

void nvg_shader_keep_refused(const void *air, size_t air_len, int argc, const char *const *argv, const char *what, const char *error) {
    struct stage_capture cp;
    memset(&cp, 0, sizeof cp);
    if (argc < 0 || argc > 66) return;
    struct nvg_shader_fn fn = { air, air_len, NULL, { 0, 0, 0 }, 0, NULL };
    cp.n = argc; cp.have = 1; cp.sname = what ? what : "reflection";
    for (int i = 0; i < argc; i++) cp.a[i] = argv[i];
    refused_capture(&fn, &cp, NVG_SHADER_REFUSED, error);
}
static int stage_nvuc(struct nvg_shader *s, const struct nvg_shader_fn *fn, int stage, const struct nvg_render_state *rs,
                      const struct nvg_fragment_reads *reads, const char *link, struct nvg_shader_stage *out, struct stage_capture *cp);
int nvg_shader_stage_nvuc(struct nvg_shader *s, const struct nvg_shader_fn *fn, int stage, const struct nvg_render_state *rs,
                          const struct nvg_fragment_reads *reads, const char *link, struct nvg_shader_stage *out) {
    struct stage_capture cp; cp.have = 0;
    int r = stage_nvuc(s, fn, stage, rs, reads, link, out, &cp);
    if (r) refused_capture(fn, &cp, r, out->error);
    return r;
}
static int stage_nvuc(struct nvg_shader *s, const struct nvg_shader_fn *fn, int stage, const struct nvg_render_state *rs,
                      const struct nvg_fragment_reads *reads, const char *link, struct nvg_shader_stage *out, struct stage_capture *cp) {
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

    const char *a[66]; int n = 0;
    char ls[48], om[16];
    if (fn->entry) { a[n++] = "--entry"; a[n++] = fn->entry; }
    if (fn->local[0]) {
        snprintf(ls, sizeof ls, "%u,%u,%u", fn->local[0], fn->local[1] ? fn->local[1] : 1, fn->local[2] ? fn->local[2] : 1);
        a[n++] = "--local-size"; a[n++] = ls;
    }
    if (stage == AIR2NVVM_FRAGMENT) { snprintf(om, sizeof om, "0x%x", gs.fragment_output_mask); a[n++] = "--output-mask"; a[n++] = om; }
    char sm[16];
    if (stage == AIR2NVVM_FRAGMENT && rs->samples > 1) { snprintf(sm, sizeof sm, "%u", rs->samples); a[n++] = "--samples"; a[n++] = sm; }
    char am[16];
    if ((stage == AIR2NVVM_VERTEX || stage == AIR2NVVM_FRAGMENT) && rs->amplification > 1) {
        snprintf(am, sizeof am, "%u", rs->amplification); a[n++] = "--amplification"; a[n++] = am;
    }
    if (stage == AIR2NVVM_VERTEX || stage == AIR2NVVM_FRAGMENT || stage == AIR2NVVM_MESH) {
        if (link && *link) { a[n++] = "--link"; a[n++] = link; }
        a[n++] = "--link-auto";
    }
    a[n++] = "--templates"; a[n++] = s->templates; a[n++] = "--dp-templates"; a[n++] = s->dp_templates;
    a[n++] = "--opt"; a[n++] = s->opt;
    if (s->arch) { a[n++] = "--arch"; a[n++] = s->arch; }
    a[n++] = "--heap-index"; a[n++] = "raw";   /* NVGMetal's heap: index 0 is "no resource" (Binding ABI v2) */
    /* the object layout's own set (nvg_device_object_layout, M11), with the address table in memory behind push words 10-11
     * (nvg_render.h NVG_OBJECT_PUSH_TABLE: the driver hands the task stage a wrong set 3 table) */
    /* --slot-mirror: the driver hands the task stage the mesh's set 0 descriptors, so the object's textures and samplers sit
     * at the far end of each band there (nvg_device.c nvg_args_object_mirror), clear of the mesh's own */
    if (stage == AIR2NVVM_OBJECT) { a[n++] = "--set"; a[n++] = "3"; a[n++] = "--table-push"; a[n++] = "10"; a[n++] = "--slot-mirror"; }
    if (fn->argc > (int)(sizeof a / sizeof *a) - n) { out->error = dup_str("nvg_shader: too many air2nvvm options"); return NVG_SHADER_WRONG_STAGE; }
    for (int i = 0; i < fn->argc; i++) a[n++] = fn->argv[i];
    cp->n = n; cp->stage = stage; cp->gstage = gstage; cp->gs = gs; cp->have = 1; cp->sname = stage_name[stage];
    for (int i = 0; i < n; i++) cp->a[i] = a[i];

    /* the pipeline's archives first, then the app cache: a stage compiled before is neither translated nor compiled */
    uint8_t key[32];
    struct nvg_shader_scope *sc = scope_top;
    if (s->cache || sc) stage_key(s, stage, gstage, &gs, n, a, fn->air, fn->air_len, key);
    struct nvg_sc_entry e;
    int found = 0;
    for (unsigned i = 0; sc && i < sc->n_archives && !found; i++) found = nvg_shader_cache_get(sc->archives[i], key, &e) == NVG_SC_OK;
    if (!found && sc && sc->fail_on_miss) {
        out->error = fmt("nvg_shader: %s function %s is not in the pipeline's binary archives (FailOnBinaryArchiveMiss)",
                         stage_name[stage], fn->entry ? fn->entry : "(the entry)");
        return NVG_SHADER_ARCHIVE_MISS;
    }
    if (!found && s->cache) found = nvg_shader_cache_get(s->cache, key, &e) == NVG_SC_OK;
    if (found && (e.info.stage != stage || !e.nvuc_len)) { nvg_sc_entry_free(&e); found = 0; }   /* cannot happen with a sound key */
    if (found) {
        if (sc && sc->record) nvg_shader_cache_put(sc->record, key, &e);
        from_entry(out, &e);
        return NVG_SHADER_OK;
    }

    int no_spill = 0, no_opt = 0;
again:;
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
        const char *bm = t.reflect ? strstr(t.reflect, "\"buffer_mask\":") : NULL;
        out->reads_table = bm && strtoul(bm + 14, NULL, 10) != 0;
        if (out->reads_table) out->use |= NVG_SHADER_USE_TABLE;
        if (s->has_layout) out->use |= reflect_banks(&s->layout, t.reflect);
        out->glvc = t.glvc; out->glvc_len = t.glvc_len; t.glvc = NULL;
        if (s->has_layout) {   /* the records' resolved words from the compute layout (CONTRACT §11e) */
            char note[200] = "";
            uint32_t span = 0;
            if (resolve_records(out->glvc, out->glvc_len, 5, &s->layout, &s->rules, note, sizeof note, &span)) {
                out->error = fmt("nvg_shader: resolved record words: %s", note[0] ? note : "no record table in the GLVC");
                air2nvvm_out_free(&t);
                return NVG_SHADER_STATE;
            }
            if (span > out->info.shared_bytes) out->info.shared_bytes = span;   /* the state's threadgroup size covers the padding */
        }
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
        /* vertex and fragment stages: the resolved words from the graphics layout (pb41, models 0 and 4) */
        /* mesh stages: model 5268 (the NV mesh model) on the vertex stage's layout entries, the same in one pipeline
         * layout for both (pb41m, k1-results/pb41m-20261215) */
        if (s->has_glayout && (stage == AIR2NVVM_VERTEX || stage == AIR2NVVM_FRAGMENT || stage == AIR2NVVM_MESH)) {
            char note[200] = "";
            int fs = stage == AIR2NVVM_FRAGMENT, ms = stage == AIR2NVVM_MESH, tes = !fs && !ms && out->info.patch_kind != 0;   /* a post-tessellation vertex function: model 2 */
            if (tes && !s->has_tess_layout) {
                out->error = dup_str("nvg_shader: a post-tessellation vertex function needs the tessellation evaluation layout (nvg_shader_set_tess_layout)");
                air2nvvm_out_free(&t);
                return NVG_SHADER_STATE;
            }
            if (resolve_records(out->glvc, out->glvc_len, fs ? 4 : ms ? 5268 : tes ? 2 : 0, &s->glayout[fs ? 1 : tes ? 2 : 0], &s->grules, note, sizeof note, NULL)) {
                out->error = fmt("nvg_shader: resolved record words (%s): %s", fs ? "fragment" : ms ? "mesh" : tes ? "tessellation evaluation" : "vertex", note);
                air2nvvm_out_free(&t);
                return NVG_SHADER_STATE;
            }
        }
        /* object functions: model 5267 (the NV task model) on the object layout's own entries (set 3, pb41m otask, ronda 27
         * 15-dic): without them the compiler takes set 3's table as undefined and drops everything it feeds */
        if (stage == AIR2NVVM_OBJECT && s->has_glayout) {   /* with the graphics layout measured, as the other stages */
            char note[200] = "";
            if (!s->has_object_layout) {
                out->error = dup_str("nvg_shader: an object function needs the object layout (graphics-layout/object.txt, nvg_shader_set_object_layout)");
                air2nvvm_out_free(&t);
                return NVG_SHADER_STATE;
            }
            if (resolve_records(out->glvc, out->glvc_len, 5267, &s->glayout[3], &s->grules, note, sizeof note, NULL)) {
                out->error = fmt("nvg_shader: resolved record words (object): %s", note);
                air2nvvm_out_free(&t);
                return NVG_SHADER_STATE;
            }
        }
    }
    air2nvvm_out_free(&t);
    struct nvg_s3_compile_info ci;
    int c = nvg_s3_compile_info(s->cc, out->glvc, out->glvc_len, &out->nvuc, &out->nvuc_len, &ci);
    /* NVIDIA's optimizer never returns on some kernels (nvg_s3_compile.c): the same stage at NVVM_OPT_LEVEL_NONE
     * compiles in a second and computes the same, only slower. Cached under the first attempt's key, so once. */
    if (c == NVG_S3_COMPILE_TIMEOUT && !no_opt) {
        for (int i = 0; i + 1 < n; i++) if (!strcmp(a[i], "--opt")) a[i + 1] = "NONE";
        no_opt = 1;
        fprintf(stderr, "nvg_shader: %s: NVIDIA's compiler did not return; compiled again without optimization\n",
                fn->entry ? fn->entry : "(the entry)");
#ifdef __APPLE__
        /* stderr goes nowhere in WindowServer; tools/tanda/80-mtl-compilacion.sh counts these lines */
        nvg_log("NVGMetal: %s: NVIDIA's compiler did not return; compiled again without optimization",
                fn->entry ? fn->entry : "(the entry)");
#endif
        nvg_shader_stage_free(out);
        goto again;
    }
    if (c) { out->error = fmt("nvg_s3_compile %d", c); return c == NVG_S3_COMPILE_NO_MEMORY ? NVG_SHADER_NO_MEMORY : NVG_SHADER_COMPILE; }
    uint32_t kind = 0;
    /* section 0x3c: NVIDIA's compiler spilled registers to shared memory, which the state words of no export cover.
     * Compiled again with one register target it does not (kernel sweep of 2026-12-10: 363 of 380). */
    if (stage == AIR2NVVM_KERNEL && !no_spill && n < (int)(sizeof a / sizeof *a) &&
        nvg_s3_nvuc_unknown_kind(out->nvuc, out->nvuc_len, &kind) == 1 && kind == 0x3c) {
        a[n++] = "--no-smem-spill";
        no_spill = 1;
        nvg_shader_stage_free(out);
        goto again;
    }
    if (stage == AIR2NVVM_KERNEL) out->use |= (ci.bank0_16 > 0xffffu ? 0xffffu : ci.bank0_16) << 16;
    if (s->cache || (sc && sc->record)) {   /* a store that fails (disk full, sandbox) only costs the next compile */
        struct nvg_sc_entry ne = { out->info, out->use, out->links, out->nvuc, out->nvuc_len };
        if (s->cache) nvg_shader_cache_put(s->cache, key, &ne);
        if (sc && sc->record) nvg_shader_cache_put(sc->record, key, &ne);
    }
    if (s->on_compiled) s->on_compiled(s->on_compiled_ctx, stage, fn, rs, reads, link);
    return NVG_SHADER_OK;
}

static int function_info(struct nvg_shader *s, const struct nvg_shader_fn *fn, int graphics, struct air2nvvm_info *info, char **error);
int nvg_shader_function_info(struct nvg_shader *s, const struct nvg_shader_fn *fn, struct air2nvvm_info *info, char **error) {
    return function_info(s, fn, 0, info, error);
}
int nvg_shader_function_info_graphics(struct nvg_shader *s, const struct nvg_shader_fn *fn, struct air2nvvm_info *info, char **error) {
    return function_info(s, fn, 1, info, error);
}
static int function_info(struct nvg_shader *s, const struct nvg_shader_fn *fn, int graphics, struct air2nvvm_info *info, char **error) {
    if (error) *error = NULL;
    const char *a[64]; int n = 0;
    if (fn->entry) { a[n++] = "--entry"; a[n++] = fn->entry; }
    a[n++] = "--heap-index"; a[n++] = "raw";   /* NVGMetal's heap, as the compile above: is_null_texture needs it */
    if (graphics) a[n++] = "--link-auto";      /* a vertex or fragment function's varyings take locations of their own: nothing here links them */
    a[n++] = "--info-local";                    /* a mesh or object function's threadgroup size comes with the draw: none changes its reflection */
    if (fn->argc < 0 || fn->argc > 60) { if (error) *error = dup_str("nvg_shader: too many air2nvvm options"); return NVG_SHADER_WRONG_STAGE; }
    for (int i = 0; i < fn->argc; i++) a[n++] = fn->argv[i];
    uint8_t key[32];
    struct nvg_shader_scope *sc = scope_top;
    if (s->cache || sc) {
        struct nvg_sha256 h;
        nvg_sha256_init(&h);
        nvg_sha256_field(&h, "nvg_shader info 3", 17);   /* 3: the info says whether it writes the viewport index */
        nvg_sha256_u32(&h, (uint32_t)n);
        for (int i = 0; i < n; i++) nvg_sha256_field(&h, a[i], strlen(a[i]));
        nvg_sha256_field(&h, fn->air, fn->air_len);
        nvg_sha256_final(&h, key);
    }
    struct nvg_sc_entry e;
    int found = 0;
    for (unsigned i = 0; sc && i < sc->n_archives && !found; i++) found = nvg_shader_cache_get(sc->archives[i], key, &e) == NVG_SC_OK;
    if (!found && s->cache) found = nvg_shader_cache_get(s->cache, key, &e) == NVG_SC_OK;
    if (found && e.nvuc_len) { nvg_sc_entry_free(&e); found = 0; }
    if (found) {
        *info = e.info;
        if (sc && sc->record) nvg_shader_cache_put(sc->record, key, &e);
        nvg_sc_entry_free(&e);
        return NVG_SHADER_OK;
    }
    struct air2nvvm_out t;
    int r = air2nvvm_translate(fn->air, fn->air_len, n, a, &t);
    if (r) {
        char *why = r == AIR2NVVM_REFUSED && t.error ? fmt("air2nvvm: %s", t.error) : fmt("air2nvvm_translate %d", r);
        air2nvvm_out_free(&t);
        const int res = r == AIR2NVVM_NO_MEMORY ? NVG_SHADER_NO_MEMORY : NVG_SHADER_REFUSED;
        {   /* the function's reflection refused (pipeline creation asks it first): kept for replay as stage "info" */
            struct stage_capture cp;
            memset(&cp, 0, sizeof cp);
            cp.n = n; cp.stage = AIR2NVVM_KERNEL; cp.have = 1; cp.sname = graphics ? "info-graphics" : "info";
            for (int i = 0; i < n; i++) cp.a[i] = a[i];
            refused_capture(fn, &cp, res, why);
        }
        if (error) *error = why; else free(why);
        return res;
    }
    *info = t.info;
    air2nvvm_out_free(&t);
    if (s->cache || (sc && sc->record)) {
        struct nvg_sc_entry ne = { *info, 0, NULL, NULL, 0 };
        if (s->cache) nvg_shader_cache_put(s->cache, key, &ne);
        if (sc && sc->record) nvg_shader_cache_put(sc->record, key, &ne);
    }
    return NVG_SHADER_OK;
}

void nvg_shader_fragment_reads(const struct air2nvvm_info *f, struct nvg_fragment_reads *out) {
    memset(out, 0, sizeof *out);
    out->frag_coord = f->frag_coord; out->point_coord = f->point_coord; out->builtins = f->builtins & (31u | 1536u);   /* the inputs only: 32..256 are what the fragment writes (twin), 512/1024 barycentrics */
    for (unsigned i = 0; i < f->n_twin && i < 32; i++) { out->in[i].location = f->twin[i].location; out->in[i].read = f->twin[i].read; }
    out->count = f->n_twin < 32 ? f->n_twin : 32;
}

static void twin_output_of(uint32_t fmt0, uint8_t *type, uint8_t *size);
void nvg_shader_twin_output(const struct nvg_render_state *rs, uint8_t *type, uint8_t *size) {
    twin_output_of(rs && rs->color_count ? rs->color[0].pixel_format : 0, type, size);
}
static void twin_output_of(uint32_t fmt0, uint8_t *type, uint8_t *size) {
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
    out->frag_coord = f->frag_coord; out->point_coord = f->point_coord; out->builtins = f->builtins & ~NVG_S3_TWIN_DISCARDS;   /* the twin does not discard: keys and cache ids as before */
    nvg_shader_twin_output(rs, &out->out_type, &out->out_size);
    /* the other colour attachments are written too: the keys of a twin that wrote location 0 only were refused with the
     * real fragment of a two-attachment pipeline (K1 12-dic, ControlCenter) */
    for (uint32_t i = 1; rs && i < rs->color_count && i < 8; i++) {
        uint8_t t = 0, z = 0;
        if (rs->color[i].pixel_format) twin_output_of(rs->color[i].pixel_format, &t, &z);
        out->extra_type[i - 1] = t; out->extra_size[i - 1] = z;
        out->n_extra = (uint8_t)i;
    }
}

static VkResult fail_with(char **error, struct nvg_shader_stage *st, int code) {
    if (error) { *error = st->error; st->error = NULL; }
    (void)code;
    return VK_ERROR_INITIALIZATION_FAILED;
}

VkResult nvg_shader_compute_plan(struct nvg_shader *s, const struct nvg_shader_fn *kernel, struct nvg_shader_stage *k,
                                 uint8_t state[NVG_S3_STATE_SIZE], int *has_state, char **error) {
    if (error) *error = NULL;
    *has_state = 0;
    int r = nvg_shader_stage_nvuc(s, kernel, AIR2NVVM_KERNEL, NULL, NULL, NULL, k);
    if (r) { VkResult v = fail_with(error, k, r); nvg_shader_stage_free(k); return v; }
    if (!s->has_layout) return VK_SUCCESS;
    /* the state block of the compute layout (pb40b: the storage-buffer state on the table layout faulted, Xid 13;
     * pb40c measured the table layout's): only a layout whose state an export has shown */
    uint64_t fp = lr_fp(&s->layout);
    if (fp != NVG_S3_TABLE_LAYOUT_FP && fp != NVG_S3_ARGS_LAYOUT_FP && fp != NVG_S3_ARGS_TESS_LAYOUT_FP) {
        if (error) *error = fmt("nvg_shader: no measured S3 compute state for layout %016llx (measured: %016llx pb40c, "
                                "%016llx pb41, %016llx pb50)", (unsigned long long)fp, (unsigned long long)NVG_S3_TABLE_LAYOUT_FP,
                                (unsigned long long)NVG_S3_ARGS_LAYOUT_FP, (unsigned long long)NVG_S3_ARGS_TESS_LAYOUT_FP);
        nvg_shader_stage_free(k);
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    if (k->use & NVG_SHADER_USE_UNMEASURED) {
        if (error) *error = fmt("nvg_shader: the kernel binds a resource whose constant bank no S3 export of this layout "
                                "has shown (reflection resources against the layout's descriptor kinds)");
        nvg_shader_stage_free(k);
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    struct nvg_s3_mem m;
    int mr = nvg_s3_nvuc_memory(k->nvuc, k->nvuc_len, &m);
    nvg_s3_mem_generic_as_global(&m);   /* generic LD/ST: device memory (+0x2dc = 5), not refused */
    if (mr) {   /* NVuc that does not parse */
        /* the whole 128-bit word goes in the message: it is what shader/nvvm_graphics/tools/oracle/words.txt takes to
         * have nvdisasm name the opcode (K1 24H241 2026-12-11, math_precision: 0x310) */
        if (error) *error = mr == NVG_S3_UNSUPPORTED
            ? fmt("nvg_shader: the kernel's code has opcode 0x%03x, which no disassembled NVuc has shown (nvg_s3_opclass.h): "
                  "its memory class decides S3 state +0x2dc; word 0x%08x 0x%08x 0x%08x 0x%08x", m.unknown_op,
                  m.unknown_words[0], m.unknown_words[1], m.unknown_words[2], m.unknown_words[3])
            : fmt("nvg_shader: kernel NVuc unreadable (%x)", (unsigned)mr);
        nvg_shader_stage_free(k);
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    /* pb40c, pb41, pb42: the words that follow what the kernel uses (nvg_s3_blob.h nvg_s3_state_compute_used) */
    struct nvg_s3_use u = { NVG_SHADER_USE_BANK0_16(k->use), (k->use & NVG_SHADER_USE_TABLE) != 0, (k->use & NVG_SHADER_USE_BANK0) != 0,
                            (k->use & NVG_SHADER_USE_BANK3) != 0, (k->use & NVG_SHADER_USE_BANK4) != 0,
                            m.global_load || m.global_store };
    /* a kernel that reads no address table (no device buffer: 0x30 without bit 0, 0x2dc = 2, pb42's cimgonly) ran on
     * the GPU and its image stores were lost: 14th K1, tex_rw / tex_fstore_ng / tex_sample 0/256 while the same
     * kernels writing a buffer too (rw-buf, fstore-buf, sample-buf) gave 256/256, the code otherwise the same. Such a
     * kernel takes the words of the configuration the GPU has run (table bound, 0x2dc = 5), whatever it reads. */
    if (!u.table) { u.table = 1; u.global = 1; }
    nvg_s3_state_compute_used(state, k->info.local[0], k->info.local[1], k->info.local[2], k->info.shared_bytes, &u);
    *has_state = 1;
    return VK_SUCCESS;
}

VkResult nvg_shader_compute_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkComputePipelineCreateInfo *ci,
                                     const struct nvg_s3_id *layout, const struct nvg_shader_fn *kernel, VkPipeline *out,
                                     char **error) {
    struct nvg_shader_stage k;
    uint8_t st[NVG_S3_STATE_SIZE];
    int has_state;
    VkResult v = nvg_shader_compute_plan(s, kernel, &k, st, &has_state, error);
    if (v) return v;
    if (has_state) v = nvg_s3_compute_pipeline_state(c, ci, layout, k.nvuc, k.nvuc_len, k.info.local, st, out);
    else v = nvg_s3_compute_pipeline(c, ci, layout, k.nvuc, k.nvuc_len, k.info.local, k.info.shared_bytes, out);
    if (v && error) {
        struct nvg_s3_stats sst; nvg_s3_ctx_stats(c, &sst);
        *error = fmt("nvg_s3_compute_pipeline %d: %s", (int)v, sst.why ? sst.why : "?");
    }
    nvg_shader_stage_free(&k);
    return v;
}

VkResult nvg_shader_render_plan(struct nvg_shader *s, const struct nvg_render_state *rs, const struct nvg_shader_fn *vertex,
                                const struct nvg_shader_fn *fragment, struct nvg_shader_stage *v, struct nvg_shader_stage *f,
                                struct nvg_s3_twin_spec *twin, uint8_t vstate[NVG_S3_STATE_SIZE],
                                uint8_t fstate[NVG_S3_STATE_SIZE], int *has_state, char **error) {
    if (error) *error = NULL;
    *has_state = 0;
    memset(v, 0, sizeof *v); memset(f, 0, sizeof *f);
    if (rs->object_stage) {
        if (error) *error = dup_str("nvg_shader: a vertex render pipeline has no object stage");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
    int r = nvg_shader_stage_nvuc(s, fragment, AIR2NVVM_FRAGMENT, rs, NULL, NULL, f);
    if (r) { res = fail_with(error, f, r); goto fail; }
    struct nvg_fragment_reads reads;
    nvg_shader_fragment_reads(&f->info, &reads);
    r = nvg_shader_stage_nvuc(s, vertex, AIR2NVVM_VERTEX, rs, &reads, f->links, v);
    if (r) { res = fail_with(error, v, r); goto fail; }
    if (v->info.patch_kind) {   /* a post-tessellation vertex function is an evaluation stage: nvg_shader_tess_pipeline (NVG_TESSELLATION=1) */
        if (error) *error = dup_str("nvg_shader: a post-tessellation vertex function ([[patch(...)]]) needs a tessellated pipeline (NVG_TESSELLATION=1, nvg_shader_tess_pipeline)");
        res = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    nvg_shader_twin(&f->info, rs, twin);
    if (!s->has_glayout) return VK_SUCCESS;
    /* NVGMetal's graphics layout: each stage's state words (pb41, pb42: nvg_s3_blob.h nvg_s3_state_graphics_used),
     * from the memory instructions of its code; what no export has shown is refused, not guessed */
    struct nvg_s3_mem mv, mf;
    int a = nvg_s3_nvuc_memory(v->nvuc, v->nvuc_len, &mv), b = nvg_s3_nvuc_memory(f->nvuc, f->nvuc_len, &mf);
    const int fsi = !b && f->info.raster_order_groups;
    if (fsi) { mf.generic = 0; mf.global_store = mf.store_not_ticket; }   /* the interlock's own memory (oracle ofsi) */
    nvg_s3_mem_generic_as_global(&mv); nvg_s3_mem_generic_as_global(&mf);
    const char *why = a || b ? "an opcode no disassembled NVuc has shown (nvg_s3_opclass.h)"
                    /* a vertex SULD adds no state word: pb41v otab-0 (imageLoad of the storage heap) exports the same
                     * state as without it (+0x2dc = 5 for its global loads; k1-results/pb41v-20261214/s3_states.txt); nor do
                     * vertex stores: pb41vs ovst-0 (STG + SUST beside its LDG) exports +0x2dc = 5 only
                     * (k1-results/pb41vs-20261215/s3_states.txt). Stores with no global load (pb41 ovso, ovsso, ofsld,
                     * k1-results/m43-20261220): a device store alone gives +0x2dc = 5, a storage-texture store alone and a
                     * fragment that only reads storage textures give no word (nvg_s3_state_graphics_mem) */
                    : NULL;
    if (why) {
        const struct nvg_s3_mem *bad = a ? &mv : &mf;
        if (error) *error = a || b ? fmt("nvg_shader: graphics S3 state: %s, 0x%03x stage=%s words=%08x,%08x,%08x,%08x",
                                      why, bad->unknown_op, a ? "vertex" : "fragment",
                                      bad->unknown_words[0], bad->unknown_words[1], bad->unknown_words[2], bad->unknown_words[3])
                                   : fmt("nvg_shader: no S3 export has shown the graphics state of %s", why);
        res = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    nvg_s3_state_graphics_mem(vstate, 0, &mv);
    nvg_s3_state_graphics_mem(fstate, 1, &mf);
    if (fsi) nvg_s3_state_fragment_interlock(fstate);
    *has_state = 1;
    return VK_SUCCESS;
fail:
    nvg_shader_stage_free(f); nvg_shader_stage_free(v);
    return res;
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
    memset(&f, 0, sizeof f); memset(&v, 0, sizeof v); memset(&o, 0, sizeof o);
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
    struct nvg_s3_twin_spec twin;
    if (!mesh) {
        /* vertex + fragment: the same plan the CPU check of WindowServer's pipelines runs (tools/ws_pipelines.c) */
        uint8_t vst[NVG_S3_STATE_SIZE], fst[NVG_S3_STATE_SIZE];
        int has_state;
        res = nvg_shader_render_plan(s, rs, vertex_or_mesh, fragment, &v, &f, &twin, vst, fst, &has_state, error);
        if (res) return res;
        if (has_state) res = nvg_s3_graphics_pipeline_state(c, ci, layout, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, vst, fst, out);
        else res = nvg_s3_graphics_pipeline(c, ci, layout, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, out);
    } else {
        int r = nvg_shader_stage_nvuc(s, fragment, AIR2NVVM_FRAGMENT, rs, NULL, NULL, &f);
        if (r) { res = fail_with(error, &f, r); goto done; }
        struct nvg_fragment_reads reads;
        nvg_shader_fragment_reads(&f.info, &reads);
        r = nvg_shader_stage_nvuc(s, vertex_or_mesh, AIR2NVVM_MESH, rs, &reads, f.links, &v);
        if (r) { res = fail_with(error, &v, r); goto done; }
        if (object && (r = nvg_shader_stage_nvuc(s, object, AIR2NVVM_OBJECT, rs, NULL, NULL, &o))) { res = fail_with(error, &o, r); goto done; }
        nvg_shader_twin(&f.info, rs, &twin);
        if (object && s->has_glayout) {
            /* object + mesh + fragment: each stage's state words as for mesh + fragment; ronda 30 otask exports (LDG from the
             * object's [[buffer]]) differ from the default only in +0x2dc = 5 */
            struct nvg_s3_mem mo, mm, mf;
            int a = nvg_s3_nvuc_memory(o.nvuc, o.nvuc_len, &mo), b = nvg_s3_nvuc_memory(v.nvuc, v.nvuc_len, &mm),
                d = nvg_s3_nvuc_memory(f.nvuc, f.nvuc_len, &mf);
            nvg_s3_mem_generic_as_global(&mo); nvg_s3_mem_generic_as_global(&mm); nvg_s3_mem_generic_as_global(&mf);
            const char *why = a || b || d ? "an opcode no disassembled NVuc has shown (nvg_s3_opclass.h)"
                            /* stores with no global load: pb41 otso, otsso, omso, omsso, omfsld (k1-results/m43-20261220) */
                            : NULL;
            if (why) {
                if (error) *error = fmt("nvg_shader: no S3 export has shown the object pipeline state of %s", why);
                res = VK_ERROR_FEATURE_NOT_PRESENT;
                goto done;
            }
            uint8_t ost[NVG_S3_STATE_SIZE], mst[NVG_S3_STATE_SIZE], fst[NVG_S3_STATE_SIZE];
            nvg_s3_state_graphics_mem(ost, 0, &mo);
            nvg_s3_state_graphics_mem(mst, 0, &mm);
            nvg_s3_state_graphics_mem(fst, 1, &mf);
            res = nvg_s3_task_pipeline_state(c, ci, layout, o.nvuc, o.nvuc_len, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, ost, mst, fst, out);
        } else if (object) res = nvg_s3_task_pipeline(c, ci, layout, o.nvuc, o.nvuc_len, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, out);
        else if (s->has_glayout) {
            /* mesh + fragment: the state words as for vertex + fragment; pb41m omesh-1 (LDG, STG, SUST, SULD, TLD) exports
             * +0x2dc = 5 only (k1-results/pb41m-20261215/s3_states.txt) */
            struct nvg_s3_mem mm, mf;
            int a = nvg_s3_nvuc_memory(v.nvuc, v.nvuc_len, &mm), b = nvg_s3_nvuc_memory(f.nvuc, f.nvuc_len, &mf);
            nvg_s3_mem_generic_as_global(&mm); nvg_s3_mem_generic_as_global(&mf);
            const char *why = a || b ? "an opcode no disassembled NVuc has shown (nvg_s3_opclass.h)"
                            /* stores with no global load: pb41 omso, omsso, omfsld (k1-results/m43-20261220) */
                            : NULL;
            if (why) {
                if (error) *error = fmt("nvg_shader: no S3 export has shown the mesh pipeline state of %s", why);
                res = VK_ERROR_FEATURE_NOT_PRESENT;
                goto done;
            }
            uint8_t mst[NVG_S3_STATE_SIZE], fst[NVG_S3_STATE_SIZE];
            nvg_s3_state_graphics_mem(mst, 0, &mm);
            nvg_s3_state_graphics_mem(fst, 1, &mf);
            res = nvg_s3_graphics_pipeline_state(c, ci, layout, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, mst, fst, out);
        } else res = nvg_s3_graphics_pipeline(c, ci, layout, v.nvuc, v.nvuc_len, f.nvuc, f.nvuc_len, &twin, out);
    }
    if (res && error) {
        struct nvg_s3_stats sst; nvg_s3_ctx_stats(c, &sst);
        *error = fmt("%s %d: %s", object ? "nvg_s3_task_pipeline" : "nvg_s3_graphics_pipeline", (int)res, sst.why ? sst.why : "?");
    }
done:
    nvg_shader_stage_free(&f); nvg_shader_stage_free(&v); nvg_shader_stage_free(&o);
    return res;
}

/* ---- tessellated pipelines ------------------------------------------------------------------------------------------- */
/* nvg_render.h's TESS_TRIANGLE / _QUAD and TESS_FACTOR_PER_PATCH (the render core is not linked into every user of this file) */
#define TESS_TRIANGLE 1u
#define TESS_QUAD 2u
#define TESS_FACTOR_PER_PATCH 1u
/* the number class of a Metal vertex format (nvg_render_fmt.c's table): the type of the pass-through stage's input */
static unsigned vertex_class(uint32_t f) {
    switch (f) {
    case 1: case 2: case 3: case 13: case 14: case 15: case 36: case 37: case 38: case 39: case 45: case 49: return NVG_S3_TWIN_U32;
    case 4: case 5: case 6: case 16: case 17: case 18: case 32: case 33: case 34: case 35: case 46: case 50: return NVG_S3_TWIN_I32;
    default: return NVG_S3_TWIN_F32;
    }
}

VkResult nvg_shader_tess_plan(struct nvg_shader *s, const struct nvg_render_state *rs, const uint32_t vertex_formats[31],
                              const struct nvg_shader_fn *evaluation, const struct nvg_shader_fn *fragment, struct nvg_shader_stage *e, struct nvg_shader_stage *f,
                              struct nvg_s3_twin_spec *twin, struct nvg_s3_tess_spec *spec, uint8_t estate[NVG_S3_STATE_SIZE],
                              uint8_t fstate[NVG_S3_STATE_SIZE], char **error) {
    if (error) *error = NULL;
    memset(e, 0, sizeof *e); memset(f, 0, sizeof *f);
    VkResult res = VK_ERROR_INITIALIZATION_FAILED;
    const char **args = NULL;
    if (!rs->tess_control_points || rs->tess_control_points > 32 || rs->object_stage ||
        (rs->tess_domain != TESS_TRIANGLE && rs->tess_domain != TESS_QUAD)) {
        if (error) *error = dup_str("nvg_shader: not a tessellated render pipeline (control points, patch kind, or an object stage)");
        return res;
    }
    if (!s->has_glayout || !s->has_tess_layout) {
        if (error) *error = dup_str("nvg_shader: a tessellated pipeline needs the widened graphics layout and the tessellation evaluation layout");
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    int r = nvg_shader_stage_nvuc(s, fragment, AIR2NVVM_FRAGMENT, rs, NULL, NULL, f);
    if (r) { res = fail_with(error, f, r); goto fail; }
    struct nvg_fragment_reads reads;
    nvg_shader_fragment_reads(&f->info, &reads);
    /* the evaluation stage: the post-tessellation vertex function, with the tessellator's spacing and winding (pipeline state, not in the AIR) */
    static const char *const spacing[3] = { "NVTessSpacingEqual", "NVTessSpacingFractionalOdd", "NVTessSpacingFractionalEven" };
    if (rs->tess_spacing > 2) { if (error) *error = dup_str("nvg_shader: tessellation spacing out of range"); goto fail; }
    char tess[96];
    snprintf(tess, sizeof tess, "%s,%s", spacing[rs->tess_spacing], rs->tess_ccw ? "NVVertexOrderCCW" : "NVVertexOrderCW");
    args = malloc(((size_t)evaluation->argc + 2) * sizeof *args);
    if (!args) { if (error) *error = dup_str("no memory"); res = VK_ERROR_OUT_OF_HOST_MEMORY; goto fail; }
    for (int i = 0; i < evaluation->argc; i++) args[i] = evaluation->argv[i];
    args[evaluation->argc] = "--tess"; args[evaluation->argc + 1] = tess;
    struct nvg_shader_fn ef = *evaluation;
    ef.argc = evaluation->argc + 2; ef.argv = args;
    r = nvg_shader_stage_nvuc(s, &ef, AIR2NVVM_VERTEX, rs, &reads, f->links, e);
    if (r) { res = fail_with(error, e, r); goto fail; }
    const struct air2nvvm_info *ei = &e->info;
    if (ei->patch_kind != (int)rs->tess_domain || ei->patch_control_points != rs->tess_control_points) {
        if (error) *error = fmt("nvg_shader: the post-tessellation vertex function is [[patch(%s, %u)]] but the pipeline tessellates %s patches of %u control points",
                                ei->patch_kind == 2 ? "quad" : ei->patch_kind == 1 ? "triangle" : "none", ei->patch_control_points,
                                rs->tess_domain == TESS_QUAD ? "quad" : "triangle", rs->tess_control_points);
        goto fail;
    }
    /* the interface the donation's vertex, control and evaluation twin stages are built from */
    memset(spec, 0, sizeof *spec);
    spec->domain = (uint8_t)rs->tess_domain; spec->control_points = (uint8_t)rs->tess_control_points;
    spec->per_patch = rs->tess_factor_step == TESS_FACTOR_PER_PATCH; spec->spacing = (uint8_t)rs->tess_spacing; spec->ccw = rs->tess_ccw != 0;
    spec->pow2 = rs->tess_pow2 != 0;
    for (unsigned i = 0; i < ei->n_patch; i++) {
        unsigned loc = ei->patch[i].location;
        if (loc >= 31 || !vertex_formats[loc]) {
            if (error) *error = fmt("nvg_shader: the post-tessellation vertex function reads control point attribute %u, which the vertex descriptor does not declare", loc);
            goto fail;
        }
        spec->attr[spec->n_attrs++] = (struct nvg_s3_tess_attr){ (uint8_t)loc, ei->patch[i].size, (uint8_t)vertex_class(vertex_formats[loc]),
                                                                 ei->patch[i].read };
    }
    if (!spec->n_attrs) {   /* the evaluation reads no control point: the pass-through stages still need one attribute to carry */
        if (error) *error = dup_str("nvg_shader: the post-tessellation vertex function reads no control point attribute (not measured)");
        goto fail;
    }
    nvg_shader_twin(&f->info, rs, twin);
    /* the evaluation and fragment state words, from their memory instructions as the vertex and fragment of nvg_shader_render_plan; what no export has shown is refused */
    struct nvg_s3_mem me, mf;
    int a = nvg_s3_nvuc_memory(e->nvuc, e->nvuc_len, &me), b = nvg_s3_nvuc_memory(f->nvuc, f->nvuc_len, &mf);
    nvg_s3_mem_generic_as_global(&me); nvg_s3_mem_generic_as_global(&mf);
    const char *why = a || b ? "an opcode no disassembled NVuc has shown (nvg_s3_opclass.h)"
                    /* evaluation stores and storage textures: pb50 tq_st, tq_ss, tq_sl, tq_rst (k1-results/m43t-20261220) */
                    : NULL;   /* a fragment that only reads storage textures: no word (pb41 ofsld, k1-results/m43-20261220) */
    if (why) {
        const struct nvg_s3_mem *bad = a ? &me : &mf;
        if (error) *error = a || b ? fmt("nvg_shader: tessellation S3 state: %s, 0x%03x stage=%s words=%08x,%08x,%08x,%08x", why, bad->unknown_op,
                                         a ? "evaluation" : "fragment", bad->unknown_words[0], bad->unknown_words[1], bad->unknown_words[2],
                                         bad->unknown_words[3])
                                      : fmt("nvg_shader: no S3 export has shown the tessellation state of %s", why);
        res = VK_ERROR_FEATURE_NOT_PRESENT;
        goto fail;
    }
    struct nvg_s3_tess t = { rs->tess_domain == TESS_QUAD ? NVG_S3_TESS_QUADS : NVG_S3_TESS_TRIANGLES, (int)rs->tess_spacing, rs->tess_ccw != 0, 0 };
    const int eglobal = me.global_load && me.global_store ? 2 : me.global_load || me.global_store;
    if (nvg_s3_state_tess_eval(estate, &t, eglobal)) { if (error) *error = dup_str("nvg_shader: tessellation state out of range"); goto fail; }
    nvg_s3_state_graphics_mem(fstate, 1, &mf);
    free(args);
    return VK_SUCCESS;
fail:
    free(args);
    nvg_shader_stage_free(f); nvg_shader_stage_free(e);
    return res;
}

VkResult nvg_shader_tess_pipeline(struct nvg_shader *s, struct nvg_s3_ctx *c, const VkGraphicsPipelineCreateInfo *ci,
                                  const struct nvg_s3_id *layout, const struct nvg_render_state *rs, const uint32_t vertex_formats[31],
                                  const struct nvg_shader_fn *evaluation, const struct nvg_shader_fn *fragment, VkPipeline *out,
                                  char **error) {
    struct nvg_shader_stage e, f;
    struct nvg_s3_twin_spec twin; struct nvg_s3_tess_spec spec;
    uint8_t es[NVG_S3_STATE_SIZE], fs[NVG_S3_STATE_SIZE];
    VkResult res = nvg_shader_tess_plan(s, rs, vertex_formats, evaluation, fragment, &e, &f, &twin, &spec, es, fs, error);
    if (res) return res;
    res = nvg_s3_tess_pipeline(c, ci, layout, &spec, e.nvuc, e.nvuc_len, f.nvuc, f.nvuc_len, &twin, es, fs, out);
    if (res && error) {
        struct nvg_s3_stats sst; nvg_s3_ctx_stats(c, &sst);
        *error = fmt("nvg_s3_tess_pipeline %d: %s", (int)res, sst.why ? sst.why : "?");
    }
    nvg_shader_stage_free(&e); nvg_shader_stage_free(&f);
    return res;
}
