/* Error statistics of one kernel's outputs against the double reference (ulp_cases.h). Shared by cpu_run.c and
 * gpu_run.c / eval. */
#ifndef ULP_EVAL_H
#define ULP_EVAL_H
#include <stdio.h>
#include "ulp_cases.h"

typedef struct {
  uint64_t n, judged, fails, nonfinite;
  double max_ulp, max_abs;               /* over the subset */
  float worst_a, worst_b, worst_out; double worst_ref;
  double fail_ratio;                     /* the failure furthest over its bound: error / bound */
  float fail_a, fail_b, fail_out; double fail_ref;
} ulp_stat;

/* evaluate n outputs; st[j] per a-subset; returns total fails */
static uint64_t ulp_eval(const ulp_case *c, int is_half, int fast, uint32_t n, const float *d, const uint8_t *subset,
                         const float *out, ulp_stat st[3]) {
  memset(st, 0, 3 * sizeof *st);
  uint64_t fails = 0;
  double minnorm = is_half ? 6.103515625e-05 : 1.1754943508222875e-38, maxv = is_half ? 65504.0 : 3.4028234663852886e38;
  for (uint32_t i = 0; i < n; i++) {
    double a = d[i], b = d[n + i], cc = d[2 * n + i];
    double r = ulp_ref(c->fn, a, b, cc);
    if (is_half && !strcmp(c->fn, "fract")) r = fmin(r, 0x1.ffcp-1);   /* largest half below 1 */
    if (!isfinite(r) || fabs(r) > maxv) continue;                 /* out of the result range: not judged */
    if (!strcmp(c->fn, "div") && (fabs(b) < minnorm || fabs(b) > (is_half ? 16384.0 : 8.507059173023462e37))) continue;
    ulp_stat *s = &st[subset[i]];
    s->n++;
    double o = out[i];
    double ae, ue;
    if (fabs(r) < minnorm) {                                      /* flush to zero allowed (8.5) */
      if (o == 0 || fabs(o - r) <= ulp_size(r, is_half)) continue;
    }
    if (!isfinite(o)) { s->nonfinite++; ae = INFINITY; ue = INFINITY; }
    else { ae = fabs(o - r); ue = ae / ulp_size(r, is_half); }
    if (ue > s->max_ulp || (isnan(s->max_ulp))) { s->max_ulp = ue; s->worst_a = (float)a; s->worst_b = (float)b; s->worst_out = (float)o; s->worst_ref = r; }
    if (ae > s->max_abs) s->max_abs = ae;
    ulp_bound bd = ulp_bound_of(c->fn, is_half, fast, a);
    if (bd.kind == 3) continue;
    s->judged++;
    int bad = bd.kind == 1 ? !(ae <= bd.lim) : !(ue <= bd.lim + 1e-9);
    /* correctly rounded: the output must be the representable value nearest to r */
    if (bd.kind == 2) bad = !(ue <= 0.5 + 1e-6);
    if (bad) {
      double q = bd.kind == 1 ? ae / bd.lim : bd.kind == 2 ? ue / 0.5 : ue / bd.lim;
      if (!(q <= s->fail_ratio)) { s->fail_ratio = q; s->fail_a = (float)a; s->fail_b = (float)b; s->fail_out = (float)o; s->fail_ref = r; }
      s->fails++; fails++;
    }
  }
  return fails;
}

static const char *ulp_bound_text(const char *fn, int is_half, int fast) {
  static char buf[96];
  ulp_bound b = ulp_bound_of(fn, is_half, fast, 0.75);
  ulp_bound b2 = ulp_bound_of(fn, is_half, fast, 100.0);
  if (b.kind == 2) return "CR";
  if (b.kind == 3 && b2.kind == 3) return is_half ? "-" : "formula";
  if (fast && (!strcmp(fn, "sin") || !strcmp(fn, "cos"))) return "abs 2^-13 on [-pi,pi]";
  if (fast && (!strcmp(fn, "sinpi") || !strcmp(fn, "cospi"))) return "abs 2^-13 on [-1,1]";
  if (fast && (!strcmp(fn, "exp") || !strcmp(fn, "exp2"))) return "3+floor(|2x|) ulp";
  if (fast && !strcmp(fn, "log")) return "abs 2^-21 on [0.5,2], else 3 ulp";
  if (fast && !strcmp(fn, "log2")) return "abs 2^-22 on [0.5,2], else 2 ulp";
  snprintf(buf, sizeof buf, "%g ulp", b.lim);
  return buf;
}
#endif
