/* Metal math for air2nvvm: the functions whose accuracy NVIDIA's graphics compiler does not give by itself.
 *
 * NVIDIA's graphics NVVM lowers llvm.fdiv/sqrt/sin/cos/exp2/log2 to the MUFU approximations (MUFU.RCP + FMUL for a
 * division, MUFU.SQRT, MUFU.SIN after FMUL.RZ by 1/2pi with no range reduction) and refuses llvm.nvvm.div.rn /
 * sqrt.rn / rcp.rn (no NVuc). Metal's tables (MSL 4.1, 8.4) demand correctly rounded division, sqrt and rsqrt and
 * <= 4-6 ulp transcendentals in precise mode (-fno-fast-math, how MetalTest builds), and <= 1 ulp for half. This file
 * builds them from what the compiler does lower exactly or approximately with a known bound:
 *   FFMA (llvm.fma.f32, correctly rounded), integer ops, FP64 (only in rare slow paths), and the approximations
 *   mm_rcp / mm_rsq / mm_ex2 / mm_lg2 (MUFU.RCP / RSQ / EX2 / LG2, .ftz) that air2nvvm maps to the intrinsics the
 *   compiler accepts (llvm.nvvm.{rcp,rsqrt,ex2,lg2}.approx.ftz.f32).
 * The refinements do not assume the approximations are exact: the CPU tests (test_math.c) run every function with
 * the approximations perturbed by several ulp in both directions.
 *
 * Denormals are flushed (Metal 8.1/8.5 allows it; the GPU code runs .FTZ). Compiled to LLVM bitcode for the nvptx64
 * target (no lookup tables), linked and fully inlined by air2nvvm; the names __mm_<fn>_<p|f|h> are its interface.
 * Written for this project from the textbook algorithms (Markstein / Cody-Waite / Payne-Hanek / Tang); the
 * polynomial coefficients come from fit_poly.py.
 */
#include <stdint.h>

#ifdef MM_CPU
#define MM_API
#else
#define MM_API __attribute__((used))
#endif
#define INL static inline __attribute__((always_inline))

float mm_rcp(float);   /* ~1/x, |rel err| <~ 2^-23 */
float mm_rsq(float);   /* ~1/sqrt(x) */
float mm_ex2(float);   /* ~2^x */
float mm_lg2(float);   /* ~log2(x) */
float mm_half(float);  /* x rounded to half (nearest even) and widened back: fptrunc + fpext */

#define FMA __builtin_fmaf
#define FABS __builtin_fabsf
#define INF __builtin_inff()
#define QNAN __builtin_nanf("")

INL uint32_t bits(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }
INL float fbits(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }
INL float copysignf_(float a, float b) { return fbits((bits(a) & 0x7fffffffu) | (bits(b) & 0x80000000u)); }
INL int isnan_(float x) { return x != x; }
INL int finite_(float x) { return FABS(x) < INF; }
/* round to nearest even without llvm.rint (FRND): NVIDIA's compiler returns no NVuc for llvm.rint.f32 in a vertex
 * shader (MetalTest's geometry, as with llvm.sin/cos); |x| < 2^23 rounds exactly by adding and removing 2^23 */
INL float RINT(float x) {
  float a = FABS(x), r = (a + 0x1p23f) - 0x1p23f;
  return a < 0x1p23f ? copysignf_(r, x) : x;
}
/* round to nearest integer for |t| < 2^22 with one FFMA/FADD (t + 1.5*2^23 lands in [2^23, 2^24), where the ulp is
 * 1), and the integer read from the low mantissa bits: no FRND and no F2I (a quarter-rate conversion) */
#define RMAGIC 0x1.8p23f
INL float rnd_k(float k) { return k - RMAGIC; }               /* k = t + RMAGIC (rounded once) -> the integer as float */
INL int rnd_i(float k) { return (int)(bits(k) - 0x4b400000u); }  /* -> the integer */
INL float pow2i(int n) { return fbits((uint32_t)(n + 127) << 23); }          /* n in [-126, 127] */
INL float scale2(float p, int n) {                                            /* p * 2^n, n in [-252, 254] */
  n = n < -252 ? -252 : n > 254 ? 254 : n;
  int h = n >> 1;
  return (p * pow2i(h)) * pow2i(n - h);
}

INL float scale2s(float p, int n) {                           /* p * 2^n, n in [-252, 252]: two exact powers */
  int h = n >> 1;
  return (p * pow2i(h)) * pow2i(n - h);
}

/* ---- constants (fit_poly.py / mpmath) ---- */
#define PIO2_HI 1.5707963705062866f
#define PIO2_LO -4.371138828673793e-08f
#define PIO2_LO2 -1.7151245100058819e-15f
#define PI_HI 3.1415927410125732f
#define PI_LO -8.742277657347586e-08f
#define PIO4_HI 0.7853981852531433f
#define PIO4_LO -2.1855694143368964e-08f
#define LN2_HI 0.6931471824645996f
#define LN2_LO -1.9046542121259336e-09f
#define LG2_HI 0.3010300099849701f
#define LG2_LO -1.432098883924482e-08f
#define LOG2E_HI 1.4426950216293335f
#define LOG2E_LO 1.925963033500011e-08f
#define LOG10E_HI 0.4342944920063019f
#define LOG10E_LO -1.0103049952192578e-08f
#define TWO_OVER_PI 0.6366197466850281f
#define LOG2_10 3.321928024291992f

