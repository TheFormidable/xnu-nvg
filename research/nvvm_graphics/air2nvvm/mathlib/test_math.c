/* CPU verification of metal_math.c (cloud). The MUFU approximations the library refines are stood in by the
 * correctly rounded value moved by MM_PERT ulp (-4..4), so the refinements are checked against approximations that
 * are wrong in both directions, not against exact ones. Correctly rounded functions are checked for exactness
 * (sqrt, div: against double, innocuous double rounding; rsqrt: exact integer test of the midpoints); the others
 * report the max error in ulp against glibc's double functions.
 *
 * usage: test_math <test> [args]   (see main; run_tests.sh runs the whole set)
 * This is a test of our formulas; it never stands in for the GPU, whose results come from the probe.
 */
#define MM_CPU 1
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal_math.c"

static int PERT;
static float pert(float v, int k) {
  if (!isfinite(v) || v == 0 || !k) return v;
  uint32_t u = bits(v);
  return fbits(u + (uint32_t)k);   /* same sign, k ulp further from (k > 0) or closer to (k < 0) zero */
}
float mm_rcp(float x) { return pert(1.0f / x, PERT); }
float mm_rsq(float x) { return pert((float)(1.0 / sqrt((double)x)), PERT); }
float mm_ex2(float x) { return pert(exp2f(x), PERT); }
float mm_lg2(float x) { return pert(log2f(x), PERT); }
float mm_half(float x) { return (float)(_Float16)x; }

static double ulp_of(double r) {
  int e; frexp(fabs(r), &e);
  if (e < -125) e = -125;
  return ldexp(1.0, e - 24);
}

/* exact: is y the float nearest to 1/sqrt(x)? (x, y normal positive) */
static int rsqrt_is_cr(float x, float y) {
  /* midpoints m = y +- half gaps; x * m^2 < 1 <=> m < 1/sqrt(x). Integers: x = X 2^a, m = M 2^b */
  uint32_t yb = bits(y);
  int ey = (int)((yb >> 23) & 0xff) - 150;               /* y = Y * 2^ey, Y 24-bit integer */
  uint64_t Y = (yb & 0x7fffffu) | 0x800000u;
  uint32_t xb = bits(x);
  int ex = (int)((xb >> 23) & 0xff) - 150;
  unsigned __int128 X = (xb & 0x7fffffu) | 0x800000u;
  /* upper midpoint: (2Y + 1) * 2^(ey-1); lower: (2Y - 1) * 2^(ey-1), or (4Y - 1) * 2^(ey-2) when Y = 2^23 */
  for (int side = 0; side < 2; side++) {
    unsigned __int128 M; int em;
    if (side == 0) { M = 2 * Y + 1; em = ey - 1; }
    else if (Y == 0x800000u) { M = 4 * Y - 1; em = ey - 2; }
    else { M = 2 * Y - 1; em = ey - 1; }
    /* compare X * M^2 * 2^(ex + 2em) with 1 */
    unsigned __int128 P = X * M * M;
    int sh = ex + 2 * em;                                 /* P * 2^sh vs 1 */
    int less;                                             /* P * 2^sh < 1 */
    if (sh >= 0) less = 0;
    else if (-sh >= 127) less = 1;
    else { unsigned __int128 one = (unsigned __int128)1 << (-sh); less = P < one; }
    if (side == 0 && less) return 0;                      /* the upper midpoint is still below the root: y too small */
    if (side == 1 && !less) return 0;                     /* the lower midpoint is above (or at) it: y too large */
  }
  return 1;
}

typedef float (*f1)(float);
typedef float (*f2)(float, float);

