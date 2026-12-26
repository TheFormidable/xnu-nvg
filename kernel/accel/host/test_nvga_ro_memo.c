// The memo of surfaces whose pages could not be wired for writing (kext/nvga_ro_memo.h).
#include <stdio.h>
#include "nvga_ro_memo.h"

// XNU: a wiring inside a read-only one cannot ask for writing
struct fake_md { int writable, wired_read_only, refusals; };
static int fake_wire(void *p, int dir)
{
    struct fake_md *md = p;
    if (dir == 3 && (!md->writable || md->wired_read_only)) { md->refusals++; return 1; }
    return 0;
}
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
    /* the copy's wiring: read and write, so the host registration inside it succeeds */
    static struct nvga_ro_memo w;
    int dir = 0;
    struct fake_md rw = { 1, 0, 0 }, ro = { 0, 0, 0 };
    CHECK(!nvga_wire_for_copy(&w, 7, 100, fake_wire, &rw, 3, 2, &dir) && dir == 3 && !rw.refusals);
    /* read-only memory: the copy's own direction, and writing is asked once per period */
    CHECK(!nvga_wire_for_copy(&w, 8, 100, fake_wire, &ro, 3, 2, &dir) && dir == 2 && ro.refusals == 1);
    CHECK(!nvga_wire_for_copy(&w, 8, 101, fake_wire, &ro, 3, 2, &dir) && dir == 2 && ro.refusals == 1);
    printf("nvga_ro_memo: ok\n");
    return 0;
}