static const float EXP_P[6] = {5.000000000e-01f, 1.666666716e-01f, 4.166646674e-02f, 8.333360776e-03f, 1.393360435e-03f, 1.985779818e-04f};
static const float EXP2_P[7] = {6.931471825e-01f, 2.402265072e-01f, 5.550410599e-02f, 9.618056938e-03f, 1.333366963e-03f, 1.546132989e-04f, 1.525271637e-05f};
static const float EXP10_P[7] = {2.302585125e+00f, 2.650949001e+00f, 2.034678459e+00f, 1.171246409e+00f, 5.393874645e-01f, 2.077734470e-01f, 6.808928400e-02f};
static const float LOG_P[9] = {3.333333135e-01f, -2.499999404e-01f, 2.000071555e-01f, -1.666805744e-01f, 1.424931884e-01f, -1.242013723e-01f, 1.167703420e-01f, -1.151466444e-01f, 7.037658989e-02f};
static const float SIN_P[3] = {-1.666666418e-01f, 8.332745172e-03f, -1.958742214e-04f};   /* 2^-22.7 on the tail: <= 0.25 ulp */
static const float COS_P[3] = {4.166666418e-02f, -1.388830133e-03f, 2.454766945e-05f};
static const float TAN_P[7] = {3.333333433e-01f, 1.333323121e-01f, 5.399447307e-02f, 2.162104100e-02f, 9.962460026e-03f, 1.184829627e-03f, 3.843421349e-03f};
static const float ATAN_P[5] = {-3.333333135e-01f, 1.999954730e-01f, -1.426413208e-01f, 1.074534655e-01f, -6.456585974e-02f};
static const float ASIN_P[5] = {1.666667312e-01f, 7.498814166e-02f, 4.500971362e-02f, 2.650038339e-02f, 3.819448873e-02f};
static const float SINH_P[5] = {1.666666716e-01f, 8.333333768e-03f, 1.984128176e-04f, 2.755379001e-06f, 2.545575128e-08f};
static const float TANH_P[7] = {-3.333333433e-01f, 1.333333254e-01f, -5.396806449e-02f, 2.186565101e-02f, -8.826148696e-03f, 3.404797753e-03f, -9.656142793e-04f};

/* Horner with FFMA; the arrays are folded to immediates once inlined (indices are constants) */
#define POLY(c, n, x) ({ float _p = (c)[(n) - 1]; for (int _i = (n) - 2; _i >= 0; _i--) _p = FMA(_p, (x), (c)[_i]); _p; })

/* ================= division, reciprocal, square root, reciprocal square root ================= */

/* a / b correctly rounded. The quotient q comes from a refined MUFU.RCP and one Markstein correction (within
 * ~0.5 ulp + 2^-21 ulp), then the exact remainders of q and of its neighbour on the remainder's side decide (the
 * smaller |a - b*q| is the nearer quotient; no quotient sits exactly at a midpoint). Operands in [2^-50, 2^50] take
 * that path directly; others are reduced to mantissas in [1, 2) so every intermediate is normal, and the exponents
 * go back with an exact scaling (a subnormal result may flush, 8.5). 0, inf, NaN and denormal operands take the
 * plain product with the reciprocal, which gives their IEEE results. test_math "divhard" builds quotients within
 * 2^-25 ulp of a midpoint (M*B = A*2^25 +- 1). */
INL float mant(float x, int *e) {                              /* |x| = m * 2^e, m in [1, 2); x normal */
  uint32_t xb = bits(x);
  *e = (int)((xb >> 23) & 0xff) - 127;
  return fbits((xb & 0x7fffffu) | 0x3f800000u);
}
INL float div_cr(float a, float b) {
  float aa = FABS(a), ab = FABS(b);
  /* common case, no normalization: |a| (or 0) and |b| in [2^-50, 2^50] keep q, ulp(q) and the remainder bound
   * normal; the remainder test is the one below (scale invariant), on |a| / |b| */
  /* the range test on the bits, without short-circuits (one branch): u - bits(2^-50) <= bits(2^50) - bits(2^-50) */
  uint32_t ua = bits(aa), ub = bits(ab);
  if ((((ua - 0x26800000u) <= 0x32000000u) | (ua == 0u)) & ((ub - 0x26800000u) <= 0x32000000u)) {
    float r = mm_rcp(ab);
    r = FMA(FMA(-ab, r, 1.0f), r, r);
    float q = aa * r;
    q = FMA(FMA(-ab, q, aa), r, q);
    /* q is within ~0.5 ulp + 2^-21 ulp of |a|/|b|: the correctly rounded quotient is q or its neighbour on the
     * remainder's side (the next float up or down, power-of-two gaps included, by the integer +-1 of its bits).
     * Both remainders are exact (FFMA, candidates within an ulp) and |remainder| = |b| * distance to |a|/|b|, so the
     * smaller one is the nearer candidate; a tie would be a quotient at a midpoint, which needs 25 significand
     * bits from the product of two 24-bit ones and cannot happen. q = 0 (a = 0) has rem = 0 and stays. */
    float rem = FMA(-ab, q, aa);
    float qn = fbits(bits(q) + (rem > 0.0f ? 1u : (uint32_t)-1));
    float remn = FMA(-ab, qn, aa);
    q = FABS(remn) < FABS(rem) ? qn : q;
    return fbits(bits(q) | ((bits(a) ^ bits(b)) & 0x80000000u));   /* q >= 0 */
  }
  int okb = ab >= 0x1p-126f && ab < INF, oka = aa >= 0x1p-126f && aa < INF;
  if (!(oka && okb)) return a * mm_rcp(b);
  int ea, eb;
  float ma = mant(a, &ea), mb = mant(b, &eb);
  float r0 = mm_rcp(mb);
  float r1 = FMA(FMA(-mb, r0, 1.0f), r0, r0);
  float q0 = ma * r1;
  float q = FMA(FMA(-mb, q0, ma), r1, q0);
  float r = FMA(-mb, q, ma);                                  /* the same neighbour choice as above */
  float qn = fbits(bits(q) + (r > 0.0f ? 1u : (uint32_t)-1));
  q = FABS(FMA(-mb, qn, ma)) < FABS(r) ? qn : q;
  return scale2(copysignf_(q, fbits(bits(a) ^ bits(b))), ea - eb);
}

/* a/b within ~0.5 ulp + 2^-22 (not always correctly rounded), for intermediate quotients inside functions with a
 * looser bound: MUFU.RCP, one Newton step on the reciprocal, one on the quotient. |b| in [2^-126, 2^126] and a/b
 * normal (callers scale or bound their operands); about 6 instructions against div_cr's ~60. */