/* sweep float bit patterns [lo, hi] (positive) with stride, both signs if both; max ulp vs ref */
static void sweep1(const char *name, f1 f, double (*ref)(double), float lo, float hi, uint32_t stride, int both, int is_cr) {
  for (int k = -4; k <= 4; k += 2) {
    PERT = k;
    double mx = 0; float wx = 0; uint64_t n = 0, bad = 0;
    for (uint32_t u = bits(lo); u <= bits(hi) && u >= bits(lo); u += stride) {
      for (int s = 0; s <= both; s++) {
        float x = s ? -fbits(u) : fbits(u);
        double r = ref(x); float y = f(x);
        if (!isfinite(r) || fabs(r) > 3.4028234663852886e38) continue;
        n++;
        if (fabs(r) < 1.1754943508222875e-38 && (y == 0 || fabs(y - r) <= ulp_of(r))) continue;
        double e = fabs((double)y - r) / ulp_of(r);
        if (!(e <= mx)) { mx = e; wx = x; }
        if (is_cr ? !(e <= 0.5 + 1e-9) : 0) bad++;
      }
      if (u > 0xffffffffu - stride) break;
    }
    printf("%-8s pert %+d  [%g, %g] step %u: n=%llu max %.4f ulp at %.9g%s", name, k, lo, hi, stride,
           (unsigned long long)n, mx, wx, is_cr ? "" : "\n");
    if (is_cr) printf("  not CR: %llu\n", (unsigned long long)bad);
  }
  PERT = 0;
}

static float t_sqrt(float x) { return __mm_sqrt_p(x); }
static double r_sqrt(double x) { return (float)sqrt(x); }           /* CR float (innocuous double rounding) */
static float t_recip(float x) { return __mm_recip_p(x); }
static double r_recip(double x) { return (float)(1.0 / x); }

static void test_rsqrt(uint32_t stride, float lo, float hi) {
  for (int k = -4; k <= 4; k++) {
    PERT = k;
    uint64_t n = 0, bad = 0; float wx = 0;
    for (uint32_t u = bits(lo); u <= bits(hi); u += stride) {
      float x = fbits(u), y = __mm_rsqrt_p(x);
      n++;
      if (!rsqrt_is_cr(x, y)) { if (!bad) wx = x; bad++; }
    }
    printf("rsqrt    pert %+d  [%g, %g] step %u: n=%llu not CR: %llu%s%.9g\n", k, lo, hi, stride, (unsigned long long)n,
           (unsigned long long)bad, bad ? " first at " : "", bad ? wx : 0.0f);
  }
  PERT = 0;
}

static uint64_t rng = 0x243F6A8885A308D3ull;
static uint64_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }
/* random float with random exponent in [emin, emax] and random mantissa (or a pattern near powers of two) */
static float rfloat(int emin, int emax) {
  uint64_t r = rnd();
  int e = emin + (int)(r % (uint64_t)(emax - emin + 1));
  uint32_t m = (uint32_t)(r >> 20) & 0x7fffffu;
  switch ((r >> 60) & 7) { case 0: m = 0x7fffffu - (m & 15); break; case 1: m &= 15; break; default: break; }
  float f = fbits(((uint32_t)(e + 127) << 23) | m);
  return (r >> 59) & 1 ? -f : f;
}
static void test_div(uint64_t n) {
  for (int k = -4; k <= 4; k += 2)
  for (int fastr = 0; fastr < 2; fastr++) {   /* fastr: both operands in div_cr's direct range [2^-50, 2^50] */
    PERT = k;
    uint64_t bad = 0, cnt = 0; float wa = 0, wb = 0;
    for (uint64_t i = 0; i < n; i++) {
      float a = fastr ? rfloat(-50, 49) : rfloat(-126, 127), b = fastr ? rfloat(-50, 49) : rfloat(-126, 126);
      double q = (double)a / (double)b;
      if (fabs(q) < 0x1p-126 || fabs(q) > 3.4028234663852886e38) continue;
      cnt++;
      float y = __mm_div_p(a, b);
      if (y != (float)q) { if (!bad) { wa = a; wb = b; } bad++; }
    }
    printf("div      pert %+d  %s random %llu (normal quotient): not CR %llu%s%.9g / %.9g\n", k, fastr ? "[2^-50,2^50]" : "full", (unsigned long long)cnt,
           (unsigned long long)bad, bad ? " first " : "", wa, wb);
  }
  PERT = 0;
}
static void sweep2(const char *name, f2 f, double (*ref)(double, double), int ea0, int ea1, int eb0, int eb1, int pos_a,
                   uint64_t n, double bound) {
  for (int k = -2; k <= 2; k += 2) {
    PERT = k;
    double mx = 0; float wa = 0, wb = 0; uint64_t cnt = 0, bad = 0;
    for (uint64_t i = 0; i < n; i++) {
      float a = rfloat(ea0, ea1), b = rfloat(eb0, eb1);
      if (pos_a) a = fabsf(a);
      double r = ref(a, b);
      if (!isfinite(r) || fabs(r) > 3.4028234663852886e38 || fabs(r) < 0x1p-126) continue;
      cnt++;
      float y = f(a, b);
      double e = fabs((double)y - r) / ulp_of(r);
      if (!(e <= mx)) { mx = e; wa = a; wb = b; }
      if (!(e <= bound)) bad++;
    }
    printf("%-8s pert %+d  random %llu: max %.4f ulp at (%.9g, %.9g), over %.1f: %llu\n", name, k, (unsigned long long)cnt,
           mx, wa, wb, bound, (unsigned long long)bad);
  }
  PERT = 0;
}

