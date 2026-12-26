/* SPDX-License-Identifier: GPL-3.0-only
 * nvg_s3_blob.c from the command line (host tests, and blobs for a GPU window built by the same code NVGMetal runs):
 *   s3_blob_tool build <ucode.nvuc> <x,y,z> <out.bin> [<748-byte state> | tg=<threadgroup bytes>]   (no state: nvg_s3_state_compute)
 *   s3_blob_tool pack <ucode.nvuc> <x,y,z> <out.bin> [state=<file>] [w=<off>:<value> ...] [any]
 *       research (pb9): nvg_s3_state_compute or the state file, then each u32 word set as given, nothing else
 *       changed (tail words and hash included); any = NVG_S3_ANY_KIND
 *   s3_blob_tool inner <blob.bin> <out.raw>                                  (a raw-block blob's inner bytes)
 *   s3_blob_tool gfx <ucode.nvuc> <out.bin>                                  (vertex, mesh, task or fragment: nvg_s3_blob_build_graphics)
 *   s3_blob_tool key <64 hex identity> <out.key> [vertex|fragment|mesh|task|compute]   (default compute) */
#include "nvg_s3_blob.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(l > 0 ? (size_t)l : 1);
    if (!b || fread(b, 1, (size_t)l, f) != (size_t)l) { fclose(f); free(b); return NULL; }
    fclose(f); *n = (size_t)l; return b;
}
static int save(const char *p, const void *b, size_t n) {
    FILE *f = fopen(p, "wb"); if (!f) return 1;
    int bad = fwrite(b, 1, n, f) != n; return fclose(f) || bad;
}

int main(int argc, char **argv) {
    if (argc >= 5 && !strcmp(argv[1], "build")) {
        unsigned x, y, z, tg = 0;
        int has_tg = argc > 5 && sscanf(argv[5], "tg=%u", &tg) == 1;
        size_t n, sn = NVG_S3_STATE_SIZE; uint8_t *uc = load(argv[2], &n), *st = argc > 5 && !has_tg ? load(argv[5], &sn) : NULL;
        if (!uc || sscanf(argv[3], "%u,%u,%u", &x, &y, &z) != 3 || sn != NVG_S3_STATE_SIZE || (argc > 5 && !has_tg && !st)) return 2;
        size_t need = 0;
        int rc = nvg_s3_blob_build(uc, n, st, x, y, z, tg, NULL, &need);
        if (rc != NVG_S3_NO_SPACE) { fprintf(stderr, "s3 build: %d\n", rc); return 1; }
        uint8_t *out = malloc(need);
        if (!out || (rc = nvg_s3_blob_build(uc, n, st, x, y, z, tg, out, &need))) { fprintf(stderr, "s3 build: %d\n", rc); return 1; }
        return save(argv[4], out, need);
    }
    if (argc >= 5 && !strcmp(argv[1], "pack")) {
        size_t n; uint8_t *uc = load(argv[2], &n), st[NVG_S3_STATE_SIZE];
        unsigned x, y, z, flags = 0;
        if (!uc || sscanf(argv[3], "%u,%u,%u", &x, &y, &z) != 3) return 2;
        nvg_s3_state_compute(st, x, y, z);
        for (int i = 5; i < argc; i++) {
            unsigned off, val; size_t sn;
            if (!strncmp(argv[i], "state=", 6)) {
                uint8_t *f = load(argv[i] + 6, &sn);
                if (!f || sn != NVG_S3_STATE_SIZE) return 2;
                memcpy(st, f, sn); free(f);
            } else if (sscanf(argv[i], "w=%i:%i", (int *)&off, (int *)&val) == 2 && off + 4 <= NVG_S3_STATE_SIZE && !(off & 3)) {
                st[off] = (uint8_t)val; st[off + 1] = (uint8_t)(val >> 8); st[off + 2] = (uint8_t)(val >> 16); st[off + 3] = (uint8_t)(val >> 24);
            } else if (!strcmp(argv[i], "any")) flags |= NVG_S3_ANY_KIND;
            else return 2;
        }
        size_t need = 0;
        int rc = nvg_s3_blob_pack(uc, n, st, flags, NULL, &need);
        if (rc != NVG_S3_NO_SPACE) { fprintf(stderr, "s3 pack: %d\n", rc); return 1; }
        uint8_t *out = malloc(need);
        if (!out || (rc = nvg_s3_blob_pack(uc, n, st, flags, out, &need))) { fprintf(stderr, "s3 pack: %d\n", rc); return 1; }
        return save(argv[4], out, need);
    }
    if (argc == 4 && !strcmp(argv[1], "inner")) {
        size_t n, m; uint8_t *b = load(argv[2], &n), *s = malloc(1u << 24);
        const uint8_t *in = b && s ? nvg_s3_blob_inner(b, n, s, 1u << 24, &m) : NULL;
        if (!in) { fprintf(stderr, "s3 inner: not a raw-block blob\n"); return 1; }
        return save(argv[3], in, m);
    }
    if (argc == 4 && !strcmp(argv[1], "gfx")) {
        size_t n, need = 0; uint8_t *uc = load(argv[2], &n);
        if (!uc) return 2;
        int rc = nvg_s3_blob_build_graphics(uc, n, NULL, &need);
        if (rc != NVG_S3_NO_SPACE) { fprintf(stderr, "s3 gfx: %d\n", rc); return 1; }
        uint8_t *out = malloc(need);
        if (!out || (rc = nvg_s3_blob_build_graphics(uc, n, out, &need))) { fprintf(stderr, "s3 gfx: %d\n", rc); return 1; }
        return save(argv[3], out, need);
    }
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "key") && strlen(argv[2]) == 64) {
        uint8_t id[32], key[NVG_S3_KEY_SIZE];
        int stage = argc == 4 || !strcmp(argv[4], "compute") ? NVG_S3_STAGE_COMPUTE : !strcmp(argv[4], "vertex") ? NVG_S3_STAGE_VERTEX
                  : !strcmp(argv[4], "fragment") ? NVG_S3_STAGE_FRAGMENT : !strcmp(argv[4], "mesh") ? NVG_S3_STAGE_MESH
                  : !strcmp(argv[4], "task") ? NVG_S3_STAGE_TASK : -1;
        if (stage < 0) return 2;
        for (int i = 0; i < 32; i++) { unsigned v; if (sscanf(argv[2] + 2 * i, "%2x", &v) != 1) return 2; id[i] = (uint8_t)v; }
        nvg_s3_key(id, stage, key);
        return save(argv[3], key, sizeof key);
    }
    fprintf(stderr, "usage: s3_blob_tool build <nvuc> <x,y,z> <out> [state] | pack ... | gfx <nvuc> <out> | inner <blob> <out> | key <hex64> <out> [stage]\n");
    return 2;
}
