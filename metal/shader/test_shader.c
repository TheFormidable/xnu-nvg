/* SPDX-License-Identifier: GPL-3.0-only */
/* CPU test of nvg_shader (Linux, the unmodified 620.70.06 libraries, no GPU): NVGMetal's shader compiler run as a
 * render pipeline runs it, up to the NVuc (no Vulkan), its GLVC and NVuc written for metal/shader/check_shader.sh to
 * compare with the cloud's command chain (air2nvvm --glvc, glvc_state_tool, probe_stages3) and with the NVuc of the
 * blobs the GPU rounds drew with.
 *
 * usage: test_shader <lib dir> <templates> <dp templates> <out prefix> <mode> ...
 *   stage <air> <kernel|vertex|fragment|mesh|object> <entry> <x,y,z|-> <frag_coord> <object_stage> [<link>|- [air2nvvm options]]
 *       one function: <prefix>.glvc, .nvuc, .links (the render state: one R32Uint target, red written, as the probe's
 *       P11; frag_coord: the live reads of the fragment behind a vertex or mesh stage)
 *   pair <air> <fragment entry> <vertex|mesh> <entry> <x,y,z|->
 *       the render pipeline's order: the fragment (its links and live reads), then the other stage with them:
 *       <prefix>-f.* and <prefix>-v.*, and <prefix>.twin (the twin spec nvg_s3 gets)
 * NVG_SHADER_LR_RULES and NVG_SHADER_LR_LAYOUT (rules, lower.txt): a kernel's resolved record words from that layout;
 * NVG_SHADER_GLR_RULES, _VERTEX, _FRAGMENT: the same for vertex and fragment stages; NVG_SHADER_GLR_OBJECT: for object functions */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_shader.h"
#include "nvg_s3_blob.h"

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
static int put(const char *prefix, const char *ext, const void *p, size_t n) {
    char path[1024]; snprintf(path, sizeof path, "%s%s", prefix, ext);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(p, 1, n, f) != n || fclose(f)) { fprintf(stderr, "write %s\n", path); return 1; }
    return 0;
}
static int stage_of(const char *s) {
    static const char *const n[] = { "kernel", "vertex", "fragment", "mesh", "object" };
    for (int i = 0; i < 5; i++) if (!strcmp(s, n[i])) return i;
    return -1;
}
static void p11(struct nvg_render_state *rs, int object_stage) {
    memset(rs, 0, sizeof *rs);
    rs->color_count = 1; rs->color[0].pixel_format = 53; rs->color[0].write_mask = NVG_MTL_WRITE_RED;
    rs->samples = 1; rs->rasterization = 1; rs->object_stage = object_stage;
}
static int write_stage(const char *prefix, const struct nvg_shader_stage *st) {
    return put(prefix, ".glvc", st->glvc, st->glvc_len) || put(prefix, ".nvuc", st->nvuc, st->nvuc_len) ||
           put(prefix, ".links", st->links ? st->links : "", st->links ? strlen(st->links) : 0);
}
static void local_of(const char *s, uint32_t l[3]) {
    l[0] = l[1] = l[2] = 0;
    if (strcmp(s, "-")) sscanf(s, "%u,%u,%u", &l[0], &l[1], &l[2]);
}

