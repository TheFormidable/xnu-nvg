/* SPDX-License-Identifier: GPL-3.0-only
 * libair2nvvm's own test (tools/check_air2nvvm_lib.sh): the AIR file read into memory, translated twice in this one
 * process through air2nvvm_translate (two LLVM contexts, the second must give the same bytes), and the outputs written
 * as the command writes them (prefix.bc, prefix.glvc, prefix.json with its newline) for a byte comparison with it.
 * A refusal prints the library's message and exits 3, as the command exits 2 with its own.
 * usage: test_lib <air> <prefix> [air2nvvm options...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "air2nvvm_api.h"

static int put(const char *prefix, const char *ext, const void *p, size_t n, int nl) {
    char path[1024]; snprintf(path, sizeof path, "%s%s", prefix, ext);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(p, 1, n, f) != n || (nl && fputc('\n', f) == EOF) || fclose(f)) { fprintf(stderr, "write %s\n", path); return 1; }
    return 0;
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: test_lib <air> <prefix> [options]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "read %s\n", argv[1]); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *air = malloc((size_t)n);
    if (!air || fread(air, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "read %s\n", argv[1]); return 2; }
    fclose(f);
    struct air2nvvm_out o[2];
    for (int k = 0; k < 2; k++) {
        int r = air2nvvm_translate(air, (size_t)n, argc - 3, (const char *const *)argv + 3, &o[k]);
        if (r == AIR2NVVM_REFUSED) { fprintf(stderr, "air2nvvm: %s\n", o[k].error); air2nvvm_out_free(&o[k]); free(air); return 3; }
        if (r) { fprintf(stderr, "air2nvvm_translate %d\n", r); return 2; }
    }
    if (o[0].bitcode_len != o[1].bitcode_len || memcmp(o[0].bitcode, o[1].bitcode, o[0].bitcode_len) ||
        o[0].glvc_len != o[1].glvc_len || (o[0].glvc_len && memcmp(o[0].glvc, o[1].glvc, o[0].glvc_len)) || strcmp(o[0].reflect, o[1].reflect)) {
        fprintf(stderr, "two calls differ\n"); return 4;
    }
    int bad = put(argv[2], ".bc", o[0].bitcode, o[0].bitcode_len, 0) || put(argv[2], ".json", o[0].reflect, strlen(o[0].reflect), 1) ||
              (o[0].glvc_len && put(argv[2], ".glvc", o[0].glvc, o[0].glvc_len, 0));
    /* the structured reflection, as tools/reflect_info.py derives it from the JSON */
    char path[1024]; snprintf(path, sizeof path, "%s.info", argv[2]);
    FILE *g = fopen(path, "w");
    const struct air2nvvm_info *in = &o[0].info;
    if (g) {
        static const char *const st[] = { "kernel", "vertex", "fragment", "mesh", "object" };
        fprintf(g, "%s %u,%u,%u %u", st[in->stage], in->local[0], in->local[1], in->local[2], in->shared_bytes);
        if (in->has_twin) {
            fprintf(g, " twin %u %u %u", in->frag_coord, in->point_coord, in->builtins);
            for (unsigned i = 0; i < in->n_twin; i++)
                fprintf(g, " %u:%u:%u:%u:%u:%u", in->twin[i].location, in->twin[i].size, in->twin[i].read, in->twin[i].type, in->twin[i].interp, in->twin[i].aux);
        }
        if (in->patch_kind) {
            fprintf(g, " patch %d %u", in->patch_kind, in->patch_control_points);
            for (unsigned i = 0; i < in->n_patch; i++)
                fprintf(g, " %u:%u:%u", in->patch[i].location, in->patch[i].size, in->patch[i].read);
        }
        for (unsigned i = 0; i < 8; i++) if (in->fetch_mask >> i & 1) fprintf(g, " fetch %u:%u", i, in->fetch_slot[i]);
        fputc('\n', g); bad |= fclose(g) != 0;
    } else bad = 1;
    air2nvvm_out_free(&o[0]); air2nvvm_out_free(&o[1]); free(air);
    /* a refusal through the library: an input that is not AIR */
    struct air2nvvm_out e;
    if (air2nvvm_translate("not AIR", 7, 0, NULL, &e) != AIR2NVVM_REFUSED || !e.error || strncmp(e.error, "[stage]", 7)) { fprintf(stderr, "no refusal\n"); bad = 1; }
    air2nvvm_out_free(&e);
    return bad;
}