#define W1(n) static float t_##n(float x) { return __mm_##n##_p(x); }
W1(sin) W1(cos) W1(tan) W1(exp) W1(exp2) W1(exp10) W1(log) W1(log2) W1(log10) W1(asin) W1(acos) W1(atan) W1(sinh) W1(cosh) W1(tanh)
W1(sinpi) W1(cospi) W1(tanpi) W1(asinh) W1(acosh) W1(atanh)
/* sin(pi x), cos(pi x) in double: x = n + r (both exact), cos near r = +-1/2 as sin(pi (1/2 - |r|)) */
static double pi_split(double a, double *r) { double n = nearbyint(a); *r = a - n; return fmod(fabs(n), 2.0); }
static double r_sinpi(double a) { double r, o = pi_split(a, &r), v = sin(M_PI * r); return v == 0 ? copysign(0.0, a) : o ? -v : v; }
static double r_cospi(double a) { double r, o = pi_split(a, &r), ar = fabs(r), v = ar <= 0.25 ? cos(M_PI * ar) : sin(M_PI * (0.5 - ar)); return o ? -v : v; }
static double r_tanpi(double a) { return r_sinpi(a) / r_cospi(a); }
static double r_exp10(double x) { return pow(10.0, x); }
static float t_pow(float a, float b) { return __mm_pow_p(a, b); }
static float t_atan2(float a, float b) { return __mm_atan2_p(a, b); }

/* half: every finite normal half x in the domain, result rounded to half compared with the CR half of the ref */
static float h(float x) { return (float)(_Float16)x; }
static void sweep_half(const char *name, f1 f, double (*ref)(double), float lo, float hi, int is_cr) {
  double mx = 0; float wx = 0; uint64_t n = 0, bad = 0;
  for (uint32_t u = 0; u < 0x10000; u++) {
    _Float16 hv; uint16_t s = (uint16_t)u; memcpy(&hv, &s, 2);
    float x = (float)hv;
    if (!isfinite(x) || x < lo || x > hi || (x != 0 && fabsf(x) < 0x1p-14f)) continue;
    double r = ref(x);
    if (!isfinite(r) || fabs(r) > 65504 || fabs(r) < 0x1p-14) continue;
    float y = h(f(x));
    int e2; frexp(fabs(r), &e2); double uh = ldexp(1.0, (e2 < -13 ? -13 : e2) - 11);
    double e = fabs((double)y - r) / uh;
    n++;
    if (!(e <= mx)) { mx = e; wx = x; }
    if (is_cr ? y != h((float)r) && fabs(y - r) > 0.5 * uh : e > 1.0) bad++;
  }
  printf("half %-6s exhaustive n=%llu max %.4f half-ulp at %.6g, %s: %llu\n", name, (unsigned long long)n, mx, wx,
         is_cr ? "not CR" : "over 1 ulp", (unsigned long long)bad);
}
static float t_rsqrt_h(float x) { return __mm_rsqrt_h(x); }
static double r_rsqrt(double x) { return 1.0 / sqrt(x); }

