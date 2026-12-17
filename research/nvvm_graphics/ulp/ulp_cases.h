/* ULP probe: input sets, double-precision references and the accuracy each Metal table demands.
 * Shared by the CPU harness (cpu_run.c, cloud) and the GPU runner (gpu_run.c, the Mac), so both measure the same
 * inputs. Plain C99 + libm; no GPU, no NVIDIA code.
 *
 * Bounds: Metal Shading Language Specification 4.1, section 8.4, tables 8.1 (float, precise), 8.2 (float, fast
 * math) and 8.3 (half). Denormal inputs/results may be flushed (8.1, 8.5): a result whose reference is below the
 * smallest normal is accepted as 0 and the subnormal range is not sampled.
 */
#ifndef ULP_CASES_H
#define ULP_CASES_H
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define ULP_N_F32 (1u << 20)   /* elements per float kernel */
#define ULP_N_F16 (1u << 16)   /* elements per half kernel (unary kernels enumerate every half in the domain) */

enum { DOM_LOG = 0, DOM_LIN = 1 };
typedef struct { const char *tag; double lo, hi; int kind; } ulp_dom;     /* kind: log-uniform magnitude or linear */
typedef struct { const char *fn; int arity; ulp_dom a[3]; ulp_dom b, c; } ulp_case; /* up to 3 subsets for operand a */