int main(int argc, char **argv) {
    setenv("NVG_REFUSED_DIR", "0", 0);
    if (argc < 7) { fprintf(stderr, "usage: test_shader <lib dir> <templates> <dp templates> <prefix> stage|pair ...\n"); return 2; }
    char p[1024];
    snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.70.06", argv[1]);
    void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.70.06", argv[1]);
    void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (!gc || !gv) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 2; }
    struct nvg_s3_compiler *cc = nvg_s3_compiler_create((nvg_s3_lookup_fn)dlsym(gv, "__nvvm_p9Q27wN5qg"),
                                                        (nvg_s3_getif_fn)dlsym(gc, "nvGetCompilerInterface"));
    struct nvg_shader *s = cc ? nvg_shader_create(cc, argv[2], argv[3], 2) : NULL;
    if (!s) { fprintf(stderr, "compiler refused\n"); return 2; }
    /* NVG_SHADER_LR_RULES + NVG_SHADER_LR_LAYOUT: nvg_shader_set_compute_layout (kernels' resolved record words) */
    if (getenv("NVG_SHADER_LR_RULES") && nvg_shader_set_compute_layout(s, getenv("NVG_SHADER_LR_RULES"), getenv("NVG_SHADER_LR_LAYOUT"))) {
        fprintf(stderr, "nvg_shader_set_compute_layout %s %s\n", getenv("NVG_SHADER_LR_RULES"), getenv("NVG_SHADER_LR_LAYOUT") ? getenv("NVG_SHADER_LR_LAYOUT") : "-");
        return 2;
    }
    /* NVG_SHADER_GLR_RULES + _VERTEX + _FRAGMENT: nvg_shader_set_graphics_layout (vertex and fragment stages) */
    if (getenv("NVG_SHADER_GLR_RULES") && nvg_shader_set_graphics_layout(s, getenv("NVG_SHADER_GLR_RULES"), getenv("NVG_SHADER_GLR_VERTEX"),
                                                                         getenv("NVG_SHADER_GLR_FRAGMENT"))) {
        fprintf(stderr, "nvg_shader_set_graphics_layout failed\n");
        return 2;
    }
    /* NVG_SHADER_GLR_OBJECT: nvg_shader_set_object_layout (object functions, model 5267: graphics-layout/object.txt) */
    if (getenv("NVG_SHADER_GLR_OBJECT") && nvg_shader_set_object_layout(s, getenv("NVG_SHADER_GLR_OBJECT"))) {
        fprintf(stderr, "nvg_shader_set_object_layout failed\n");
        return 2;
    }
    const char *prefix = argv[4], *mode = argv[5];
    size_t an = 0; uint8_t *air = slurp(argv[6], &an);
    if (!air) { fprintf(stderr, "read %s\n", argv[6]); return 2; }
    int bad = 0;
    struct nvg_render_state rs;
    if (!strcmp(mode, "stage") && argc >= 12) {
        int stage = stage_of(argv[7]);
        struct nvg_shader_fn fn = { air, an, argv[8], { 0, 0, 0 }, argc > 13 ? argc - 13 : 0, (const char *const *)argv + 13 };
        local_of(argv[9], fn.local);
        struct nvg_fragment_reads rd; memset(&rd, 0, sizeof rd); rd.frag_coord = (uint32_t)atoi(argv[10]);
        p11(&rs, atoi(argv[11]));
        struct nvg_shader_stage st;
        int r = nvg_shader_stage_nvuc(s, &fn, stage, stage == AIR2NVVM_KERNEL ? NULL : &rs, &rd, argc > 12 && strcmp(argv[12], "-") ? argv[12] : NULL, &st);
        if (r) { fprintf(stderr, "nvg_shader_stage_nvuc %d: %s\n", r, st.error ? st.error : ""); bad = 1; }
        else bad = write_stage(prefix, &st);
        if (!r && stage == AIR2NVVM_KERNEL) {   /* what the kernel's S3 compute state follows (nvg_s3_state_compute_used) */
            struct nvg_s3_mem m; int mr = nvg_s3_nvuc_memory(st.nvuc, st.nvuc_len, &m);
            printf("use 0x%x bank0_16 %u table %u bank0 %u bank3 %u bank4 %u unmeasured %u memory %d global %d\n", st.use,
                   NVG_SHADER_USE_BANK0_16(st.use), st.use & NVG_SHADER_USE_TABLE ? 1 : 0, st.use & NVG_SHADER_USE_BANK0 ? 1 : 0,
                   st.use & NVG_SHADER_USE_BANK3 ? 1 : 0, st.use & NVG_SHADER_USE_BANK4 ? 1 : 0,
                   st.use & NVG_SHADER_USE_UNMEASURED ? 1 : 0, mr, m.global_load || m.global_store);
        }
        nvg_shader_stage_free(&st);
    } else if (!strcmp(mode, "pair") && argc >= 11) {
        /* nvg_shader_render_pipeline's order, without the pipeline */
        p11(&rs, 0);
        struct nvg_shader_fn ff = { air, an, argv[7], { 0, 0, 0 }, 0, NULL }, vf = { air, an, argv[9], { 0, 0, 0 }, 0, NULL };
        local_of(argv[10], vf.local);
        int mesh = !strcmp(argv[8], "mesh");
        struct nvg_shader_stage f, v;
        int r = nvg_shader_stage_nvuc(s, &ff, AIR2NVVM_FRAGMENT, &rs, NULL, NULL, &f);
        if (r) { fprintf(stderr, "fragment %d: %s\n", r, f.error ? f.error : ""); return 1; }
        struct nvg_fragment_reads rd; nvg_shader_fragment_reads(&f.info, &rd);
        r = nvg_shader_stage_nvuc(s, &vf, mesh ? AIR2NVVM_MESH : AIR2NVVM_VERTEX, &rs, &rd, f.links, &v);
        if (r) { fprintf(stderr, "%s %d: %s\n", argv[8], r, v.error ? v.error : ""); return 1; }
        char pf[1024], pv[1024]; snprintf(pf, sizeof pf, "%s-f", prefix); snprintf(pv, sizeof pv, "%s-v", prefix);
        bad = write_stage(pf, &f) || write_stage(pv, &v);
        struct nvg_s3_twin_spec tw; nvg_shader_twin(&f.info, &rs, &tw);
        char t[1024]; int n = snprintf(t, sizeof t, "%u,%u,%u", tw.frag_coord, tw.point_coord, tw.builtins);
        for (unsigned i = 0; i < tw.n_inputs; i++)
            n += snprintf(t + n, sizeof t - (size_t)n, "%s%u:%u:%u:%u:%u:%u", i ? "," : ";", tw.in[i].location, tw.in[i].size, tw.in[i].read,
                          tw.in[i].type, tw.in[i].interp, tw.in[i].aux);
        n += snprintf(t + n, sizeof t - (size_t)n, " out %u x%u\n", tw.out_type, tw.out_size);
        bad |= put(prefix, ".twin", t, (size_t)n);
        nvg_shader_stage_free(&f); nvg_shader_stage_free(&v);
    } else { fprintf(stderr, "test_shader: mode %s\n", mode); bad = 2; }
    free(air);
    nvg_shader_destroy(s); nvg_s3_compiler_destroy(cc);
    return bad;
}