/* fmod: exact against glibc fmodf (subnormal operands excluded: FTZ) */
static void test_fmod(uint64_t n) {
  uint64_t bad = 0, cnt = 0;
  for (uint64_t i = 0; i < n; i++) {
    float a = rfloat(-126, 127), b = rfloat(-126, 127);
    if (i % 3 == 0) b = rfloat(-10, 10);
    if (i % 5 == 0) a = (float)(int64_t)(rnd() % 100000) * b + rfloat(-10, 0) * b;  /* near multiples of b */
    float want = fmodf(a, b), got = __mm_fmod_p(a, b);
    if (!isfinite(a) || fabsf(a) < 0x1p-126f || fabsf(want) < 0x1p-126f) continue;
    cnt++;
    if (memcmp(&want, &got, 4)) { if (bad < 5) printf("  fmod(%a,%a) = %a want %a\n", a, b, got, want); bad++; }
  }
  float sp[][2] = {{1.0f, 0.0f}, {INFINITY, 1.0f}, {1.0f, INFINITY}, {-0.0f, 1.0f}, {5.5f, -2.0f}, {-5.5f, 2.0f}, {0x1p127f, 0x1p-126f}, {3.4e38f, 1.1f}};
  for (unsigned k = 0; k < sizeof sp / sizeof sp[0]; k++) {
    float want = fmodf(sp[k][0], sp[k][1]), got = __mm_fmod_p(sp[k][0], sp[k][1]);
    if (!(memcmp(&want, &got, 4) == 0 || (isnan(want) && isnan(got)))) { printf("  fmod(%a,%a) = %a want %a\n", sp[k][0], sp[k][1], got, want); bad++; }
  }
  printf("fmod       random n=%llu not exact: %llu\n", (unsigned long long)cnt, (unsigned long long)bad);
}

/* sincos: bitwise the same as sin_p and cos_p (air2nvvm fuses pairs) */
static void test_sincos(uint32_t stride) {
  uint64_t n = 0, bad = 0;
  for (uint64_t u = 0; u < 0x7f800000u; u += stride) {
    for (int sg = 0; sg < 2; sg++) {
      float x = fbits((uint32_t)u | (sg ? 0x80000000u : 0));
      mm_float2 v = __mm_sincos_p(x);
      float s = __mm_sin_p(x), c = __mm_cos_p(x);
      n++;
      if (bits(v.x) != bits(s) || bits(v.y) != bits(c)) { if (bad < 5) printf("  sincos(%a) = %a %a want %a %a\n", x, v.x, v.y, s, c); bad++; }
    }
  }
  float sp[] = {INFINITY, -INFINITY, NAN, 0.0f, -0.0f};
  for (unsigned k = 0; k < 5; k++) { mm_float2 v = __mm_sincos_p(sp[k]); float s = __mm_sin_p(sp[k]), c = __mm_cos_p(sp[k]);
    if (bits(v.x) != bits(s) || bits(v.y) != bits(c)) { printf("  sincos(%a) differs\n", sp[k]); bad++; } }
  printf("sincos     stride %u n=%llu differ from sin/cos: %llu\n", stride, (unsigned long long)n, (unsigned long long)bad);
}

