/* C-064 (AIR parts) on the CPU: runs air2nvvm's NVVM of air_rows.ll's rowTgScalar (an x86 object by ulp/cpu_exec.py,
 * only the ABI glue replaced, barriers as nothing) for the 16 threads twice: the first pass fills the threadgroup array,
 * the second reads it back whole. Thread i: tg.f[i] = in[i]; out[i] = (select(i < 8, &tg.f[i], &tg.f[i ^ 5]) ==
 * &tg.f[3] ? -1 : tg.f[i ^ 5]) + (&tg.f[i ^ 5] < &tg.v[2] ? 100 : 0).
 * usage: air_rows_tg      (last line: "TG PASS" or "TG FAIL n")
 * An analysis harness for the formulas, it never stands in for the GPU. */
#include <stdint.h>
#include <stdio.h>

int64_t cpu_buf[31];
int32_t cpu_tid;
void rowTgScalar(void);

int main(void) {
  static float d[16], in[16];
  for (int i = 0; i < 16; i++) in[i] = 10 + i;
  cpu_buf[0] = (int64_t)(intptr_t)d;
  int bad = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int t = 0; t < 16; t++) { d[t] = in[t]; cpu_tid = t; rowTgScalar(); }
  for (int i = 0; i < 16; i++) {
    int j = i ^ 5;
    float want = (i == 3 ? -1.0f : in[j]) + (j < 8 ? 100.0f : 0.0f);
    if (d[i] != want && bad++ < 5) printf("thread %d: %g, want %g\n", i, d[i], want);
  }
  printf(bad ? "TG FAIL %d\n" : "TG PASS\n", bad);
  return bad != 0;
}
