/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of nvg_s3_twin (native/tests/test_s3_blob.sh): the twins of pb24 build, refuse bad specs, and (when spirv-val is
 * on PATH, which CI does not require) validate as Vulkan 1.0 SPIR-V. */
#include "nvg_s3_twin.h"
#include <stdio.h>
#include <stdlib.h>
static int check(const char *name, const struct nvg_s3_twin_spec *s, int want_ok, const char *dir) {
    uint32_t w[2048]; size_t n = nvg_s3_twin_spirv(s, w, 2048);
    if (!want_ok) { if (n) { printf("FAIL %s: accepted\n", name); return 1; } return 0; }
    if (!n || n > 2048 || w[0] != 0x07230203u) { printf("FAIL %s: %zu words\n", name, n); return 1; }
    if (nvg_s3_twin_spirv(s, w, 4) != n) { printf("FAIL %s: size query\n", name); return 1; }
    nvg_s3_twin_spirv(s, w, 2048);
    char path[512]; snprintf(path, sizeof path, "%s/%s.spv", dir, name);
    FILE *f = fopen(path, "wb"); if (!f || fwrite(w, 4, n, f) != n || fclose(f)) { printf("FAIL write %s\n", path); return 1; }
    printf("%s %zu words\n", name, n);
    return 0;
}
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    int bad = 0;
    struct nvg_s3_twin_spec g = { 0 }; g.frag_coord = 3; g.out_type = NVG_S3_TWIN_U32; g.out_size = 1;
    bad |= check("twg", &g, 1, dir);
    struct nvg_s3_twin_spec g3 = g; g3.n_inputs = 2;
    g3.in[0] = (struct nvg_s3_twin_input){ 0, 2, 1, NVG_S3_TWIN_F32, NVG_S3_TWIN_SMOOTH, 0 };
    g3.in[1] = (struct nvg_s3_twin_input){ 1, 1, 1, NVG_S3_TWIN_U32, NVG_S3_TWIN_FLAT, 0 };
    bad |= check("tw3", &g3, 1, dir);
    struct nvg_s3_twin_spec all = g3; all.n_inputs = 3; all.in[0].read = 3; all.in[0].aux = NVG_S3_TWIN_SAMPLE;
    all.in[2] = (struct nvg_s3_twin_input){ 5, 4, 10, NVG_S3_TWIN_I32, NVG_S3_TWIN_FLAT, 0 };
    all.frag_coord = 15; all.point_coord = 3; all.builtins = 31; all.out_type = NVG_S3_TWIN_F32; all.out_size = 4;
    bad |= check("twall", &all, 1, dir);
    struct nvg_s3_twin_spec mrt = g3; mrt.n_extra = 3;   /* attachments 1 (float4), 2 (none), 3 (uint2) */
    mrt.extra_type[0] = NVG_S3_TWIN_F32; mrt.extra_size[0] = 4; mrt.extra_type[2] = NVG_S3_TWIN_U32; mrt.extra_size[2] = 2;
    bad |= check("twmrt", &mrt, 1, dir);
    struct nvg_s3_twin_spec ds = g3; ds.out_type = NVG_S3_TWIN_F32; ds.out_size = 4;   /* dual source, depth, sample mask */
    ds.builtins = NVG_S3_TWIN_DUAL_SOURCE | NVG_S3_TWIN_WRITES_DEPTH | NVG_S3_TWIN_WRITES_SAMPLE_MASK | NVG_S3_TWIN_DISCARDS;
    bad |= check("twds", &ds, 1, dir);
    struct nvg_s3_twin_spec by = g3; by.builtins = NVG_S3_TWIN_BARY | NVG_S3_TWIN_BARY_NOPERSP;   /* [[barycentric_coord]] (S7) */
    bad |= check("twbary", &by, 1, dir);
    struct nvg_s3_twin_spec b = g3; b = mrt; b.n_extra = 8; bad |= check("extra-8", &b, 0, dir);
    b = g3; b.in[1].interp = NVG_S3_TWIN_SMOOTH; bad |= check("int-not-flat", &b, 0, dir);
    b = g3; b.in[1].location = 0; bad |= check("same-location", &b, 0, dir);
    b = g3; b.in[0].read = 4; bad |= check("read-past-size", &b, 0, dir);
    b = g3; b.in[0].read = 0; bad |= check("read-nothing", &b, 0, dir);
    printf("TWIN %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