/* half fma: exact sum in units of 2^-48 (__int128), the correctly rounded half chosen among the neighbours */
static void test_fma_h(uint64_t n) {
  uint64_t bad = 0, cnt = 0;
  for (uint64_t i = 0; i < n; i++) {
    uint16_t ub[3]; _Float16 hv[3]; float f[3];
    for (int k = 0; k < 3; k++) {
      uint64_t r = rnd();
      ub[k] = (uint16_t)r;
      if ((r >> 20) % 4 == 0) ub[k] = (uint16_t)((ub[k] & 0x83ffu) | (uint16_t)((((r >> 24) % 6) + 13) << 10)); /* near 1 */
      if (((ub[k] >> 10) & 31) == 31) ub[k] &= 0xbfffu;
      memcpy(&hv[k], &ub[k], 2); f[k] = (float)hv[k];
    }
    __int128 A = (__int128)ldexp(f[0], 24), Bq = (__int128)ldexp(f[1], 24), Cq = (__int128)ldexp(f[2], 24);
    __int128 S = A * Bq + Cq * ((__int128)1 << 24);
    double approx = (double)S * 0x1p-48;
    if (fabs(approx) > 65504.0) continue;
    _Float16 y = (_Float16)__mm_fma_h(f[0], f[1], f[2]);
    /* candidates: nearest half to approx and its two neighbours */
    _Float16 c0 = (_Float16)approx; uint16_t cb; memcpy(&cb, &c0, 2);
    __int128 best = -1; _Float16 bh = c0; int beven = 0;
    for (int d = -1; d <= 1; d++) {
      uint16_t qb = (uint16_t)(cb + d); _Float16 q; memcpy(&q, &qb, 2);
      if (!isfinite((float)q)) continue;
      __int128 Q = (__int128)ldexp((float)q, 24) * ((__int128)1 << 24);
      __int128 dist = S - Q; if (dist < 0) dist = -dist;
      if (best < 0 || dist < best || (dist == best && (qb & 1) == 0 && !beven)) { best = dist; bh = q; beven = (qb & 1) == 0; }
    }
    cnt++;
    if ((float)y != (float)bh && !((float)y == 0 && (float)bh == 0)) { if (bad < 5) printf("  fma_h(%a,%a,%a) = %a want %a\n", f[0], f[1], f[2], (float)y, (float)bh); bad++; }
  }
  printf("half fma   random n=%llu not CR: %llu\n", (unsigned long long)cnt, (unsigned long long)bad);
}

/* division hard cases: a/b within ~2^-25 ulp of a rounding midpoint (odd 24-bit B, M = +-B^-1 mod 2^25 with 25
 * bits, A = (M*B -+ 1) / 2^25), any exponents and signs; checked exactly (the double FFMA remainder of q against
 * those of its two neighbours) */
static int div_is_cr(float a, float b, float q) {
  if (!isfinite(q) || q == 0) return 1;
  double r = fabs(fma(-(double)b, (double)q, (double)a));
  double ru = fabs(fma(-(double)b, (double)fbits(bits(q) + 1), (double)a));
  double rd = fabs(fma(-(double)b, (double)fbits(bits(q) - 1), (double)a));
  return r <= ru && r <= rd;
}
static void test_divhard(uint64_t n) {
  for (int k = -4; k <= 4; k += 2) {
    PERT = k;
    uint64_t tried = 0, bad = 0;
    for (uint64_t i = 0; i < n; i++) {
      uint64_t B = (rnd() & 0x7fffffull) | 0x800001ull, inv = B;
      for (int j = 0; j < 5; j++) inv = inv * (2 - B * inv);
      int sg = (rnd() & 1) ? 1 : -1;
      uint64_t M = (sg > 0 ? inv : (uint64_t)0 - inv) & ((1ull << 25) - 1);
      if (M < (1ull << 24)) continue;
      __int128 A = ((__int128)M * B - sg) >> 25;
      if (A < (1 << 23) || A >= (1 << 24)) continue;
      int ea = (int)(rnd() % 240) - 120, eb = (int)(rnd() % 240) - 120;
      if (rnd() & 1) { ea = (int)(rnd() % 100) - 50; eb = (int)(rnd() % 100) - 50; }
      float a = ldexpf((float)A, ea) * ((rnd() & 1) ? -1.0f : 1.0f), b = ldexpf((float)B, eb) * ((rnd() & 1) ? -1.0f : 1.0f);
      double qd = (double)a / b;
      if (fabs(qd) < 0x1p-126 || fabs(qd) > 3.4e38) continue;
      tried++;
      if (!div_is_cr(a, b, __mm_div_p(a, b))) bad++;
    }
    printf("div      pert %+d  hard cases (within 2^-25 ulp of a midpoint) %llu: not CR %llu\n", k,
           (unsigned long long)tried, (unsigned long long)bad);
  }
  PERT = 0;
}

