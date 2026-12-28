/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of nvg_s3_tess (native/tests/test_s3_blob.sh): the vertex, control and evaluation-twin stages build, refuse bad specs, and (when
 * spirv-val is on PATH) validate as Vulkan 1.2 SPIR-V; the files are written for the render test of metal/core (test_tess.c). */
#include "nvg_s3_tess.h"
#include <stdio.h>
#include <stdlib.h>
typedef size_t (*gen_fn)(const struct nvg_s3_tess_spec *, uint32_t *, size_t);
static int write_spv(const char *dir, const char *name, const uint32_t *w, size_t n) {
    char path[512]; snprintf(path, sizeof path, "%s/%s.spv", dir, name);
    FILE *f = fopen(path, "wb"); if (!f || fwrite(w, 4, n, f) != n || fclose(f)) { printf("FAIL write %s\n", path); return 1; }
    printf("%s %zu words\n", name, n);
    return 0;
}
static int stage(const char *name, gen_fn g, const struct nvg_s3_tess_spec *s, int want_ok, const char *dir) {
    static uint32_t w[65536]; size_t n = g(s, w, 65536);
    if (!want_ok) { if (n) { printf("FAIL %s: accepted\n", name); return 1; } return 0; }
    if (!n || n > 65536 || w[0] != 0x07230203u) { printf("FAIL %s: %zu words\n", name, n); return 1; }
    if (g(s, w, 4) != n) { printf("FAIL %s: size query\n", name); return 1; }
    g(s, w, 65536);
    return write_spv(dir, name, w, n);
}
static size_t twin_f(const struct nvg_s3_tess_spec *s, uint32_t *o, size_t c) {
    struct nvg_s3_twin_spec f = { 0 }; f.n_inputs = 2; f.out_type = NVG_S3_TWIN_F32; f.out_size = 4;
    f.in[0] = (struct nvg_s3_twin_input){ 0, 4, 15, NVG_S3_TWIN_F32, NVG_S3_TWIN_SMOOTH, 0 };
    f.in[1] = (struct nvg_s3_twin_input){ 3, 2, 3, NVG_S3_TWIN_I32, NVG_S3_TWIN_FLAT, 0 };
    return nvg_s3_tess_twin_spirv(s, &f, o, c);
}
static size_t twin_none(const struct nvg_s3_tess_spec *s, uint32_t *o, size_t c) {
    struct nvg_s3_twin_spec f = { 0 }; f.out_type = NVG_S3_TWIN_F32; f.out_size = 4;
    return nvg_s3_tess_twin_spirv(s, &f, o, c);
}
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    int bad = 0;
    struct nvg_s3_tess_spec q = { 0 };
    q.n_attrs = 1; q.attr[0] = (struct nvg_s3_tess_attr){ 0, 4, NVG_S3_TWIN_F32, 15 };
    q.domain = 2; q.control_points = 4; q.per_patch = 1;
    bad |= stage("tq_vs", nvg_s3_tess_vs_spirv, &q, 1, dir);
    bad |= stage("tq_tcs", nvg_s3_tess_tcs_spirv, &q, 1, dir);
    bad |= stage("tq_twin", twin_f, &q, 1, dir);
    struct nvg_s3_tess_spec q2 = q; q2.pow2 = 1;   /* Metal's pow2 partitioning: the factors rounded up in the control stage */
    bad |= stage("tq_tcs_pow2", nvg_s3_tess_tcs_spirv, &q2, 1, dir);
    struct nvg_s3_tess_spec t = q;   /* triangles, constant factor, three attributes of three types, fractional odd, ccw, point */
    t.n_attrs = 3; t.domain = 1; t.control_points = 3; t.per_patch = 0; t.spacing = 1; t.ccw = 1; t.point_mode = 1;
    t.attr[1] = (struct nvg_s3_tess_attr){ 2, 2, NVG_S3_TWIN_I32, 1 };
    t.attr[2] = (struct nvg_s3_tess_attr){ 7, 3, NVG_S3_TWIN_U32, 6 };
    bad |= stage("tt_vs", nvg_s3_tess_vs_spirv, &t, 1, dir);
    bad |= stage("tt_tcs", nvg_s3_tess_tcs_spirv, &t, 1, dir);
    bad |= stage("tt_twin", twin_f, &t, 1, dir);
    struct nvg_s3_tess_spec e = t; e.spacing = 2; e.control_points = 32; e.n_attrs = 1;
    bad |= stage("te_twin_none", twin_none, &e, 1, dir);
    struct nvg_s3_tess_spec b = q; b.n_attrs = 0; bad |= stage("no-attrs", nvg_s3_tess_vs_spirv, &b, 0, dir);
    b = q; b.domain = 0; bad |= stage("domain-0", nvg_s3_tess_tcs_spirv, &b, 0, dir);
    b = q; b.control_points = 33; bad |= stage("cp-33", twin_f, &b, 0, dir);
    b = q; b.attr[0].location = 32; bad |= stage("loc-32", nvg_s3_tess_vs_spirv, &b, 0, dir);
    b = t; b.attr[1].location = 0; bad |= stage("same-loc", nvg_s3_tess_vs_spirv, &b, 0, dir);
    b = q; b.attr[0].read = 16; bad |= stage("read-past-size", twin_f, &b, 0, dir);
    printf("TESS %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
