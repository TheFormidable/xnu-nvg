/* CPU side of the ULP probe: runs every kernel air2nvvm emitted (cpu_exec.py objects, linked into one shared
 * library) over ulp_cases.h's inputs with IEEE arithmetic and prints its error against the double reference: the
 * error of the formulas alone. Also evaluates outputs a GPU run wrote (gpu_run.c), with the same code.
 *
 *   cpu_run <kernels.so> <entry fn type mode ...>   (groups of 4, from manifest.json) -> one JSON line per subset
 *   cpu_run --eval <dir> <entry fn type mode ...>  outputs from <dir>/<entry>.out (float[n]) -> same lines
 *   cpu_run --inputs <dir> <entry fn type mode ...> writes <dir>/<entry>.in (float[3n]) for the GPU runner
 */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include "ulp_eval.h"

int64_t cpu_buf[31];
int32_t cpu_tid;

/* a JSON number, or a string for inf/nan */
static const char *jnum(char *b, double v) { if (isfinite(v)) snprintf(b, 32, "%.9g", v); else snprintf(b, 32, "\"%g\"", v); return b; }

static void report(const char *entry, const ulp_case *c, int is_half, int fast, uint32_t n, float *d, uint8_t *sub,
                   float *out, const char *src) {
  ulp_stat st[3];
  ulp_eval(c, is_half, fast, n, d, sub, out, st);
  for (int j = 0; j < 3 && c->a[j].tag; j++) {
    ulp_stat *s = &st[j];
    char b0[32], b1[32], b2[32], b3[32], b4[32], b5[32], f0[32], f1[32], f2[32], f3[32], f4[32];
    printf("{\"src\":\"%s\",\"entry\":\"%s\",\"fn\":\"%s\",\"type\":\"%s\",\"mode\":\"%s\",\"subset\":\"%s\",\"bound\":\"%s\","
           "\"n\":%llu,\"judged\":%llu,\"fails\":%llu,\"nonfinite\":%llu,\"max_ulp\":%s,\"max_abs\":%s,"
           "\"worst\":{\"a\":%s,\"b\":%s,\"out\":%s,\"ref\":%s},"
           "\"worst_fail\":{\"over\":%s,\"a\":%s,\"b\":%s,\"out\":%s,\"ref\":%s}}\n",
           src, entry, c->fn, is_half ? "f16" : "f32", fast ? "fast" : "precise", c->a[j].tag, ulp_bound_text(c->fn, is_half, fast),
           (unsigned long long)s->n, (unsigned long long)s->judged, (unsigned long long)s->fails, (unsigned long long)s->nonfinite,
           jnum(b0, s->max_ulp), jnum(b1, s->max_abs), jnum(b2, s->worst_a), jnum(b3, s->worst_b), jnum(b4, s->worst_out), jnum(b5, s->worst_ref),
           jnum(f0, s->fail_ratio), jnum(f1, s->fail_a), jnum(f2, s->fail_b), jnum(f3, s->fail_out), jnum(f4, s->fail_ref));
  }
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: see header\n"); return 2; }
  int mode = !strcmp(argv[1], "--eval") ? 1 : !strcmp(argv[1], "--inputs") ? 2 : 0;
  void *lib = mode ? 0 : dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
  if (!mode && !lib) { fprintf(stderr, "%s\n", dlerror()); return 2; }
  for (int k = mode ? 3 : 2; k + 3 < argc; k += 4) {
    const char *entry = argv[k], *fn = argv[k + 1], *ty = argv[k + 2], *md = argv[k + 3];
    const ulp_case *c = ulp_case_of(fn);
    if (!c) { fprintf(stderr, "no case for %s\n", fn); continue; }
    int is_half = !strcmp(ty, "f16"), fast = !strcmp(md, "fast");
    uint32_t n = is_half ? ULP_N_F16 : ULP_N_F32;
    float *d = malloc(sizeof(float) * 4 * n); uint8_t *sub = malloc(n);
    ulp_inputs(c, is_half, n, d, sub);
    char path[1024];
    if (mode == 2) {
      snprintf(path, sizeof path, "%s/%s.in", argv[2], entry);
      FILE *f = fopen(path, "wb"); fwrite(d, sizeof(float), 3 * (size_t)n, f); fclose(f);
    } else if (mode == 1) {
      snprintf(path, sizeof path, "%s/%s.out", argv[2], entry);
      FILE *f = fopen(path, "rb");
      if (!f || fread(d + 3 * (size_t)n, sizeof(float), n, f) != n) { fprintf(stderr, "no output %s\n", path); if (f) fclose(f); free(d); free(sub); continue; }
      fclose(f);
      report(entry, c, is_half, fast, n, d, sub, d + 3 * (size_t)n, "gpu");
    } else {
      void (*kfn)(void) = (void (*)(void))dlsym(lib, entry);
      if (!kfn) { fprintf(stderr, "no symbol %s\n", entry); free(d); free(sub); continue; }
      uint32_t q[4] = {n, 0, 0, 0};
      cpu_buf[0] = (int64_t)(intptr_t)d; cpu_buf[1] = (int64_t)(intptr_t)q;
      for (uint32_t i = 0; i < n; i++) { cpu_tid = (int32_t)i; kfn(); }
      report(entry, c, is_half, fast, n, d, sub, d + 3 * (size_t)n, "cpu");
    }
    free(d); free(sub);
    fflush(stdout);
  }
  return 0;
}