INL float div_acc(float a, float b) {
  float r = mm_rcp(b);
  r = FMA(FMA(-b, r, 1.0f), r, r);
  float q = a * r;
  return FMA(FMA(-b, q, a), r, q);
}
/* sqrt within ~1 ulp for normal z (asin's reduced argument): MUFU.RSQ and one Newton step; 0 stays 0 */
INL float sqrt_acc(float z) {
  float y = mm_rsq(z), s = z * y;
  s = FMA(FMA(-s, s, z), 0.5f * y, s);
  return z > 0.0f ? s : 0.0f;
}

/* sqrt correctly rounded: Newton from MUFU.RSQ, then the exact-residual test: r = m - s^2 is exact (FFMA, s within
 * an ulp); m and s^2 are multiples of u^2 (u = ulp(s)), so s is too small iff r > s*u and too large iff r <= -s*u
 * (r <= -s*u/2 when s is a power of two). */
INL float sqrt_cr(float x) {
  if (!(x >= 0x1p-126f && x < INF))
    return (x == 0.0f || x == INF) ? x : (x > 0.0f ? 0.0f : QNAN);   /* +-0, inf; denormal flushed; < 0, NaN */
  /* no normalization: the argument is scaled by 4^32 below 2^-64 so that the residual stays a normal float, and the
   * test is the same on any binade pair (scale invariance by powers of 4: test_math sweeps [1, 4) exhaustively) */
  int small = x < 0x1p-64f;
  float m = small ? x * 0x1p64f : x;
  float y = mm_rsq(m);
  float s = m * y, h = 0.5f * y;
  s = FMA(FMA(-s, s, m), h, s);
  float r = FMA(-s, s, m);
  uint32_t sb = bits(s);
  float t = s * (fbits(sb & 0x7f800000u) * 0x1p-23f);         /* s * ulp(s) */
  float tn = (sb & 0x7fffffu) == 0 ? 0.5f * t : t;
  /* branchless: the neighbours are the integer +-1 of the bits (s - ulp/2 below a power of two included) */
  s = fbits(sb + (uint32_t)(r > t) - (uint32_t)(r <= -tn));
  return small ? s * 0x1p-32f : s;
}

/* 1/sqrt(x) correctly rounded: x = m * 4^k, m in [1, 4), y = rsqrt(m) in (1/2, 1]. Newton with an error-free
 * m*y^2, z = y + corr rounded to float; if the computed value lies within 2^-18 ulp of a rounding midpoint the
 * midpoint is decided exactly in FP64 (m * mid^2 - 1: mid^2 has 50 bits, one DFMA gives the sign). The slow path
 * runs for about one element in 2^17. */
INL float rsqrt_tail(float m, float y);
INL float rsqrt_cr(float x) {
  /* common case without normalization: for x in [2^-96, 2^96], y ~ x^-1/2 and the error-free x*y^2 (p, pe) stay
   * normal, and the midpoint test below is scale-free (ulp of z from its exponent bits) */
  if (x >= 0x1p-96f && x <= 0x1p96f) return rsqrt_tail(x, mm_rsq(x));
  if (!(x >= 0x1p-126f && x < INF)) return mm_rsq(x);         /* 0 -> inf, inf -> 0, < 0 / NaN -> NaN, denormal -> inf */
  int e; float m = mant(x, &e);
  if (e & 1) { m *= 2.0f; e -= 1; }
  return scale2(rsqrt_tail(m, mm_rsq(m)), -e / 2);
}
INL float rsqrt_tail(float m, float y) {
  float p = y * y, pe = FMA(y, y, -p);
  float d = FMA(-m, pe, FMA(-m, p, 1.0f));                     /* 1 - m*y^2, error ~2^-46 */
  float corr = y * FMA(0.375f, d, 0.5f) * d;                   /* y*(d/2 + 3d^2/8) */
  float z = y + corr;
  float g = (y - z) + corr;                                    /* computed value minus z */
  uint32_t zb = bits(z);
  float uz = fbits(zb & 0x7f800000u) * 0x1p-23f;               /* ulp of z */
  int p2 = (zb & 0x7fffffu) == 0;
  float half_gap = (g < 0.0f && p2) ? 0.25f * uz : 0.5f * uz; /* z to the midpoint on g's side */
  if (FABS(FABS(g) - half_gap) < half_gap * 0x1p-17f) {
    double mid = (double)z + (g < 0.0f ? -(double)half_gap : (double)half_gap);
    double ex = __builtin_fma((double)m, mid * mid, -1.0);      /* sign of m*mid^2 - 1, exact */
    if (g > 0.0f && ex < 0.0) z = z + uz;                      /* the root is above the upper midpoint */
    if (g < 0.0f && ex > 0.0) z = z - 2.0f * half_gap;         /* below the lower one */
  }
  return z;
}

/* ================= sin, cos, tan ================= */

/* x reduced by pi/2: r in [-pi/4, pi/4] (~0.5 ulp), returns the quadrant. Cody-Waite with a 3-part pi/2 up to
 * |x| <= 105615, Payne-Hanek with 2/pi bits beyond (64-bit integer products, no table in memory). */
/* the 96-bit window of the padded 2/pi bit string (word 0: 32 leading zeros) starting at bit p, p in [23, 134] (|x| >
 * 105615): word index k = p/32 is 0..4, so each of the four words the window touches is a 5-way select of constants
 * (no table in memory, no loop), then three funnel shifts. Words 0..7 of 2/pi: 0, a2f9836e, 4e441529,
 * fc2757d1, f534ddc0, db629599, 3c439041, fe5163ab */
