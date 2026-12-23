/* nvxnu_dma_fill: one walker call per segment, every page filled. */
#include <stdio.h>
#include "nvxnu_dma_fill.h"

static unsigned calls;
/* pages 0..4095 contiguous at 1 GiB, 4096..4098 at 8 GiB */
static int walk(void *ctx, unsigned long long off, unsigned long long *addr, unsigned long long *len)
{
    const unsigned long long p = off / 4096;
    calls++;
    if (ctx) return 1;
    if (p < 4096) { *addr = (1ull << 30) + off; *len = (4096 - p) * 4096; }
    else { *addr = (8ull << 30) + (p - 4096) * 4096; *len = (4099 - p) * 4096; }
    return 0;
}

int main(void)
{
    static unsigned long long bus[4099];
    int bad = nvxnu_dma_fill(walk, NULL, 4099, 4096, bus) != 0 || calls != 2;
    for (unsigned long long i = 0; i < 4099; i++)
        bad |= bus[i] != (i < 4096 ? (1ull << 30) + i * 4096 : (8ull << 30) + (i - 4096) * 4096);
    bad |= nvxnu_dma_fill(walk, bus, 1, 4096, bus) == 0;
    printf("test_dma_fill: %s\n", bad ? "FAIL" : "PASS");
    return bad;
}
