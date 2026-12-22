// The memo of surfaces whose pages could not be wired for writing (kext/nvga_ro_memo.h).
#include <stdio.h>
#include "nvga_ro_memo.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d\n", __LINE__); return 1; } } while (0)
int main(void)
{
    static struct nvga_ro_memo m;
    CHECK(!nvga_ro_memo_has(&m, 5, 100));
    CHECK(nvga_ro_memo_add(&m, 5, 100));                     /* first refusal of this surface: log it */
    CHECK(nvga_ro_memo_has(&m, 5, 101));                     /* not asked again */
    CHECK(!nvga_ro_memo_has(&m, 6, 101));
    CHECK(!nvga_ro_memo_has(&m, 5, 100 + NVGA_RO_MEMO_NS));  /* asked again after the period */
    CHECK(!nvga_ro_memo_add(&m, 5, 100 + NVGA_RO_MEMO_NS));  /* refused again: already logged */
    nvga_ro_memo_forget(&m, 5);                              /* a page-off wired it writable */
    CHECK(!nvga_ro_memo_has(&m, 5, 101 + NVGA_RO_MEMO_NS));
    for (uint64_t c = 1; c <= NVGA_RO_MEMO_SLOTS + 1; c++)   /* full: the oldest entry goes */
        CHECK(nvga_ro_memo_add(&m, c * 16, 200 + c));
    CHECK(!nvga_ro_memo_has(&m, 16, 300));
    CHECK(nvga_ro_memo_has(&m, (NVGA_RO_MEMO_SLOTS + 1) * 16, 300));
    printf("nvga_ro_memo: ok\n");
    return 0;
}