INL void pih_window96(int p, uint32_t *w0, uint32_t *w1, uint32_t *w2) {
  /* masks rather than ?: chains, which clang turns into a lookup table in memory */
  int k = p >> 5, sh = p & 31;
  uint32_t m0 = 0u - (uint32_t)(k == 0), m1 = 0u - (uint32_t)(k == 1), m2 = 0u - (uint32_t)(k == 2),
           m3 = 0u - (uint32_t)(k == 3), m4 = 0u - (uint32_t)(k == 4);
#define PIH_SEL(c0, c1, c2, c3, c4) (((c0) & m0) | ((c1) & m1) | ((c2) & m2) | ((c3) & m3) | ((c4) & m4))
  uint32_t a0 = PIH_SEL(0u, 0xa2f9836eu, 0x4e441529u, 0xfc2757d1u, 0xf534ddc0u);
  uint32_t a1 = PIH_SEL(0xa2f9836eu, 0x4e441529u, 0xfc2757d1u, 0xf534ddc0u, 0xdb629599u);
  uint32_t a2 = PIH_SEL(0x4e441529u, 0xfc2757d1u, 0xf534ddc0u, 0xdb629599u, 0x3c439041u);
  uint32_t a3 = PIH_SEL(0xfc2757d1u, 0xf534ddc0u, 0xdb629599u, 0x3c439041u, 0xfe5163abu);
#undef PIH_SEL
  *w0 = sh ? (a0 << sh) | (a1 >> (32 - sh)) : a0;
  *w1 = sh ? (a1 << sh) | (a2 >> (32 - sh)) : a1;
  *w2 = sh ? (a2 << sh) | (a3 >> (32 - sh)) : a2;
}
INL float trig_reduce(float x, int *q) {
  float ax = FABS(x);
  if (ax <= 105615.0f) {
    float k = FMA(x, TWO_OVER_PI, RMAGIC), j = rnd_k(k);      /* |x * 2/pi| < 2^17: j = nearest integer */
    float r = FMA(j, -PIO2_HI, x);
    r = FMA(j, -PIO2_LO, r);
    r = FMA(j, -PIO2_LO2, r);
    *q = rnd_i(k);
    return r;
  }
  if (!finite_(x)) { *q = 0; return x - x; }                 /* inf, NaN -> NaN through the polynomials (callers: no
                                                                * separate test on the common path) */
  /* |x| = m * 2^E, E in [-7, 104]; bits b_i of 2/pi (2/pi = sum b_i 2^-i) with i <= E-2 only add multiples of 4 */
  uint32_t xb = bits(x);
  int E = (int)((xb >> 23) & 0xff) - 150;
  uint64_t m = (uint64_t)((xb & 0x7fffffu) | 0x800000u);
  int p0 = (E - 1) + 31;                                      /* window start in the padded string (bit 0 = b_-31) */
  uint32_t w0, w1, w2;
  pih_window96(p0, &w0, &w1, &w2);
  uint64_t lo = m * w2, mid = m * w1 + (lo >> 32), hi = m * w0 + (mid >> 32);
  /* m*W / 2^94: bits 95..94 = quadrant, 93..30 = 64-bit fraction */
  uint32_t quad = (uint32_t)(hi >> 30) & 3u;
  uint64_t frac = ((hi & 0x3fffffffull) << 34) | ((mid & 0xffffffffull) << 2) | ((lo & 0xffffffffull) >> 30);
  int64_t f = (int64_t)frac;                                  /* fraction in [-1/2, 1/2) once rounded to the quadrant */
  if (frac >> 63) quad += 1u;
  float fh = (float)f;
  float fl = (float)(f - (int64_t)fh);
  fh *= 0x1p-64f; fl *= 0x1p-64f;
  float r = FMA(fh, PIO2_HI, FMA(fh, PIO2_LO, fl * PIO2_HI));
  int qq = (int)(quad & 3u);
  if (x < 0.0f) { r = -r; qq = -qq; }
  *q = qq;
  return r;
}
INL float sin_core(float r) { float z = r * r; return FMA(r * z, POLY(SIN_P, 3, z), r); }
INL float cos_core(float r) { float z = r * r; return FMA(z * z, POLY(COS_P, 3, z), FMA(-0.5f, z, 1.0f)); }

INL float sin_p(float x) {
  int q; float r = trig_reduce(x, &q);
  float v = (q & 1) ? cos_core(r) : sin_core(r);
  v = (q & 2) ? -v : v;
  return x == 0.0f ? x : v;                                   /* sin(-0) = -0 (the reduction gives +0) */
}
INL float cos_p(float x) {
  int q; float r = trig_reduce(x, &q);
  float v = (q & 1) ? sin_core(r) : cos_core(r);
  return ((q + 1) & 2) ? -v : v;
}
INL float tan_p(float x) {
  int q; float r = trig_reduce(x, &q);
  float z = r * r, t = FMA(r * z, POLY(TAN_P, 7, z), r);
  t = (q & 1) ? div_acc(-1.0f, t) : t;                       /* |t| in [2^-30, 1] */
  return x == 0.0f ? x : t;                                   /* tan(-0) = -0 */
}

/* ================= exp, exp2, exp10 ================= */
INL float exp_p(float x) {
  if (isnan_(x)) return x;
  if (x > 88.72284f) return INF;
  if (x < -103.98f) return 0.0f;
  float k = FMA(x, LOG2E_HI, RMAGIC), j = rnd_k(k);
  float r = FMA(j, -LN2_HI, x);                               /* exact */
  r = FMA(j, -LN2_LO, r);
  float p = FMA(r * r, POLY(EXP_P, 6, r), r) + 1.0f;
  return scale2s(p, rnd_i(k));
}
INL float exp2_p(float x) {
  if (isnan_(x)) return x;
  if (x >= 128.0f) return INF;
  if (x < -151.0f) return 0.0f;
  float k = x + RMAGIC, j = rnd_k(k), f = x - j;              /* exact */
  return scale2s(FMA(f, POLY(EXP2_P, 7, f), 1.0f), rnd_i(k));
}
INL float exp10_p(float x) {
  if (isnan_(x)) return x;
  if (x > 38.5318394f) return INF;
  if (x < -45.2f) return 0.0f;
  float k = FMA(x, LOG2_10, RMAGIC), j = rnd_k(k);
  float r = FMA(j, -LG2_HI, x);                               /* exact */
  r = FMA(j, -LG2_LO, r);
  return scale2s(FMA(r, POLY(EXP10_P, 7, r), 1.0f), rnd_i(k));
}

