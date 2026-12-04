/* SPDX-License-Identifier: Apache-2.0 */
/* glvc_state_tool: a GLVC with its pipeline-state keys set by nvg_glvc_with_state, what NVGMetal does in process before
 * NVIDIA's compiler, as a command for the cloud (research/nvvm_graphics/pb/payload/blobs/make_tk.sh: the NVuc of a
 * probe's blob and the GLVC it compiles in its own process are then made from the same keys).
 *
 * usage: glvc_state_tool <in.glvc> <out.glvc> fragment|vertex|mesh|object [options]
 *   --rt <MTLPixelFormat>:<MTLColorWriteMask>   color attachment 0 (default 53:8, R32Uint red: the probe's P11 target)
 *   --frag-coord <mask>                          components of the position the fragment reads (x 1, y 2, z 4, w 8)
 *   --in <location>:<mask>                       a fragment input read (repeatable)
 *   --object-stage                               the pipeline has an object (task) stage
 * Prints the keys' text it wrote; exits 1 when the input is not a GLVC from the device templates, 2 when a rule met
 * is not measured (the keys are then the conservative ones, written anyway). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_glvc_state.h"

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = l > 0 ? malloc((size_t)l) : NULL;
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)l;
    return b;
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <in.glvc> <out.glvc> fragment|vertex|mesh|object [--rt fmt:mask] [--frag-coord m] "
                        "[--in loc:m]... [--object-stage]\n", argv[0]);
        return 1;
    }
    struct nvg_render_state rs;
    struct nvg_fragment_reads rd;
    memset(&rs, 0, sizeof rs);
    memset(&rd, 0, sizeof rd);
    rs.color_count = 1; rs.color[0].pixel_format = 53; rs.color[0].write_mask = NVG_MTL_WRITE_RED;
    rs.samples = 1; rs.rasterization = 1;
    for (int i = 4; i < argc; i++) {
        unsigned a, b;
        if (!strcmp(argv[i], "--rt") && i + 1 < argc && sscanf(argv[++i], "%u:%u", &a, &b) == 2) {
            rs.color[0].pixel_format = a; rs.color[0].write_mask = b;
        } else if (!strcmp(argv[i], "--frag-coord") && i + 1 < argc) {
            rd.frag_coord = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else if (!strcmp(argv[i], "--in") && i + 1 < argc && sscanf(argv[++i], "%u:%u", &a, &b) == 2 && rd.count < 32) {
            rd.in[rd.count].location = a; rd.in[rd.count].read = b; rd.count++;
        } else if (!strcmp(argv[i], "--object-stage")) {
            rs.object_stage = 1;
        } else {
            fprintf(stderr, "glvc_state_tool: bad option %s\n", argv[i]);
            return 1;
        }
    }
    struct nvg_glvc_state st;
    int stage;
    if (!strcmp(argv[3], "fragment")) { nvg_glvc_fragment_state(&rs, &st); stage = NVG_GLVC_FRAGMENT; }
    else if (!strcmp(argv[3], "vertex") || !strcmp(argv[3], "mesh")) {
        if (!strcmp(argv[3], "vertex") && rs.object_stage) { fprintf(stderr, "glvc_state_tool: a vertex stage has no object stage\n"); return 1; }
        nvg_glvc_pre_raster_state(&rs, &rd, &st); stage = NVG_GLVC_PRE_RASTER;
    } else if (!strcmp(argv[3], "object")) { nvg_glvc_object_state(&st); stage = NVG_GLVC_PRE_RASTER; }
    else { fprintf(stderr, "glvc_state_tool: stage %s\n", argv[3]); return 1; }
    size_t n = 0;
    uint8_t *g = slurp(argv[1], &n);
    if (!g) { fprintf(stderr, "glvc_state_tool: read %s\n", argv[1]); return 1; }
    size_t cap = n + 65536;
    uint8_t *out = malloc(cap);
    size_t on = out ? nvg_glvc_with_state(g, n, &st, stage, out, cap) : 0;
    if (!on || on > cap) { fprintf(stderr, "glvc_state_tool: %s is not a GLVC from the device templates\n", argv[1]); return 1; }
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(out, 1, on, f) != on || fclose(f)) { fprintf(stderr, "glvc_state_tool: write %s\n", argv[2]); return 1; }
    for (int k = 0; k < NVG_GLVC_NKEYS; k++) {
        char t[2048];
        if (nvg_glvc_state_block(&st, stage, k, t, sizeof t)) fputs(t, stdout);
    }
    free(g); free(out);
    if (st.unmeasured) { fprintf(stderr, "glvc_state_tool: unmeasured input, conservative keys\n"); return 2; }
    return 0;
}
