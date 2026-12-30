// SPDX-License-Identifier: GPL-3.0-only
/* Stand-in CUDA driver for native/cuda/cuda_dylib_fault.c (native/tests/test_cuda_fault.sh links the two). It runs
 * the program's four kernels by name on the host's memory. What survives a process is a mark file (NVG_FAULT_MARK)
 * that the illegal write leaves. NVG_FAULT_FAKE:
 *   ok       a card that recovers: the fault is the faulting process's alone
 *   sticky   after the fault no process can create a context
 *   spreads  after the fault every process's kernels are refused, the ones already running too
 *   silent   the illegal write reports nothing
 *   badpage  one word of one page is left unwritten by the page kernel
 *   idle     the long kernel is already done when asked */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef unsigned long long dptr;
static const char *mode(void) { const char *m = getenv("NVG_FAULT_FAKE"); return m ? m : "ok"; }
static int is(const char *m) { return !strcmp(mode(), m); }
static int marked(void) { const char *p = getenv("NVG_FAULT_MARK"); return p && access(p, F_OK) == 0; }
static int faulted, spinning;

int cuInit(unsigned f) { return f ? 1 : 0; }
int cuDeviceGet(int *d, int o) { *d = 0; return o ? 1 : 0; }
int cuGetErrorName(int e, const char **n) { *n = e == 700 ? "CUDA_ERROR_ILLEGAL_ADDRESS" : "?"; return 0; }
int cuCtxCreate_v2(void **c, unsigned f, int d) { if (f || d) return 1; if (is("sticky") && marked()) return 999; *c = &faulted; return 0; }
int cuCtxDestroy_v2(void *c) { (void)c; faulted = 0; return 0; }
int cuModuleLoadData(void **m, const void *ptx) { if (!strstr(ptx, ".entry pages")) return 218; *m = &spinning; return 0; }
int cuModuleGetFunction(void **f, void *m, const char *name)
{
    static const char *const k[] = { "fill", "illegal", "spin", "pages" };
    (void)m;
    for (int i = 0; i < 4; i++) if (!strcmp(name, k[i])) { *f = (void *)k[i]; return 0; }
    return 500;
}
int cuMemAlloc_v2(dptr *d, size_t n) { void *p = calloc(1, n); *d = (uintptr_t)p; return p ? 0 : 2; }
int cuMemAllocManaged(dptr *d, size_t n, unsigned f) { return f == 1 ? cuMemAlloc_v2(d, n) : 1; }
int cuMemFree_v2(dptr d) { free((void *)(uintptr_t)d); return 0; }
int cuMemcpyDtoH_v2(void *h, dptr d, size_t n) { memcpy(h, (void *)(uintptr_t)d, n); return 0; }
int cuLaunchKernel(void *fn, unsigned gx, unsigned gy, unsigned gz, unsigned bx, unsigned by, unsigned bz, unsigned sh, void *st, void **par, void **extra)
{
    const char *k = fn;
    if (gy != 1 || gz != 1 || by != 1 || bz != 1 || sh || st || extra) return 1;
    if (faulted || (is("spreads") && marked())) return 700;
    if (!strcmp(k, "fill")) {
        uint32_t *d = (uint32_t *)(uintptr_t)*(dptr *)par[0]; const unsigned n = *(unsigned *)par[1], seed = *(unsigned *)par[2];
        for (unsigned i = 0; i < n && i < gx * bx; i++) d[i] = (i * 2654435761u) ^ seed;
    } else if (!strcmp(k, "illegal")) {
        const char *p = getenv("NVG_FAULT_MARK"); FILE *f = p ? fopen(p, "w") : NULL; if (f) fclose(f);
        if (!is("silent")) faulted = 1;
    } else if (!strcmp(k, "spin")) {
        spinning = 1;
    } else {
        uint32_t *w = (uint32_t *)(uintptr_t)*(dptr *)par[0], *sum = (uint32_t *)(uintptr_t)*(dptr *)par[1];
        for (unsigned b = 0; b < gx; b++) {
            for (unsigned i = 0; i < 1024; i++) if (!(is("badpage") && b == 1 && i == 5)) w[b * 1024u + i] = (w[b * 1024u + i] + b) ^ 0xA5A55A5Au;
            *sum += b + 1;
        }
    }
    return 0;
}
int cuCtxSynchronize(void)
{
    if (spinning) sleep(10);
    return faulted || (is("spreads") && marked()) ? 700 : 0;
}
int cuStreamQuery(void *st) { (void)st; return spinning && !is("idle") ? 600 : 0; }