/* ================= log, log2, log10 ================= */
/* x = 2^e * (1 + f), 1 + f in [sqrt(1/2), sqrt(2)); returns log(1+f) as hi (f) + lo (the rest) */
INL int log_split(float x, float *f) {
  uint32_t xb = bits(x);
  int e = (int)((xb >> 23) & 0xff) - 127;
  float mnt = fbits((xb & 0x7fffffu) | 0x3f800000u);
  if (mnt > 1.41421356f) { mnt *= 0.5f; e += 1; }
  *f = mnt - 1.0f;                                            /* exact */
  return e;
}
INL float log1p_tail(float f) { float z = f * f; return FMA(f * z, POLY(LOG_P, 9, f), -0.5f * z); }  /* log1p(f) - f */
INL float log_special(float x) {   /* 0 / denormal -> -inf, < 0 / NaN -> NaN, inf -> inf */
  return (x == INF) ? x : (x >= 0.0f ? -INF : QNAN);
}
INL float log_p_c(float x) {                            /* x normal, finite, > 0 (else garbage) */
  float f; int e = log_split(x, &f);
  float fe = (float)e;
  return FMA(fe, LN2_HI, f + FMA(fe, LN2_LO, log1p_tail(f)));
}
INL float log2_p_c(float x) {                            /* x normal, finite, > 0 (else garbage) */
  float f; int e = log_split(x, &f);
  float t = log1p_tail(f);
  /* e + (f + t)*log2(e) = FMA(f, LOG2E_HI, e + rest), rest = t*log2(e) + f*LOG2E_LO (small): e + rest rounds in the
   * ulp of e (at most that of the result when e != 0, exact when e == 0), the FMA once more: < 1.5 ulp, < 1 ulp
   * near 1 (fast table: abs 2^-22 on [0.5, 2], 2 ulp; precise: 4 ulp) */
  float rest = FMA(t, LOG2E_HI, f * LOG2E_LO);
  return FMA(f, LOG2E_HI, (float)e + rest);
}
INL float log10_p_c(float x) {                            /* x normal, finite, > 0 (else garbage) */
  float f; int e = log_split(x, &f);
  float t = log1p_tail(f), fe = (float)e;
  /* e*log10(2) + (f + t)*log10(e): both leading products split exactly (hi + lo), the small terms summed after */
  float eh = fe * LG2_HI, el = FMA(fe, LG2_HI, -eh);
  float ph = f * LOG10E_HI, pl = FMA(f, LOG10E_HI, -ph);
  float rest = FMA(t, LOG10E_HI, pl) + FMA(fe, LG2_LO, f * LOG10E_LO);
  float s = eh + ph, err = (FABS(eh) >= FABS(ph)) ? (eh - s) + ph : (ph - s) + eh;
  return s + (err + (el + rest));
}

/* the special cases by a select on the result, not an early return (no branch on the common path) */
INL int log_ok(float x) { return x >= 0x1p-126f && x < INF; }
INL float log_p(float x) { float v = log_p_c(x); return log_ok(x) ? v : log_special(x); }
INL float log2_p(float x) { float v = log2_p_c(x); return log_ok(x) ? v : log_special(x); }
INL float log10_p(float x) { float v = log10_p_c(x); return log_ok(x) ? v : log_special(x); }

/* ================= pow, powr ================= */
/* log2(x) for normal x > 0 as a double-float (hi + lo, ~2^-40 relative), via log(1+f) = 2 atanh(f / (2 + f)) */
INL float log2_dd(float x, float *lo) {
  float f; int e = log_split(x, &f);
  float dh = 2.0f + f, dl = f - (dh - 2.0f);                  /* 2 + f exactly */
  float rc = mm_rcp(dh); rc = FMA(FMA(-dh, rc, 1.0f), rc, rc);
  float uh = f * rc;
  float rr = FMA(-uh, dh, f);
  rr = FMA(-uh, dl, rr);
  float ul = rr * rc;                                         /* u = uh + ul */
  float z = uh * uh;
  float tail = uh * z * FMA(z, FMA(z, FMA(z, FMA(z, FMA(z, 2.0f / 13, 2.0f / 11), 2.0f / 9), 2.0f / 7), 2.0f / 5), 2.0f / 3);
  /* ln(1+f) = 2uh + (2ul + tail) */
  float lh = 2.0f * uh, ll = FMA(2.0f, ul, tail);
  float s = lh + ll; ll = ll - (s - lh); lh = s;
  /* * log2(e) */
  float ph = lh * LOG2E_HI, pl = FMA(lh, LOG2E_HI, -ph) + FMA(lh, LOG2E_LO, ll * LOG2E_HI);
  float fe = (float)e;
  float sh = fe + ph, se = (FABS(fe) >= FABS(ph)) ? (fe - sh) + ph : (ph - sh) + fe;
  float sl = se + pl;
  float hi = sh + sl; *lo = sl - (hi - sh);
  return hi;
}
INL float pow_pos(float ax, float y) {                         /* ax normal, > 0, finite; y finite */
  float l2l, l2h = log2_dd(ax, &l2l);
  float th = y * l2h, tl = FMA(y, l2h, -th) + y * l2l;
  if (th > 128.0f) return INF;
  if (th < -152.0f) return 0.0f;
  float k = th + RMAGIC, j = rnd_k(k);
  float f = (th - j) + tl;
  return scale2s(FMA(f, POLY(EXP2_P, 7, f), 1.0f), rnd_i(k));
}
INL int is_int(float y) { return RINT(y) == y; }
INL int is_odd(float y) { return FABS(y) < 0x1p24f && is_int(y) && ((int64_t)y & 1); }
INL float pow_p(float x, float y) {
  float ax = FABS(x), ay = FABS(y);
  if (y == 0.0f || x == 1.0f) return 1.0f;
  if (isnan_(x) || isnan_(y)) return x + y;
  if (ay == INF) {
    if (ax == 1.0f) return 1.0f;
    return ((ax > 1.0f) == (y > 0.0f)) ? INF : 0.0f;
  }
  int neg = (bits(x) >> 31) && is_odd(y);                     /* -0 too: pow(-0, odd) = -0 */
  if (x < 0.0f && ax != INF && !is_int(y)) return QNAN;        /* pow(-inf, y) is +-inf or +-0 (C99 F.9.4.4) */
  float r;
  if (ax < 0x1p-126f) r = y < 0.0f ? INF : 0.0f;              /* +-0 and flushed denormals */
  else if (ax == INF) r = y < 0.0f ? 0.0f : INF;
  else r = pow_pos(ax, y);
  return neg ? -r : r;
}
INL float powr_p(float x, float y) {                           /* x >= 0 */
  if (x < 0.0f || isnan_(x) || isnan_(y)) return QNAN;
  if (x == 1.0f) return isnan_(y) ? QNAN : 1.0f;
  return pow_p(x, y);
}

