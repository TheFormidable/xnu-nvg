/* AIR-018 on the CPU: runs air2nvvm's NVVM of air_rows.ll's rowBf16 (made an x86 object by ulp/cpu_exec.py, only the
 * ABI glue replaced) and checks each conversion against an independent reference: the bfloat nearest to the exact
 * value (ties to even mantissa), found from the double value (exact for float and int32) with frexp/ldexp.
 *   float -> bf16, bf16 -> float, int32 / uint32 -> bf16, bf16 -> int32 (saturating, NaN 0), bf16 -> half (RNE),
 *   float2 -> bf16x2
 * usage: air_rows_bf16      (last line: "BF16 PASS n" or "BF16 FAIL n of m")
 * An analysis harness for the formulas, it never stands in for the GPU. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int64_t cpu_buf[31];
int32_t cpu_tid;
void rowBf16(void);

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bf2f(uint16_t b) { uint32_t u = (uint32_t)b << 16; float f; memcpy(&f, &u, 4); return f; }
static uint16_t ref_bf(double d) {   /* nearest bfloat to d (finite d, or inf / nan) */
  if (isnan(d)) return 0x7fc0;
  uint16_t s = signbit(d) ? 0x8000 : 0; d = fabs(d);
  if (d == 0) return s;
  if (isinf(d)) return s | 0x7f80;
  int e; frexp(d, &e);                         /* d in [2^(e-1), 2^e) */
  int q = e - 1 < -126 ? -126 - 7 : e - 1 - 7; /* the bfloat ulp at d: 2^q (subnormals: 2^-133) */
  double lo = ldexp(floor(ldexp(d, -q)), q), hi = lo + ldexp(1, q);
  double m = ldexp(lo, -q);                    /* lo's integer significand */
  double r = d - lo < hi - d ? lo : d - lo > hi - d ? hi : (fmod(m, 2) == 0 ? lo : hi);
  if (r >= 0x1p128) return s | 0x7f80;
  return s | (uint16_t)(fbits((float)r) >> 16);
}

int main(void) {
  static float in[1]; static uint32_t o[7];
  cpu_buf[0] = (int64_t)(intptr_t)in; cpu_buf[1] = (int64_t)(intptr_t)o;
  unsigned long long n = 0, bad = 0;
  static const uint32_t edge[] = {0, 0x80000000u, 0x7f800000u, 0xff800000u, 0x7fc00000u, 0x7f800001u, 0xffffffffu, 0x1,
                                  0x007fffffu, 0x7f7fffffu, 0x7f7f8000u, 0x3f808000u, 0x3f818000u, 0x3f808001u, 0x80000001u,
                                  0x7fffffffu, 0x01000080u, 0x00008000u, 0x4f000000u, 0xcf000000u};
  const unsigned ne = sizeof edge / sizeof *edge;
  for (uint64_t k = 0; k < (1ull << 32) + ne; k += k < ne ? 1 : 251) {
    uint32_t x = k < ne ? edge[k] : (uint32_t)(k - ne);
    memcpy(in, &x, 4); cpu_tid = 0; rowBf16(); n++;
    float xf = in[0];
    uint16_t b = ref_bf(xf);
    uint32_t r[7];
    r[0] = b;
    r[1] = isnan(xf) ? o[1] : fbits(bf2f(b));                  /* any NaN back is a NaN: checked below */
    r[2] = ref_bf((double)(int32_t)x);
    r[3] = ref_bf((double)x);
    float bv = bf2f(b);
    r[4] = isnan(bv) ? 0 : bv >= 0x1p31 ? 0x7fffffff : bv < -0x1p31 ? 0x80000000u : (uint32_t)(int32_t)bv;
    _Float16 h = (_Float16)bv; uint16_t hb; memcpy(&hb, &h, 2); r[5] = hb;
    r[6] = b;
    int ok = 1;
    for (int c = 0; c < 7; c++) {
      if ((c == 0 || c == 6) && isnan(xf)) ok &= (o[c] & 0x7f80) == 0x7f80 && (o[c] & 0x7f) && (o[c] & 0x8000) == (x >> 16 & 0x8000);
      else if (c == 1 && isnan(xf)) ok &= isnan(bf2f((uint16_t)(o[0]))) && o[1] == o[0] << 16;
      else if (c == 5 && isnan(xf)) ok &= (o[5] & 0x7c00) == 0x7c00 && (o[5] & 0x3ff);
      else ok &= o[c] == r[c];
    }
    if (!ok && bad++ < 5)
      printf("x %08x: got %04x %08x %04x %04x %d %04x %04x  want %04x %08x %04x %04x %d %04x %04x\n", x, o[0], o[1], o[2], o[3],
             (int)o[4], o[5], o[6], r[0], r[1], r[2], r[3], (int)r[4], r[5], r[6]);
  }
  printf(bad ? "BF16 FAIL %llu of %llu\n" : "BF16 PASS %llu\n", bad ? bad : n, n);
  return bad != 0;
}
