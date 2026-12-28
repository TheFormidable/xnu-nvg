/* SPDX-License-Identifier: GPL-3.0-only
 * test_nvggl.sh: stands in for AppleMetalOpenGLRenderer. The entry points the test calls have more arguments than
 * registers (stack words), vector arguments and pointer outputs, so a forwarder that dropped or reordered anything shows.
 * Every other exported name comes from fake_rest.c (generated), except gldTestObject, left out on purpose. */
#include <stdint.h>
#include <string.h>
static int filler(void) { return 7; }
int gldCreateContext(uint64_t *out, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t s0,
                     uint64_t s1)
{
    out[0] = a1 + a2 + a3 + a4 + a5 + s0 + s1;
    out[1] = (uint64_t)(uintptr_t) filler;
    return (int)(s1 - s0);
}
void gldPopulateContextDispatch(uint64_t ctx, void (**table)(void), unsigned n)
{
    (void) ctx;
    for (unsigned i = 0; i < n; i++)
        table[i] = (void (*)(void)) filler;
}
double gldGetVersion(double x, int *a, double y, int *b, double z, int *c, double w, int *d, double v8, double v9)
{
    *a = 1, *b = 2, *c = 3, *d = 4;
    return x + 2 * y + 3 * z + 4 * w + 5 * v8 + 6 * v9;   /* v8, v9: past xmm7, on the stack */
}
uint64_t gldFlushContext(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t s0,
                         uint64_t s1, uint64_t s2)
{
    return a0 ^ (a1 << 1) ^ (a2 << 2) ^ (a3 << 3) ^ (a4 << 4) ^ (a5 << 5) ^ (s0 << 6) ^ (s1 << 7) ^ (s2 << 8);
}
struct big { uint64_t w[5]; };
uint64_t gldFlushQueue(struct big b, uint64_t tail)   /* a struct passed by value: in memory on the stack */
{
    return b.w[0] + b.w[1] * 3 + b.w[2] * 5 + b.w[3] * 7 + b.w[4] * 11 + tail * 13;
}
