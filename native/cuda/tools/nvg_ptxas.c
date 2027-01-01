/* ptxas for macOS: the command line a CUDA compiler driver (clang -x cuda) runs to turn PTX into a device object,
 * carried out by NVIDIA's own PTX compiler (libnvidia-ptxjitcompiler, behind libnvptxcompiler.dylib).
 *   ptxas [-m64] [-O<n>] [-g] [--gpu-name sm_NN | --gpu-name=sm_NN | -arch=sm_NN] [-c] [-o|--output-file OUT] IN.s
 * Options this file does not name are passed to the compiler as they are, a value that comes apart joined to its option.
 * What the compiler reports (-v, --warn-on-spills...) goes to standard error, as NVIDIA's ptxas does. */
#define _DEFAULT_SOURCE   /* setenv, where the test is built */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_ptx_host.h"
int nvPTXCompilerCreate(void **, size_t, const char *); int nvPTXCompilerDestroy(void **);
int nvPTXCompilerCompile(void *, int, const char *const *);
int nvPTXCompilerGetCompiledProgramSize(void *, size_t *); int nvPTXCompilerGetCompiledProgram(void *, void *);
int nvPTXCompilerGetErrorLogSize(void *, size_t *); int nvPTXCompilerGetErrorLog(void *, char *);
int nvPTXCompilerGetInfoLogSize(void *, size_t *); int nvPTXCompilerGetInfoLog(void *, char *);
int nvPTXCompilerGetVersion(unsigned *, unsigned *);
/* the options that take a value (ptxas --help of CUDA 12.9), each by its two names */
static const char *const valued[] = { "--gpu-name", "-arch", "--Ofast-compile", "-Ofc", "--allow-expensive-optimizations", "-allow-expensive-optimizations", "--device-function-maxrregcount",
    "-func-maxrregcount", "--device-stack-protector", "-device-stack-protector", "--entry", "-e", "--fmad", "-fmad", "--maxntid", "-maxntid", "--maxrregcount", "-maxrregcount", "--minnctapersm",
    "-minnctapersm", "--opt-level", "-O", "--position-independent-code", "-pic", "--register-usage-level", "-regUsageLevel", "--split-compile", "-split-compile", 0 };
static int takes_value(const char *a) { for (const char *const *v = valued; *v; v++) if (!strcmp(a, *v)) return 1; return 0; }
static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    char *b = NULL; size_t cap = 0, len = 0;
    for (;;) { if (len + 65536 + 1 > cap) { cap = cap ? cap * 2 : 1 << 20; char *nb = realloc(b, cap); if (!nb) { free(b); fclose(f); return NULL; } b = nb; }
        size_t r = fread(b + len, 1, 65536, f); len += r; if (r < 65536) break; }
    fclose(f); b[len] = 0; *n = len; return b;
}
static int level(const char *a) { return (a[1] == 'O' && a[2] != 'f') || !strncmp(a, "--opt-level", 11); }
int main(int argc, char **argv)
{
    setenv("NVG_OFFLINE_COMPILE", "1", 0);   /* compiling is CPU work: no card or xnu-nvg kernel needed (e.g. a CI Mac) */
    const char *in = NULL, *out = "a.out"; const char *opts[64]; int n = 0, nj = 0; static char joined[64][256];
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--version") || !strcmp(a, "-V")) { unsigned ma = 0, mi = 0; int e = nvPTXCompilerGetVersion(&ma, &mi);
            if (e) { fprintf(stderr, "ptxas: NVIDIA's PTX compiler is not available (%d)\n", e); return 1; }
            printf("ptxas: NVIDIA (R) Ptx optimizing assembler\nPTX compiler API %u.%u (libnvidia-ptxjitcompiler through xnu-nvg)\n", ma, mi); return 0; }
        if (!strcmp(a, "-m64") || !strcmp(a, "-m32") || !strncmp(a, "--machine=", 10)) continue;
        if ((!strcmp(a, "--machine") || !strcmp(a, "-m")) && i + 1 < argc) { i++; continue; }
        if ((!strcmp(a, "-o") || !strcmp(a, "--output-file")) && i + 1 < argc) { out = argv[++i]; continue; }
        if (!strncmp(a, "--output-file=", 14)) { out = a + 14; continue; }
        if (a[0] != '-') { in = a; continue; }
        if (n == 64 || nj == 64) { fprintf(stderr, "ptxas: too many options\n"); return 1; }
        if (takes_value(a) && i + 1 < argc) { snprintf(joined[nj], sizeof joined[nj], "%s=%s", !strcmp(a, "-arch") ? "--gpu-name" : a, argv[++i]); a = joined[nj++]; }
        else if (!strncmp(a, "-arch=", 6)) { snprintf(joined[nj], sizeof joined[nj], "--gpu-name=%s", a + 6); a = joined[nj++]; }
        if (level(a)) for (int j = 0; j < n; j++) if (level(opts[j])) { memmove(opts + j, opts + j + 1, (size_t)(--n - j) * sizeof *opts); break; }   /* clang says its own first: the last one is what was asked */
        opts[n++] = a;
    }
    if (!in) { fprintf(stderr, "ptxas: no input file\n"); return 1; }
    size_t len = 0; char *ptx = slurp(in, &len);
    if (!ptx) { fprintf(stderr, "ptxas: cannot read %s\n", in); return 1; }
    ptx_drop_host_tables(ptx, len);
    void *h = NULL; int e = nvPTXCompilerCreate(&h, len, ptx);
    if (e) { fprintf(stderr, "ptxas: nvPTXCompilerCreate = %d%s\n", e, e == 100 ? " (the xnu-nvg runtime is not available; see above)" : ""); return 1; }
    e = nvPTXCompilerCompile(h, n, opts);
    if (e) {
        size_t ls = 0; if (!nvPTXCompilerGetErrorLogSize(h, &ls) && ls) { char *log = calloc(1, ls + 1); if (log && !nvPTXCompilerGetErrorLog(h, log)) fprintf(stderr, "%s\n", log); free(log); }
        fprintf(stderr, "ptxas: compilation of %s failed (%d)\n", in, e); return 1;
    }
    size_t is = 0; if (!nvPTXCompilerGetInfoLogSize(h, &is) && is) { char *log = calloc(1, is + 1); if (log && !nvPTXCompilerGetInfoLog(h, log) && *log) fprintf(stderr, "%s%s", log, log[strlen(log) - 1] == '\n' ? "" : "\n"); free(log); }
    size_t bs = 0; void *bin = NULL;
    if (nvPTXCompilerGetCompiledProgramSize(h, &bs) || !bs || !(bin = malloc(bs)) || nvPTXCompilerGetCompiledProgram(h, bin)) { fprintf(stderr, "ptxas: no compiled program\n"); return 1; }
    FILE *f = fopen(out, "wb");
    if (!f || fwrite(bin, 1, bs, f) != bs || fclose(f)) { fprintf(stderr, "ptxas: cannot write %s\n", out); return 1; }
    (void)nvPTXCompilerDestroy(&h); free(bin); free(ptx);
    return 0;
}
