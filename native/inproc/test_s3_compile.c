/* SPDX-License-Identifier: GPL-3.0-only */
/* CPU test of nvg_s3_compile (Linux, the unmodified 620.70.06 libraries, no GPU): each GLVC given is compiled and its
 * NVuc written to <out dir>/<n>.nvuc, for comparison with the harness's (probe_stages3 STAGES=reload,compile), which
 * pb6 showed byte-identical to the Mac's. The second round compiles them all again in the same process and must
 * give the same bytes.
 * usage: test_s3_compile <lib dir> <out dir> <a.glvc> [b.glvc ...] */
#define _GNU_SOURCE
#include "nvg_s3_compile.h"
#include <dlfcn.h>
#include <stdio.h>
#include <sys/resource.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)l;
    return b;
}

static long peak_kb(void) { struct rusage u; getrusage(RUSAGE_SELF, &u); return u.ru_maxrss; }   /* KiB on Linux */

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: %s <lib dir> <out dir> <a.glvc>...\n", argv[0]); return 2; }
    char p[1024];
    snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.70.06", argv[1]);
    void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.70.06", argv[1]);
    void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (!gc || !gv) { fprintf(stderr, "%s\n", dlerror()); return 2; }
    struct nvg_s3_compiler *c = nvg_s3_compiler_create((nvg_s3_lookup_fn)dlsym(gv, "__nvvm_p9Q27wN5qg"),
                                                       (nvg_s3_getif_fn)dlsym(gc, "nvGetCompilerInterface"));
    if (!c) { fprintf(stderr, "compiler refused\n"); return 1; }
    int bad = 0, n = argc - 3;
    uint8_t **first = calloc((size_t)n, sizeof *first); size_t *flen = calloc((size_t)n, sizeof *flen);
    /* NVG_S3_ROUNDS=n (default 2): every GLVC n times, each compile equal to the first; the peak RSS after round 1 and
     * at the end shows whether compiles leak (each instance destroyed, request blocks freed) */
    int rounds = getenv("NVG_S3_ROUNDS") ? atoi(getenv("NVG_S3_ROUNDS")) : 2; if (rounds < 2) rounds = 2;
    long rss1 = 0;
    for (int round = 0; round < rounds; round++) {
        if (round == 2) rss1 = peak_kb();
        for (int i = 0; i < n; i++) {
            size_t len, ul;
            uint8_t *g = slurp(argv[3 + i], &len), *u;
            if (!g) { printf("FAIL %s: unreadable\n", argv[3 + i]); bad++; continue; }
            int rc = nvg_s3_compile(c, g, len, &u, &ul);
            free(g);
            if (rc) { printf("FAIL %s: rc %d\n", argv[3 + i], rc); bad++; continue; }
            if (!round) {
                snprintf(p, sizeof p, "%s/%d.nvuc", argv[2], i);
                FILE *f = fopen(p, "wb");
                if (f) { fwrite(u, 1, ul, f); fclose(f); }
                first[i] = u; flen[i] = ul;
            } else {
                if (ul != flen[i] || memcmp(u, first[i], ul)) { printf("FAIL %s: second compile differs\n", argv[3 + i]); bad++; }
                free(u);
            }
        }
    }
    long grow = rounds > 2 ? peak_kb() - rss1 : 0;
    if (rounds > 2) printf("peak RSS after 2 rounds %ld KiB, after %d rounds %ld KiB (+%ld)\n", rss1, rounds, rss1 + grow, grow);
    if (grow > 8192) { printf("FAIL peak RSS grew %ld KiB over %d rounds\n", grow, rounds - 2); bad++; }
    printf("%s %d GLVCs compiled %d times, %d failures\n", bad ? "S3_COMPILE_TEST FAIL" : "S3_COMPILE_TEST PASS", n, rounds, bad);
    return bad != 0;
}
