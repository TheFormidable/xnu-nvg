/* SPDX-License-Identifier: GPL-3.0-only
 * libair2nvvm on several threads at once (PA3, 19-dic: NVGMetal makes pipelines in parallel with NVG_COMPILE_PARALLEL=1).
 * Each case is translated once alone; then 8 threads translate the cases round-robin, every result compared byte for
 * byte with the lone one (bitcode, GLVC, reflection). Any difference or refusal fails.
 * usage: test_threads <templates> <dp-templates> <air> <entry> <local-size or -> [<air> <entry> <local-size> ...] */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "air2nvvm_api.h"

#define THREADS 8
#define ROUNDS 6
struct item { char *air; size_t len; int argc; const char *argv[12]; struct air2nvvm_out ref; };
static struct item items[16];
static int nitems;
static int failed;
static pthread_mutex_t fmu = PTHREAD_MUTEX_INITIALIZER;

static int same(const struct air2nvvm_out *a, const struct air2nvvm_out *b) {
    return a->bitcode_len == b->bitcode_len && !memcmp(a->bitcode, b->bitcode, a->bitcode_len) && a->glvc_len == b->glvc_len &&
           (!a->glvc_len || !memcmp(a->glvc, b->glvc, a->glvc_len)) && !strcmp(a->reflect, b->reflect);
}
static void *worker(void *arg) {
    const int id = (int)(size_t)arg;
    for (int r = 0; r < ROUNDS; r++)
        for (int k = 0; k < nitems; k++) {
            struct item *it = &items[(k + id) % nitems];
            struct air2nvvm_out o;
            int rc = air2nvvm_translate(it->air, it->len, it->argc, it->argv, &o);
            if (rc || !same(&o, &it->ref)) {
                pthread_mutex_lock(&fmu); failed++;
                fprintf(stderr, "FAIL thread %d %s: %s\n", id, it->argv[1], rc ? (o.error ? o.error : "error") : "differs");
                pthread_mutex_unlock(&fmu);
            }
            air2nvvm_out_free(&o);
        }
    return NULL;
}
int main(int argc, char **argv) {
    if (argc < 6 || (argc - 3) % 3) { fprintf(stderr, "usage: test_threads <tpl> <dp-tpl> <air> <entry> <local|-> ...\n"); return 2; }
    for (int a = 3; a + 2 < argc && nitems < 16; a += 3) {
        struct item *it = &items[nitems++];
        FILE *f = fopen(argv[a], "rb");
        if (!f) { fprintf(stderr, "read %s\n", argv[a]); return 2; }
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        it->air = malloc((size_t)n); it->len = (size_t)n;
        if (!it->air || fread(it->air, 1, it->len, f) != it->len) return 2;
        fclose(f);
        int c = 0;
        it->argv[c++] = "--entry"; it->argv[c++] = argv[a + 1];
        if (strcmp(argv[a + 2], "-")) { it->argv[c++] = "--local-size"; it->argv[c++] = argv[a + 2]; }
        it->argv[c++] = "--templates"; it->argv[c++] = argv[1];
        it->argv[c++] = "--dp-templates"; it->argv[c++] = argv[2];
        it->argv[c++] = "--opt"; it->argv[c++] = "2";
        it->argc = c;
        if (air2nvvm_translate(it->air, it->len, it->argc, it->argv, &it->ref)) {
            fprintf(stderr, "alone %s: %s\n", argv[a + 1], it->ref.error ? it->ref.error : "error"); return 3;
        }
    }
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, worker, (void *)(size_t)i);
    for (int i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
    if (failed) { printf("AIR2NVVM_THREADS FAIL: %d of %d\n", failed, THREADS * ROUNDS * nitems); return 1; }
    printf("AIR2NVVM_THREADS PASS: %d cases x %d threads x %d rounds, every result the same as alone\n", nitems, THREADS, ROUNDS);
    return 0;
}
