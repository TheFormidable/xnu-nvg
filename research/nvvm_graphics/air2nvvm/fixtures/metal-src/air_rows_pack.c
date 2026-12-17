/* AIR-017 on the CPU: runs air2nvvm's NVVM of air_rows.ll's rowPack (made an x86 object by ulp/cpu_exec.py, only the
 * ABI glue replaced) and checks, word by word, against the formats' definitions:
 *   unpack rgb10a2: r, g, b = field / 1023, a = field / 3 (correctly rounded), and pack(unpack(w)) == w (low 32 bits)
 *   unpack rg11b10f: each field the small float it encodes (5-bit exponent, bias 15; 6 / 6 / 5-bit mantissa)
 *   unpack rgb9e5: m * 2^(e - 24)
 * usage: air_rows_pack <rowPack.o linked in>   (last line: "PACK PASS n" or "PACK FAIL n")
 * An analysis harness for the formulas, it never stands in for the GPU. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int64_t cpu_buf[31];
int32_t cpu_tid;
void rowPack(void);

static float smallf(uint32_t v, unsigned mb) {  /* unsigned float, 5-bit exponent, mb-bit mantissa */
  uint32_t e = v >> mb, m = v & ((1u << mb) - 1);
  if (e == 31) return m ? NAN : INFINITY;
  if (!e) return ldexpf((float)m, -14 - (int)mb);
  return ldexpf((float)((1u << mb) | m), (int)e - 15 - (int)mb);
}
static int same(float a, float b) { return (isnan(a) && isnan(b)) || (!memcmp(&a, &b, 4)); }

int main(void) {
  static uint32_t w[1]; static float o[12];
  cpu_buf[0] = (int64_t)(intptr_t)w; cpu_buf[1] = (int64_t)(intptr_t)o;
  unsigned long long n = 0, bad = 0;
  for (uint64_t k = 0; k < (1ull << 32) + 8; k += k < 8 ? 1 : 509) {
    uint32_t x = k < 8 ? (uint32_t[]){0, 0xffffffffu, 0x3ff, 0xc0000000u, 0x7c0u, 0xffc00000u, 0xf8000000u, 0x07ffffffu}[k] : (uint32_t)k;
    w[0] = x; cpu_tid = 0; rowPack(); n++;
    float ref[11];
    for (int c = 0; c < 3; c++) ref[c] = (float)((x >> (10 * c)) & 1023) / 1023.0f;
    ref[3] = (float)(x >> 30) / 3.0f;
    ref[4] = smallf(x & 0x7ff, 6); ref[5] = smallf((x >> 11) & 0x7ff, 6); ref[6] = smallf(x >> 22, 5);
    for (int c = 0; c < 3; c++) ref[7 + c] = ldexpf((float)((x >> (9 * c)) & 511), (int)(x >> 27) - 24);
    ref[10] = ref[6];
    int ok = w[0] == x;
    for (int c = 0; c < 11; c++) ok &= same(o[c], ref[c]);
    if (!ok && bad++ < 5)
      printf("word %08x: pack %08x; got %g %g %g %g | %g %g %g | %g %g %g | %g\n", x, w[0], o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7], o[8], o[9], o[10]);
  }
  printf(bad ? "PACK FAIL %llu of %llu\n" : "PACK PASS %llu\n", bad ? bad : n, n);
  return bad != 0;
}