/* magnitude ranges stay inside the normal range of each type; signs come from lo < 0 */
static const ulp_case ULP_CASES[] = {
  {"sin", 1, {{"|x|<=pi", -M_PI, M_PI, DOM_LOG}, {"|x|<=2^16 lin", -65536, 65536, DOM_LIN}, {"|x|<=2^60", -1.15e18, 1.15e18, DOM_LOG}}},
  {"cos", 1, {{"|x|<=pi", -M_PI, M_PI, DOM_LOG}, {"|x|<=2^16 lin", -65536, 65536, DOM_LIN}, {"|x|<=2^60", -1.15e18, 1.15e18, DOM_LOG}}},
  {"tan", 1, {{"|x|<=pi/2", -M_PI_2, M_PI_2, DOM_LOG}, {"|x|<=2^16", -65536, 65536, DOM_LIN}}},
  {"exp", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"[-87,88]", -87, 88, DOM_LIN}}},
  {"exp2", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"[-125,127]", -125, 127, DOM_LIN}}},
  {"exp10", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"[-37,38]", -37, 38, DOM_LIN}}},
  {"log", 1, {{"[0.5,2]", 0.5, 2, DOM_LIN}, {"(0,max]", 1.2e-38, 3.3e38, DOM_LOG}}},
  {"log2", 1, {{"[0.5,2]", 0.5, 2, DOM_LIN}, {"(0,max]", 1.2e-38, 3.3e38, DOM_LOG}}},
  {"log10", 1, {{"[0.5,2]", 0.5, 2, DOM_LIN}, {"(0,max]", 1.2e-38, 3.3e38, DOM_LOG}}},
  {"pow", 2, {{"x in [2^-10,2^10]", 9.765625e-4, 1024, DOM_LOG}}, {"y in [-8,8]", -8, 8, DOM_LIN}},
  {"powr", 2, {{"x in [2^-10,2^10]", 9.765625e-4, 1024, DOM_LOG}}, {"y in [-8,8]", -8, 8, DOM_LIN}},
  {"sqrt", 1, {{"(0,max]", 1.2e-38, 3.3e38, DOM_LOG}}},
  {"rsqrt", 1, {{"(0,max]", 1.2e-38, 3.3e38, DOM_LOG}}},
  {"div", 2, {{"|a| in [2^-60,2^60]", -1.15e18, 1.15e18, DOM_LOG}, {"|a| full", -3.3e38, 3.3e38, DOM_LOG}}, {"|b| in [2^-60,2^60]", -1.15e18, 1.15e18, DOM_LOG}},
  {"recip", 1, {{"|x| in [2^-126,2^126]", -8.5e37, 8.5e37, DOM_LOG}}},
  {"fma", 3, {{"|a| in [2^-30,2^30]", -1.07e9, 1.07e9, DOM_LOG}}, {"b", -1.07e9, 1.07e9, DOM_LOG}, {"c", -1.07e9, 1.07e9, DOM_LOG}},
  {"asin", 1, {{"[-1,1]", -1, 1, DOM_LOG}}},
  {"acos", 1, {{"[-1,1]", -1, 1, DOM_LOG}}},
  {"atan", 1, {{"|x|<=2^60", -1.15e18, 1.15e18, DOM_LOG}}},
  {"atan2", 2, {{"|y| in [2^-30,2^30]", -1.07e9, 1.07e9, DOM_LOG}}, {"|x| in [2^-30,2^30]", -1.07e9, 1.07e9, DOM_LOG}},
  {"sinh", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=88", -88, 88, DOM_LIN}}},
  {"cosh", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=88", -88, 88, DOM_LIN}}},
  {"tanh", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=20", -20, 20, DOM_LIN}}},
  {"fract", 1, {{"|x|<=2^20", -1048576, 1048576, DOM_LOG}}},
  {"fmod", 2, {{"|a| in [2^-20,2^20]", -1048576, 1048576, DOM_LOG}}, {"|b| in [2^-10,2^10]", -1024, 1024, DOM_LOG}},
  {"sinpi", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=2^16 lin", -65536, 65536, DOM_LIN}, {"|x|<=2^30", -1.07e9, 1.07e9, DOM_LOG}}},
  {"cospi", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=2^16 lin", -65536, 65536, DOM_LIN}, {"|x|<=2^30", -1.07e9, 1.07e9, DOM_LOG}}},
  {"tanpi", 1, {{"|x|<=1/2", -0.5, 0.5, DOM_LOG}, {"|x|<=2^16 lin", -65536, 65536, DOM_LIN}}},
  {"asinh", 1, {{"|x|<=1", -1, 1, DOM_LOG}, {"|x|<=2^60", -1.15e18, 1.15e18, DOM_LOG}}},
  {"acosh", 1, {{"[1,2]", 1, 2, DOM_LIN}, {"[1,2^60]", 1, 1.15e18, DOM_LOG}}},
  {"atanh", 1, {{"|x|<1", -0.99999994, 0.99999994, DOM_LOG}, {"[0.5,1)", 0.5, 0.99999994, DOM_LIN}}},
};
#define ULP_NCASES (sizeof ULP_CASES / sizeof ULP_CASES[0])

static const ulp_case *ulp_case_of(const char *fn) {
  for (size_t i = 0; i < ULP_NCASES; i++) if (!strcmp(ULP_CASES[i].fn, fn)) return &ULP_CASES[i];
  return 0;
}

/* ---- deterministic sampling ---- */
static uint64_t ulp_rng(uint64_t *s) { *s ^= *s << 13; *s ^= *s >> 7; *s ^= *s << 17; return *s; }
static double ulp_unit(uint64_t *s) { return (ulp_rng(s) >> 11) * (1.0 / 9007199254740992.0); }

static float f_of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t u_of(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* half <-> float (exact; RNE on the way down) */
static float h2f(uint16_t h) {
  int s = h >> 15, e = (h >> 10) & 31, m = h & 1023;
  float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? (m ? NAN : INFINITY) : ldexpf((float)(m | 1024), e - 25);
  return s ? -v : v;
}
static uint16_t f2h(float f) {   /* only used for values already representable or for rounding references */
  uint16_t best = 0; float bd = INFINITY;
  /* binary search over the monotonic positive half encodings */
  float a = fabsf(f); int lo = 0, hi = 0x7c00;
  while (lo < hi) { int mid = (lo + hi) / 2; if (h2f((uint16_t)mid) < a) lo = mid + 1; else hi = mid; }
  for (int k = lo - 1; k <= lo; k++) if (k >= 0 && k <= 0x7c00) {
    float d = fabsf(h2f((uint16_t)k) - a);
    if (d < bd || (d == bd && !(k & 1))) { bd = d; best = (uint16_t)k; }
  }
  return (uint16_t)(best | (signbit(f) ? 0x8000 : 0));
}

/* one sample of a domain, as a float; is_half rounds to a half value (exactly representable) */
static float ulp_sample(const ulp_dom *d, uint64_t *s, int is_half) {
  double v;
  if (d->kind == DOM_LIN) v = d->lo + (d->hi - d->lo) * ulp_unit(s);
  else {
    double mhi = fmax(fabs(d->lo), fabs(d->hi));
    double mlo = (d->lo >= 0) ? d->lo : (is_half ? 6.103515625e-05 : 1.1754944e-38);
    if (d->lo < 0 && mhi > 1e-6 && mlo < 1e-30) mlo = is_half ? 6.103515625e-05 : 1.1754944e-38;
    uint32_t ulo = u_of((float)mlo), uhi = u_of((float)mhi);
    v = f_of(ulo + (uint32_t)(ulp_unit(s) * (double)(uhi - ulo)));
    if (d->lo < 0 && (ulp_rng(s) & 1)) v = -v;
  }
  float f = (float)v;
  if (is_half) f = h2f(f2h(f));
  return f;
}

/* Inputs of one kernel: n elements, operands a, b, c stored at d[0..n), d[n..2n), d[2n..3n).
 * subset[i] = which a-domain element i came from (reported separately). Half unary kernels enumerate every half in
 * the union of their domains, repeated to fill n. */
static void ulp_inputs(const ulp_case *c, int is_half, uint32_t n, float *d, uint8_t *subset) {
  uint64_t s = 0x9E3779B97F4A7C15ull ^ (uint64_t)(uintptr_t)strlen(c->fn) ^ ((uint64_t)c->fn[0] << 32) ^ ((uint64_t)c->fn[1] << 40);
  int na = 0; while (na < 3 && c->a[na].tag) na++;
  if (is_half && c->arity == 1) {
    uint32_t k = 0;
    for (int pass = 0; k < n; pass++) {
      uint32_t before = k;
      for (uint32_t h = 0; h < 0x10000 && k < n; h++) {
        float x = h2f((uint16_t)h);
        if (!isfinite(x) || (fabsf(x) < 6.103515625e-05f && x != 0)) continue;   /* no subnormal inputs */
        for (int j = 0; j < na; j++)
          if (x >= c->a[j].lo && x <= c->a[j].hi) { d[k] = x; subset[k] = (uint8_t)j; k++; break; }
      }
      if (k == before) break;
      (void)pass;
    }
    for (; k < n; k++) { d[k] = d[0]; subset[k] = subset[0]; }
  } else {
    for (uint32_t i = 0; i < n; i++) { int j = (int)(i % (uint32_t)na); subset[i] = (uint8_t)j; d[i] = ulp_sample(&c->a[j], &s, is_half); }
  }
  for (uint32_t i = 0; i < n; i++) {
    d[n + i] = c->arity >= 2 ? ulp_sample(&c->b, &s, is_half) : 0.0f;
    d[2 * n + i] = c->arity >= 3 ? ulp_sample(&c->c, &s, is_half) : 0.0f;
  }
}

/* ---- references in double (glibc's double functions are within 1 ulp of double: 2^-29 ulp of float) ---- */
/* sin(pi a), cos(pi a): a = n + r with n the nearest integer and r in [-1/2, 1/2] (both exact), so that pi*r keeps its
 * relative accuracy; cos near r = +-1/2 as sin(pi (1/2 - |r|)) (exact difference), where cos(pi*r) would lose it */
static double ulp_pi_split(double a, double *r) { double n = nearbyint(a); *r = a - n; return fmod(fabs(n), 2.0); }
static double ulp_sinpi(double a) {
  double r, odd = ulp_pi_split(a, &r), v = sin(M_PI * r);
  if (v == 0) return a < 0 ? -0.0 : 0.0;
  return odd ? -v : v;
}
static double ulp_cospi(double a) {
  double r, odd = ulp_pi_split(a, &r), ar = fabs(r);
  double v = ar <= 0.25 ? cos(M_PI * ar) : sin(M_PI * (0.5 - ar));
  return odd ? -v : v;
}
static double ulp_ref(const char *fn, double a, double b, double c) {
  if (!strcmp(fn, "sin")) return sin(a);
  if (!strcmp(fn, "cos")) return cos(a);
  if (!strcmp(fn, "tan")) return tan(a);
  if (!strcmp(fn, "exp")) return exp(a);
  if (!strcmp(fn, "exp2")) return exp2(a);
  if (!strcmp(fn, "exp10")) return pow(10.0, a);
  if (!strcmp(fn, "log")) return log(a);
  if (!strcmp(fn, "log2")) return log2(a);
  if (!strcmp(fn, "log10")) return log10(a);
  if (!strcmp(fn, "pow") || !strcmp(fn, "powr")) return pow(a, b);
  if (!strcmp(fn, "sqrt")) return sqrt(a);
  if (!strcmp(fn, "rsqrt")) return 1.0 / sqrt(a);
  if (!strcmp(fn, "div")) return a / b;
  if (!strcmp(fn, "recip")) return 1.0 / a;
  if (!strcmp(fn, "fma")) return fma(a, b, c);   /* a*b exact in double; one rounding of the sum */
  if (!strcmp(fn, "asin")) return asin(a);
  if (!strcmp(fn, "acos")) return acos(a);
  if (!strcmp(fn, "atan")) return atan(a);
  if (!strcmp(fn, "atan2")) return atan2(a, b);
  if (!strcmp(fn, "sinh")) return sinh(a);
  if (!strcmp(fn, "cosh")) return cosh(a);
  if (!strcmp(fn, "tanh")) return tanh(a);
  if (!strcmp(fn, "fract")) return fmin(a - floor(a), 0x1.fffffep-1);   /* Metal: clamped below 1 (6.5) */
  if (!strcmp(fn, "fmod")) return fmod(a, b);
  if (!strcmp(fn, "sinpi")) return ulp_sinpi(a);
  if (!strcmp(fn, "cospi")) return ulp_cospi(a);
  if (!strcmp(fn, "tanpi")) return ulp_sinpi(a) / ulp_cospi(a);
  if (!strcmp(fn, "asinh")) return asinh(a);
  if (!strcmp(fn, "acosh")) return acosh(a);
  if (!strcmp(fn, "atanh")) return atanh(a);
  return NAN;
}

/* ulp of a reference value in the target type (8.4: spacing of the floats around it), normal range */
static double ulp_size(double r, int is_half) {
  int e; double m = frexp(fabs(r), &e); (void)m;           /* |r| = m * 2^e, m in [0.5,1) */
  int p = is_half ? 11 : 24, emin = is_half ? -13 : -125;  /* smallest normal 2^(emin-1) */
  if (e < emin) e = emin;
  return ldexp(1.0, e - p);
}

/* Accuracy demanded for one element. kind: 0 ulp bound, 1 absolute bound, 2 correctly rounded (<= 0.5 ulp),
 * 3 no bound (the table gives a formula or "undefined": measured and reported, never judged). */
typedef struct { int kind; double lim; } ulp_bound;
static ulp_bound ulp_bound_of(const char *fn, int is_half, int fast, double a) {
  ulp_bound cr = {2, 0.5}, none = {3, 0};
#define U(x) ((ulp_bound){0, (x)})
#define A(x) ((ulp_bound){1, (x)})
  if (is_half) {   /* table 8.3 */
    if (!strcmp(fn, "div") || !strcmp(fn, "recip") || !strcmp(fn, "fma") || !strcmp(fn, "sqrt") || !strcmp(fn, "rsqrt") ||
        !strcmp(fn, "fract")) return cr;
    if (!strcmp(fn, "fmod")) return U(0);
    if (!strcmp(fn, "pow") || !strcmp(fn, "powr")) return none;   /* not in table 8.3 */
    return U(1);
  }
  if (!fast) {     /* table 8.1 */
    if (!strcmp(fn, "div") || !strcmp(fn, "recip") || !strcmp(fn, "fma") || !strcmp(fn, "sqrt") || !strcmp(fn, "rsqrt") ||
        !strcmp(fn, "fract")) return cr;
    if (!strcmp(fn, "fmod")) return U(0);
    if (!strcmp(fn, "pow") || !strcmp(fn, "powr")) return U(16);
    if (!strcmp(fn, "tan") || !strcmp(fn, "tanpi")) return U(6);
    if (!strcmp(fn, "atan") || !strcmp(fn, "tanh") || !strcmp(fn, "atanh")) return U(5);
    if (!strcmp(fn, "atan2")) return U(6);
    return U(4);
  }
  /* table 8.2 (fast math) */
  if (!strcmp(fn, "fma") || !strcmp(fn, "fract")) return cr;
  if (!strcmp(fn, "recip")) return U(1);
  if (!strcmp(fn, "div")) return U(2.5);
  if (!strcmp(fn, "rsqrt")) return U(2);
  if (!strcmp(fn, "asin") || !strcmp(fn, "acos") || !strcmp(fn, "atan")) return U(5);
  if (!strcmp(fn, "sin") || !strcmp(fn, "cos")) return fabs(a) <= M_PI ? A(ldexp(1, -13)) : none;
  if (!strcmp(fn, "sinpi") || !strcmp(fn, "cospi")) return fabs(a) <= 1 ? A(ldexp(1, -13)) : none;
  if (!strcmp(fn, "exp") || !strcmp(fn, "exp2")) return U(3 + floor(fabs(2 * a)));
  if (!strcmp(fn, "log")) return (a >= 0.5 && a <= 2) ? A(ldexp(1, -21)) : U(3);
  if (!strcmp(fn, "log2")) return (a >= 0.5 && a <= 2) ? A(ldexp(1, -22)) : U(2);
  return none;     /* fmod undefined; the rest "implemented as" a formula */
#undef U
#undef A
}
#endif
