// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvggl_extra: the stubs keep integer, vector and stack arguments across nvggl_extra_enter; the name table.
#include <stdio.h>
#include "../nvggl_extra.h"

void *nvggl_extra_fp[NVGGL_EXTRA_MAX];
extern char nvggl_extra_stubs[];
static int entered;
void nvggl_extra_enter(void) { entered++; __asm__ volatile("pxor %%xmm0,%%xmm0\n\tpxor %%xmm7,%%xmm7" ::: "xmm0", "xmm7"); }

typedef double (*fn)(long, long, long, long, long, long, long, long, double, double, double, double, double, double, double, double);
static double sum(long a, long b, long c, long d, long e, long f, long g, long h, double i, double j, double k, double l,
                  double m, double n, double o, double p)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l + 13 * m + 14 * n +
           15 * o + 16 * p;
}
int main(void)
{
    static struct nvggl_extra x;
    int fails = 0;
#define OK(c) do { if (!(c)) printf("FAIL %s\n", #c), fails++; } while (0)
    OK(nvggl_extra_add(&x, "glBufferStorage") == 0 && nvggl_extra_add(&x, "glBufferStorage") == 0);
    OK(nvggl_extra_add(&x, "glMultiDrawElementsIndirect") == 1 && nvggl_extra_find(&x, "glNope") == -1);
    OK(nvggl_extra_add(&x, "glNamedFramebufferTextureEXT") == -1 && nvggl_extra_add(&x, "glDebugMessageCallback") == -1);
    OK(nvggl_extra_add(&x, "glBlitNamedFramebuffer") == 2 && !nvggl_extra_refused("glNamedFramebufferDrawBuffer"));
    for (int slot = 0; slot < NVGGL_EXTRA_MAX; slot += NVGGL_EXTRA_MAX - 1) {
        nvggl_extra_fp[slot] = (void *) sum;
        const fn f = (fn) (void *) (nvggl_extra_stubs + 16 * slot);
        OK(f(1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 6, 7, 8) == sum(1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 6, 7, 8));
    }
    OK(entered == 2);
    printf("nvggl extra: %d fallos\n", fails);
    return fails != 0;
}
