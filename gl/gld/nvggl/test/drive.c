/* SPDX-License-Identifier: GPL-3.0-only
 * test_nvggl.sh: calls the forwarder library the way GLEngine calls a renderer bundle, and checks every result. */
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
struct big { uint64_t w[5]; };
static int fails;
#define CHECK(c, ...) do { if (c) printf("ok   " __VA_ARGS__); else { printf("FAIL " __VA_ARGS__); fails++; } printf("\n"); } while (0)
static void *L;
static void *sym(const char *n) { void *p = dlsym(L, n); if (!p) { printf("FAIL dlsym %s\n", n); exit(1); } return p; }
static void *worker(void *arg)
{
    int (*cc)(uint64_t *, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) = sym("gldCreateContext");
    uintptr_t k = (uintptr_t) arg;
    for (int i = 0; i < 2000; i++) {
        uint64_t out[2] = { 0, 0 };
        int r = cc(out, k, i, 3, 4, 5, 100, 100 + k + i);
        if (r != (int)(k + i) || out[0] != k + i + 3 + 4 + 5 + 100 + 100 + k + i)
            return (void *) 1;
    }
    return NULL;
}
int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    L = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!L) { printf("FAIL dlopen %s\n", dlerror()); return 1; }
    int (*cc)(uint64_t *, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) = sym("gldCreateContext");
    uint64_t out[2] = { 0, 0 };
    int r = cc(out, 1, 2, 3, 4, 5, 60, 600);
    CHECK(r == 540 && out[0] == 675 && out[1], "call-through, 8 integer arguments (2 on the stack): ret %d, out %llu", r,
          (unsigned long long) out[0]);
    void (*pd)(uint64_t, void (**)(void), unsigned) = sym("gldPopulateContextDispatch");
    void (**t)(void) = calloc(1024, sizeof *t);
    pd(0x1234, t, 975);
    CHECK(t[0] && t[974] && !t[975], "call-through writes a 975-word table");
    free(t);
    double (*gv)(double, int *, double, int *, double, int *, double, int *, double, double) = sym("gldGetVersion");
    int a = 0, b = 0, c = 0, d = 0;
    double v = gv(1, &a, 2, &b, 3, &c, 4, &d, 5, 6);
    CHECK(v == 1 + 4 + 9 + 16 + 25 + 36 && a == 1 && d == 4, "call-through, vector arguments in registers: %g", v);
    uint64_t (*fc)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) =
        sym("gldFlushContext");
    uint64_t want = 1 ^ (2 << 1) ^ (3 << 2) ^ (4 << 3) ^ (5 << 4) ^ (6 << 5) ^ (7 << 6) ^ (8 << 7) ^ (9ull << 8), got = 0;
    for (int i = 0; i < 20; i++)
        got = fc(1, 2, 3, 4, 5, 6, 7, 8, 9);
    CHECK(got == want, "tail jump, 9 integer arguments (3 on the stack), 20 calls");
    uint64_t (*fq)(struct big, uint64_t) = sym("gldFlushQueue");
    struct big g = { { 1, 2, 3, 4, 5 } };
    CHECK(fq(g, 6) == 1 + 6 + 15 + 28 + 55 + 78, "tail jump, struct by value on the stack");
    int (*to)(void) = sym("gldTestObject");
    CHECK(to() == 10000, "entry point missing in the renderer returns 10000");
    pthread_t th[4];
    for (uintptr_t i = 0; i < 4; i++)
        pthread_create(&th[i], NULL, worker, (void *) i);
    int bad = 0;
    for (int i = 0; i < 4; i++) {
        void *res;
        pthread_join(th[i], &res);
        bad += res != NULL;
    }
    CHECK(!bad, "4 threads x 2000 call-throughs");
    printf("%s: %d fallos\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