/* ================= atan, atan2, asin, acos ================= */
INL float atan_red(float t) {                                  /* t in [0, tan(pi/8)] -> atan(t) */
  float z = t * t;
  return FMA(t * z, POLY(ATAN_P, 5, z), t);
}
INL float atan_p(float x) {
  if (isnan_(x)) return x;
  /* one quotient and one polynomial (odd, so the reduced argument may be negative):
   *   a > tan(3pi/8): pi/2 + atan(-1/a);  a > tan(pi/8): pi/4 + atan((a-1)/(a+1));  else atan(a) */
  float a = FABS(x);
  int big = a > 2.41421356f, mid = a > 0.41421356f;
  float num = big ? -1.0f : (mid ? a - 1.0f : a), den = big ? a : (mid ? a + 1.0f : 1.0f);
  float bh = big ? PIO2_HI : (mid ? PIO4_HI : 0.0f), bl = big ? PIO2_LO : (mid ? PIO4_LO : 0.0f);
  float t = a < 0x1p126f ? div_acc(num, den) : -0.0f;         /* 1/a flushes to zero beyond 2^126 */
  return copysignf_(bh + (bl + atan_red(t)), x);
}
INL float atan2_p(float y, float x) {
  if (isnan_(x) || isnan_(y)) return x + y;
  float ax = FABS(x), ay = FABS(y), r;
  /* t = min/max in [0, 1], both scaled by the exponent of max (exact; a min that underflows has atan below the
   * flush threshold anyway), then the [0,1] reduction folded into the one quotient: t > tan(pi/8) takes
   * pi/4 + atan((mn - mx)/(mn + mx)) */
  float mx = ay > ax ? ay : ax, mn = ay > ax ? ax : ay;
  if (mx == INF) { mx = 1.0f; mn = mn == INF ? 1.0f : 0.0f; }
  if (!(mx >= 0x1p-126f)) { mx = 1.0f; mn = 0.0f; }               /* both zero (or flushed denormals) */
  /* both scaled by one exact power of two, 2^-e (e = exponent of mx, at most 126 so that 2^-e stays normal): mm in
   * [1, 2) ([2, 4) for e = 127), and a min that underflows has atan below the flush threshold */
  uint32_t eb = bits(mx) & 0x7f800000u;
  float sc = fbits(0x7f000000u - (eb < 0x7e800000u ? eb : 0x7e800000u));
  float mm = mx * sc, ms = mn * sc;
  int hi = ms > 0.41421356f * mm;
  float t = div_acc(hi ? ms - mm : ms, hi ? ms + mm : mm);
  r = hi ? PIO4_HI + (PIO4_LO + atan_red(t)) : atan_red(t);
  if (ay > ax) r = PIO2_HI + (PIO2_LO - r);
  if (x < 0.0f || (x == 0.0f && (bits(x) >> 31))) r = PI_HI + (PI_LO - r);
  return copysignf_(r, y);
}
/* asin and acos share one polynomial: |x| <= 1/2 takes asin(a) = a + a^3 P(a^2), |x| > 1/2 takes
 * asin(a) = pi/2 - 2 asin(s), s = sqrt((1-a)/2) (exact z, sqrt within ~1 ulp). Both reductions are evaluated with
 * selects (no divergent branch); sqrt_acc runs on every lane. */
INL float asin_core(float a, int *big) {                       /* a = |x| in [0, 1] -> w = asin(a or s) */
  *big = a > 0.5f;
  float z = *big ? 0.5f * (1.0f - a) : a * a;                 /* exact */
  float s = *big ? sqrt_acc(z) : a;
  return FMA(s * z, POLY(ASIN_P, 5, z), s);
}
INL float asin_p(float x) {
  float a = FABS(x);
  if (!(a <= 1.0f)) return QNAN;
  int big; float w = asin_core(a, &big);
  return copysignf_(big ? PIO2_HI + (PIO2_LO - 2.0f * w) : w, x);   /* pi/2 - 2w */
}
INL float acos_p(float x) {
  float a = FABS(x);
  if (!(a <= 1.0f)) return QNAN;
  int big; float w = asin_core(a, &big);
  float ws = copysignf_(w, x);
  float sm = PIO2_HI + (PIO2_LO - ws);                        /* pi/2 - asin(x) */
  float bg = x > 0.0f ? 2.0f * w : PI_HI + (PI_LO - 2.0f * w);
  return big ? bg : sm;
}