/* IEEE / C99 Annex F special values (signed zeros, infinities, NaN) on normal and special inputs; denormal inputs are
 * left out (the GPU flushes them, this CPU does not) and a denormal result counts as its signed zero */
static float ftz_(float v) { return (v != 0 && fabsf(v) < 0x1p-126f) ? copysignf(0, v) : v; }
static int edge_bad;
static void edge1(const char *n, float a, float b, float got, double ref) {
  float e = ftz_((float)ref), g = ftz_(got);
  int ok = (isnan(e) && isnan(g)) || (e == g && signbit(e) == signbit(g)) ||
           (isfinite(e) && isfinite(g) && e != 0 && g != 0 && signbit(e) == signbit(g) && fabs(g - e) <= 8 * fabs(e) * 0x1p-23);
  if (!ok) { edge_bad++; printf("edge %-6s (%g, %g) = %g, want %g\n", n, a, b, g, e); }
}
static double e_rsq(double x) { return 1 / sqrt(x); }
static double e_rcp(double x) { return 1 / x; }
static double e_ex10(double x) { return pow(10, x); }
static double e_div(double a, double b) { return a / b; }
static void test_edge(void) {
  static const float v[] = {0.f, -0.f, 1.f, -1.f, 0.5f, -0.5f, 2.f, -2.f, 3.f, -3.f, 0x1p-126f, -0x1p-126f, 3.4e38f, -3.4e38f,
                            INFINITY, -INFINITY, NAN, 0.25f, -2.5f};
  const int nv = sizeof v / sizeof v[0];
  struct { const char *n; float (*f)(float); double (*r)(double); } u[] = {
    {"sin", __mm_sin_p, sin}, {"cos", __mm_cos_p, cos}, {"tan", __mm_tan_p, tan}, {"exp", __mm_exp_p, exp},
    {"exp2", __mm_exp2_p, exp2}, {"exp10", __mm_exp10_p, e_ex10}, {"log", __mm_log_p, log}, {"log2", __mm_log2_p, log2},
    {"log10", __mm_log10_p, log10}, {"sqrt", __mm_sqrt_p, sqrt}, {"rsqrt", __mm_rsqrt_p, e_rsq}, {"recip", __mm_recip_p, e_rcp},
    {"asin", __mm_asin_p, asin}, {"acos", __mm_acos_p, acos}, {"atan", __mm_atan_p, atan}, {"sinh", __mm_sinh_p, sinh},
    {"cosh", __mm_cosh_p, cosh}, {"tanh", __mm_tanh_p, tanh}, {"sinpi", __mm_sinpi_p, r_sinpi}, {"cospi", __mm_cospi_p, r_cospi},
    {"asinh", __mm_asinh_p, asinh}, {"acosh", __mm_acosh_p, acosh}, {"atanh", __mm_atanh_p, atanh}};
  struct { const char *n; float (*f)(float, float); double (*r)(double, double); } b[] = {
    {"div", __mm_div_p, e_div}, {"pow", __mm_pow_p, pow}, {"atan2", __mm_atan2_p, atan2}, {"fmod", __mm_fmod_p, fmod}};
  for (unsigned i = 0; i < sizeof u / sizeof u[0]; i++) for (int k = 0; k < nv; k++) edge1(u[i].n, v[k], 0, u[i].f(v[k]), u[i].r(v[k]));
  for (unsigned i = 0; i < sizeof b / sizeof b[0]; i++) for (int k = 0; k < nv; k++) for (int l = 0; l < nv; l++)
    edge1(b[i].n, v[k], v[l], b[i].f(v[k], v[l]), b[i].r(v[k], v[l]));
  for (int k = 0; k < nv; k++) {
    mm_float2 r = __mm_sincos_p(v[k]);
    edge1("sincos", v[k], 0, r.x, sin(v[k])); edge1("sincos", v[k], 1, r.y, cos(v[k]));
  }
  printf("edge     special values: %d wrong\n", edge_bad);
}


