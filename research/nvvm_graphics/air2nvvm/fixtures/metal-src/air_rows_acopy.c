/* AIR-011 on the CPU: runs air2nvvm's NVVM of air_rows.ll's rowAsyncCopy (an x86 object by ulp/cpu_exec.py, only the
 * ABI glue replaced; a lane is cpu_tid & 31, the ballot of true all 32 lanes) for the 64 threads of the threadgroup
 * twice: the first pass makes the 32 lanes' shares of the copies, the second reads the threadgroup array back whole.
 * Checks against the copies' definitions: 1d 16 floats; 2d an 8x4 tile from a 6x3 one at offset (1, 0), clamp to
 * zero; 2d a 4x4 tile from a 3x2 one, clamp to edge; a null event is null, a copy's is not.
 * usage: air_rows_acopy      (last line: "ACOPY PASS" or "ACOPY FAIL n")
 * An analysis harness for the formulas, it never stands in for the GPU. */
#include <stdint.h>
#include <stdio.h>

int64_t cpu_buf[31];
int32_t cpu_tid;
void rowAsyncCopy(void);

int main(void) {
  static float out[65], src[100];
  for (int i = 0; i < 100; i++) src[i] = 1000 + i;
  cpu_buf[0] = (int64_t)(intptr_t)out; cpu_buf[1] = (int64_t)(intptr_t)src;
  for (int pass = 0; pass < 2; pass++)
    for (int t = 0; t < 64; t++) { cpu_tid = t; rowAsyncCopy(); }
  float ref[65];
  for (int i = 0; i < 16; i++) ref[i] = src[i];
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 8; x++) { int sx = x + 1, sy = y; ref[16 + y * 8 + x] = sx < 6 && sy < 3 ? src[sy * 10 + sx] : 0; }
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++) { int sx = x < 3 ? x : 2, sy = y < 2 ? y : 1; ref[48 + y * 4 + x] = src[sy * 10 + sx]; }
  ref[64] = 1;   /* is_null(null) + is_null(copy event) = 1 + 0 */
  int bad = 0;
  for (int i = 0; i < 65; i++)
    if (out[i] != ref[i] && bad++ < 5) printf("element %d: %g, want %g\n", i, out[i], ref[i]);
  printf(bad ? "ACOPY FAIL %d\n" : "ACOPY PASS\n", bad);
  return bad != 0;
}