/* ================= sinh, cosh, tanh ================= */
INL float sinh_p(float x) {
  float a = FABS(x), r;
  if (isnan_(x)) return x;
  if (a < 1.0f) { float z = a * a; r = FMA(a * z, POLY(SINH_P, 5, z), a); }
  else if (a <= 9.0f) { float e = exp_p(a); r = 0.5f * (e - div_acc(1.0f, e)); }
  else { float h = exp_p(0.5f * a); r = (0.5f * h) * h; }
  return copysignf_(r, x);
}
INL float cosh_p(float x) {
  float a = FABS(x);
  if (isnan_(x)) return x;
  if (a <= 9.0f) { float e = exp_p(a); return 0.5f * (e + div_acc(1.0f, e)); }
  float h = exp_p(0.5f * a); return (0.5f * h) * h;
}
INL float tanh_p(float x) {
  float a = FABS(x), r;
  if (isnan_(x)) return x;
  if (a < 0.55f) { float z = a * a; r = FMA(a * z, POLY(TANH_P, 7, z), a); }
  else if (a < 9.1f) { float e2 = exp_p(2.0f * a); r = 1.0f - div_acc(2.0f, e2 + 1.0f); }
  else r = 1.0f;
  return copysignf_(r, x);
}

/* ================= sinpi, cospi, tanpi ================= */
/* x = n/2 + r exactly (n = rint(2x), |r| <= 1/4), q = n mod 4; no multiplication by pi before the reduction, so the
 * result keeps its relative accuracy for every x. |x| >= 2^23 is an integer: r = 0, q = 2 when x is odd. sin(pi r)
 * and cos(pi r) are their Taylor series in r (the first dropped term is under 0.05 ulp at |r| = 1/4), with pi*r
 * formed as PI_HI*r plus its exact rounding error and PI_LO*r. */
static const float SINPI_P[4] = {-5.167712780e+00f, 2.550164040e+00f, -5.992645293e-01f, 8.214588661e-02f};
static const float COSPI_P[6] = {-4.934802201e+00f, 4.058712126e+00f, -1.335262769e+00f, 2.353306304e-01f, -2.580689139e-02f, 1.929574309e-03f};
INL float pi_reduce(float x, int *q) {                         /* x finite */
  float ax = FABS(x);
  if (ax >= 0x1p23f) { *q = ax < 0x1p24f ? (int)((bits(x) & 1u) << 1) : 0; return 0.0f; }
  float n = RINT(x + x);                                      /* 2x is exact */
  *q = (int)n & 3;
  return FMA(n, -0.5f, x);                                    /* exact */
}
INL float sinpi_core(float r) {                               /* sin(pi r), |r| <= 1/4 */
  float z = r * r, ph = r * PI_HI, pl = FMA(r, PI_HI, -ph) + r * PI_LO;
  return ph + FMA(r * z, POLY(SINPI_P, 4, z), pl);
}
INL float cospi_core(float r) { float z = r * r; return FMA(z, POLY(COSPI_P, 6, z), 1.0f); }
INL float sinpi_p(float x) {
  if (!finite_(x)) return x - x;
  int q; float r = pi_reduce(x, &q);
  float v = (q & 1) ? cospi_core(r) : sinpi_core(r);
  v = (q & 2) ? -v : v;
  return v == 0.0f ? copysignf_(0.0f, x) : v;                /* sinpi(+-n) = +-0 */
}
INL float cospi_p(float x) {
  if (!finite_(x)) return x - x;
  int q; float r = pi_reduce(x, &q);
  float v = (q & 1) ? sinpi_core(r) : cospi_core(r);
  v = ((q + 1) & 2) ? -v : v;
  return v == 0.0f ? 0.0f : v;                                /* cospi(n + 1/2) = +0 */
}
INL float tanpi_p(float x) {
  if (!finite_(x)) return x - x;
  int q; float r = pi_reduce(x, &q);
  float s = sinpi_core(r), c = cospi_core(r), t;
  if (q & 1) t = s == 0.0f ? -c * mm_rcp(s) : div_acc(-c, s);  /* |s| >= pi 2^-25 when not 0: x is >= 1/4 there */
  else t = div_acc(s, c);                                     /* c in [0.7, 1] */
  return t == 0.0f ? copysignf_(0.0f, x) : t;
}

/* ================= asinh, acosh, atanh ================= */
/* log(1 + y), y > -1 finite: y + log1p(y) - y directly when 1 + y lies in log_split's reduced range, else log(u) of
 * u = 1 + y rounded plus the first-order term of the rounding error, (y - (u - 1)) / u */
INL float log1p_acc(float y) {
  if (y > -0.29289322f && y < 0.41421357f) return y + log1p_tail(y);
  float u = 1.0f + y;
  float c = u < 0x1p100f ? div_acc(y - (u - 1.0f), u) : 0.0f;
  return log_p_c(u) + c;
}
/* asinh(a) = log1p(a + a^2 / (1 + sqrt(a^2 + 1))); beyond 2^12, log(a) + log(2) (the dropped 1/(4a^2) is < 2^-26) */
INL float asinh_p(float x) {
  float a = FABS(x), r;
  if (!(a <= 0x1p12f)) r = log_p(a) + LN2_HI;                 /* inf and NaN through log_p */
  else { float a2 = a * a; r = log1p_acc(a + div_acc(a2, 1.0f + sqrt_acc(a2 + 1.0f))); }
  return copysignf_(r, x);
}
/* acosh(x) = log1p(t + sqrt(2t + t^2)), t = x - 1 (exact); beyond 2^12, log(x) + log(2) */
INL float acosh_p(float x) {
  if (!(x >= 1.0f)) return QNAN;
  if (x > 0x1p12f) return log_p(x) + LN2_HI;
  float t = x - 1.0f;
  return log1p_acc(t + sqrt_acc(FMA(t, t, t + t)));
}
/* atanh(a) = log1p(2a / (1 - a)) / 2; below 1/2 as 2a + 2a * a / (1 - a), so that the rounding of 1 - a stays in the
 * small term; 1 - a is exact from 1/2 up */