int main(int argc, char **argv) {
  const char *t = argc > 1 ? argv[1] : "all";
  int all = !strcmp(t, "all");
  uint32_t full = argc > 2 ? (uint32_t)strtoul(argv[2], 0, 0) : 97;    /* stride of the wide sweeps */
  if (all || !strcmp(t, "edge")) test_edge();
  if (all || !strcmp(t, "sqrt")) {
    sweep1("sqrt", t_sqrt, r_sqrt, 1.0f, 3.99999976f, 1, 0, 1);             /* every float in [1,4): scale-free */
    sweep1("sqrt", t_sqrt, r_sqrt, 0x1p-126f, 3.4e38f, full, 0, 1);
  }
  if (all || !strcmp(t, "rsqrt")) { test_rsqrt(1, 1.0f, 3.99999976f); test_rsqrt(full, 0x1p-126f, 3.4e38f); }
  if (all || !strcmp(t, "recip")) { sweep1("recip", t_recip, r_recip, 1.0f, 1.99999988f, 1, 0, 1); sweep1("recip", t_recip, r_recip, 0x1p-126f, 0x1p126f, full, 1, 1); }
  if (all || !strcmp(t, "fmod")) test_fmod(argc > 3 ? strtoull(argv[3], 0, 0) : 20000000ull);
  if (all || !strcmp(t, "div")) test_div(argc > 3 ? strtoull(argv[3], 0, 0) : 20000000ull);
  if (all || !strcmp(t, "div") || !strcmp(t, "divhard")) test_divhard(argc > 3 ? strtoull(argv[3], 0, 0) : 4000000ull);
  if (all || !strcmp(t, "trig")) {
    test_sincos(full);
    sweep1("sin", t_sin, sin, 0x1p-126f, 105615.0f, full, 1, 0);
    sweep1("cos", t_cos, cos, 0x1p-126f, 105615.0f, full, 1, 0);
    sweep1("tan", t_tan, tan, 0x1p-126f, 105615.0f, full, 1, 0);
    sweep1("sin", t_sin, sin, 105615.0f, 3.4e38f, full, 1, 0);
    sweep1("cos", t_cos, cos, 105615.0f, 3.4e38f, full, 1, 0);
    sweep1("tan", t_tan, tan, 105615.0f, 3.4e38f, full, 1, 0);
  }
  if (all || !strcmp(t, "pi")) {   /* Metal 8.1: sinpi, cospi 4 ulp, tanpi 6 */
    sweep1("sinpi", t_sinpi, r_sinpi, 0x1p-126f, 3.4e38f, full, 1, 0);
    sweep1("cospi", t_cospi, r_cospi, 0x1p-126f, 3.4e38f, full, 1, 0);
    sweep1("tanpi", t_tanpi, r_tanpi, 0x1p-126f, 3.4e38f, full, 1, 0);
    sweep1("sinpi", t_sinpi, r_sinpi, 0.25f, 2.0f, 1, 1, 0);         /* every float of the reduction's edges */
    sweep1("cospi", t_cospi, r_cospi, 0.25f, 2.0f, 1, 1, 0);
    sweep1("tanpi", t_tanpi, r_tanpi, 0.25f, 2.0f, 1, 1, 0);
  }
  if (all || !strcmp(t, "ahyp")) {   /* Metal 8.1: asinh, acosh 4 ulp, atanh 5 */
    sweep1("asinh", t_asinh, asinh, 0x1p-126f, 3.4e38f, full, 1, 0);
    sweep1("acosh", t_acosh, acosh, 1.0f, 3.4e38f, full, 0, 0);
    sweep1("acosh", t_acosh, acosh, 1.0f, 2.0f, 1, 0, 0);
    sweep1("atanh", t_atanh, atanh, 0x1p-126f, 0.99999994f, full, 1, 0);
    sweep1("atanh", t_atanh, atanh, 0.5f, 0.99999994f, 1, 0, 0);
  }
  if (all || !strcmp(t, "exp")) {
    sweep1("exp", t_exp, exp, 0x1p-126f, 88.7f, full, 1, 0);
    sweep1("exp2", t_exp2, exp2, 0x1p-126f, 127.9f, full, 1, 0);
    sweep1("exp10", t_exp10, r_exp10, 0x1p-126f, 38.5f, full, 1, 0);
  }
  if (all || !strcmp(t, "log")) {
    sweep1("log", t_log, log, 0x1p-126f, 3.4e38f, full, 0, 0);
    sweep1("log2", t_log2, log2, 0x1p-126f, 3.4e38f, full, 0, 0);
    sweep1("log10", t_log10, log10, 0x1p-126f, 3.4e38f, full, 0, 0);
  }
  if (all || !strcmp(t, "inv")) {
    sweep1("asin", t_asin, asin, 0x1p-126f, 1.0f, full, 1, 0);
    sweep1("acos", t_acos, acos, 0x1p-126f, 1.0f, full, 1, 0);
    sweep1("atan", t_atan, atan, 0x1p-126f, 3.4e38f, full, 1, 0);
  }
  if (all || !strcmp(t, "hyp")) {
    sweep1("sinh", t_sinh, sinh, 0x1p-126f, 89.4f, full, 1, 0);
    sweep1("cosh", t_cosh, cosh, 0x1p-126f, 89.4f, full, 1, 0);
    sweep1("tanh", t_tanh, tanh, 0x1p-126f, 20.0f, full, 1, 0);
  }
  if (all || !strcmp(t, "pow")) {
    sweep2("pow", t_pow, pow, -126, 127, -30, 7, 1, 20000000ull, 16);
    sweep2("pow", t_pow, pow, -10, 10, -4, 4, 0, 20000000ull, 16);
    sweep2("atan2", t_atan2, atan2, -126, 127, -126, 127, 0, 20000000ull, 6);
  }
  if (all || !strcmp(t, "half")) {
    test_fma_h(argc > 3 ? strtoull(argv[3], 0, 0) : 50000000ull);
    sweep_half("sqrt", t_sqrt, sqrt, 0, 65504, 1);
    sweep_half("rsqrt", t_rsqrt_h, r_rsqrt, 0, 65504, 1);
    sweep_half("recip", t_recip, r_recip, -65504, 65504, 1);
    sweep_half("sin", t_sin, sin, -65504, 65504, 0);
    sweep_half("cos", t_cos, cos, -65504, 65504, 0);
    sweep_half("tan", t_tan, tan, -65504, 65504, 0);
    sweep_half("exp", t_exp, exp, -65504, 65504, 0);
    sweep_half("exp2", t_exp2, exp2, -65504, 65504, 0);
    sweep_half("exp10", t_exp10, r_exp10, -65504, 65504, 0);
    sweep_half("log", t_log, log, 0, 65504, 0);
    sweep_half("log2", t_log2, log2, 0, 65504, 0);
    sweep_half("log10", t_log10, log10, 0, 65504, 0);
    sweep_half("asin", t_asin, asin, -1, 1, 0);
    sweep_half("acos", t_acos, acos, -1, 1, 0);
    sweep_half("atan", t_atan, atan, -65504, 65504, 0);
    sweep_half("sinh", t_sinh, sinh, -65504, 65504, 0);
    sweep_half("cosh", t_cosh, cosh, -65504, 65504, 0);
    sweep_half("tanh", t_tanh, tanh, -65504, 65504, 0);
    sweep_half("sinpi", t_sinpi, r_sinpi, -65504, 65504, 0);
    sweep_half("cospi", t_cospi, r_cospi, -65504, 65504, 0);
    sweep_half("tanpi", t_tanpi, r_tanpi, -65504, 65504, 0);
    sweep_half("asinh", t_asinh, asinh, -65504, 65504, 0);
    sweep_half("acosh", t_acosh, acosh, 1, 65504, 0);
    sweep_half("atanh", t_atanh, atanh, -1, 1, 0);
  }
  return 0;
}