INL float atanh_p(float x) {
  float a = FABS(x), r;
  if (!(a < 1.0f)) return a == 1.0f ? copysignf_(INF, x) : QNAN;
  float d = 1.0f - a;
  if (a < 0.5f) { float t = a + a; r = 0.5f * log1p_acc(FMA(t, div_acc(a, d), t)); }
  else r = 0.5f * log1p_acc(div_acc(a + a, d));
  return copysignf_(r, x);
}

/* ================= half helpers ================= */
/* rsqrt rounded to half correctly: the float CR value rounded to half, then the half midpoints tested exactly (x has
 * 11 bits, a half midpoint m has 12: m^2 is exact in float and x*m^2 - 1 has one rounding in FFMA) */
INL float rsqrt_h(float x) {
  float y = rsqrt_cr(x);
  if (!(x >= 0x1p-14f && x < INF)) return y;
  float z = mm_half(y);
  uint32_t zb = bits(z);
  float uz = fbits(zb & 0x7f800000u) * 0x1p-10f;               /* ulp of a normal half at z */
  int p2 = (zb & 0x7fffffu) == 0;
  float mu = z + 0.5f * uz, md = z - (p2 ? 0.25f : 0.5f) * uz;
  if (FMA(x, mu * mu, -1.0f) < 0.0f) z = z + uz;              /* true value above the upper midpoint */
  else if (FMA(x, md * md, -1.0f) > 0.0f) z = z - (p2 ? 0.5f : 1.0f) * uz;
  return z;
}

/* fmod, exact (Metal: 0 ulp). NVIDIA lowers frem to |x| - floor(|x| * MUFU.RCP(|y|)) * |y|, which is wrong once the
 * quotient has more bits than the reciprocal or sits next to an integer. Integer long division of the significands,
 * 8 quotient bits per step (32-bit remainders); at most 32 steps for the widest exponent gap. FTZ: subnormal x is
 * zero, subnormal y is zero (NaN result). */
INL float fmod_p(float x, float y) {
  uint32_t ux = bits(x) & 0x7fffffffu, uy = bits(y) & 0x7fffffffu, sx = bits(x) & 0x80000000u;
  if (ux >= 0x7f800000u || uy > 0x7f800000u || uy < 0x00800000u) return QNAN;
  if (ux < 0x00800000u) return fbits(sx);
  if (ux < uy) return x;
  int ex = (int)(ux >> 23), ey = (int)(uy >> 23), d = ex - ey;
  uint32_t mx = (ux & 0x7fffffu) | 0x800000u, my = (uy & 0x7fffffu) | 0x800000u;
  mx = mx % my;
  while (d > 0) {
    int k = d < 8 ? d : 8;
    mx = (mx << k) % my;
    d -= k;
  }
  return copysignf_(scale2((float)mx, ey - 150), x);
}

/* fma for half operands (widened to float): a*b is exact in float (11 x 11 bits, >= 2^-48 stays normal), TwoSum gives
 * the exact error of p + c, and the sum is returned rounded to odd, which the final rounding to half (24 >= 11 + 2 bits)
 * turns into the correctly rounded half fma. Rounding the float fma to half directly rounds twice. */
INL float fma_h(float a, float b, float c) {
  float p = a * b, s = p + c;
  if (!(FABS(s) < 0x1p17f)) return s;
  float bb = s - p, e = (p - (s - bb)) + (c - bb);
  if (e != 0.0f && (bits(s) & 1u) == 0) s = fbits(bits(s) + (((e > 0.0f) == (s > 0.0f)) ? 1u : (uint32_t)-1));
  return s;
}

/* ================= exported interface (air2nvvm calls these, then inlines them) ================= */
#define F1(n, e) MM_API float __mm_##n(float x) { return e; }
#define F2(n, e) MM_API float __mm_##n(float x, float y) { return e; }
F2(div_p, div_cr(x, y))
F1(recip_p, div_cr(1.0f, x))
F1(sqrt_p, sqrt_cr(x))
F1(rsqrt_p, rsqrt_cr(x))
F1(rsqrt_f, mm_rsq(x))
F1(rsqrt_h, rsqrt_h(x))
F2(fmod_p, fmod_p(x, y))
MM_API float __mm_fma_h(float a, float b, float c) { return fma_h(a, b, c); }
F1(sin_p, sin_p(x))
typedef float mm_float2 __attribute__((ext_vector_type(2)));
/* sin and cos of the same argument (air2nvvm fuses the pair): one reduction, both polynomials */
MM_API mm_float2 __mm_sincos_p(float x) {
  mm_float2 r;
  int q; float t = trig_reduce(x, &q);
  float s = sin_core(t), c = cos_core(t);
  float sv = (q & 1) ? c : s, cv = (q & 1) ? s : c;
  r.x = x == 0.0f ? x : ((q & 2) ? -sv : sv);                 /* sin(-0) = -0 */
  r.y = ((q + 1) & 2) ? -cv : cv;
  return r;
}
F1(cos_p, cos_p(x))
F1(tan_p, tan_p(x))
F1(exp_p, exp_p(x))
F1(exp2_p, exp2_p(x))
F1(exp10_p, exp10_p(x))
F1(log_p, log_p(x))
F1(log2_p, log2_p(x))
F1(log2_f, log2_p(x))   /* fast mode: MUFU.LG2 alone misses 2 ulp just outside [0.5, 2] (u1: 5 of 524288) */
F1(log10_p, log10_p(x))
F2(pow_p, pow_p(x, y))
F2(powr_p, powr_p(x, y))
F1(atan_p, atan_p(x))
F2(atan2_p, atan2_p(x, y))
F1(asin_p, asin_p(x))
F1(acos_p, acos_p(x))
F1(sinh_p, sinh_p(x))
F1(sinpi_p, sinpi_p(x))
F1(cospi_p, cospi_p(x))
F1(tanpi_p, tanpi_p(x))
F1(asinh_p, asinh_p(x))
F1(acosh_p, acosh_p(x))
F1(atanh_p, atanh_p(x))
F1(cosh_p, cosh_p(x))
F1(tanh_p, tanh_p(x))
