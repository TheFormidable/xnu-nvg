/* host test of nvxnu_bar1_auto.h: _CRS windows, window choice, slot choice. */
#include <stdio.h>
#include <string.h>
#include "nvxnu_bar1_auto.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned put_qword(uint8_t *b, uint8_t type, uint64_t mn, uint64_t mx)
{
    int j;
    memset(b, 0, 46);
    b[0] = 0x8a; b[1] = 43; b[2] = 0; b[3] = type;
    for (j = 0; j < 8; j++) { b[3 + 11 + j] = (uint8_t)(mn >> (8 * j)); b[3 + 19 + j] = (uint8_t)(mx >> (8 * j)); }
    b[3 + 35] = (uint8_t)(mx - mn + 1);
    return 46;
}
static unsigned put_dword(uint8_t *b, uint32_t mn, uint32_t mx)
{
    int j;
    memset(b, 0, 26);
    b[0] = 0x87; b[1] = 23;
    for (j = 0; j < 4; j++) { b[3 + 7 + j] = (uint8_t)(mn >> (8 * j)); b[3 + 11 + j] = (uint8_t)(mx >> (8 * j)); }
    return 26;
}

static uint64_t busy_base[4], busy_len[4];
static int busy(void *ctx, uint64_t base, uint64_t len)
{
    int i, n = 0;
    (void)ctx;
    for (i = 0; i < 4; i++)
        if (busy_len[i] && busy_base[i] < base + len && base < busy_base[i] + busy_len[i]) n++;
    return n;
}
static int busy_err(void *ctx, uint64_t base, uint64_t len) { (void)ctx; (void)base; (void)len; return -1; }

int main(void)
{
    uint64_t len = 0;
    uint8_t crs[512];
    unsigned n = 0, k;
    struct nvxnu_win ws[8], w;
    uint64_t base = 0;
    const uint64_t G = 1ull << 30, S8 = 8 * G, B3 = 32ull << 20;

    /* a Ryzen-like _CRS: bus number word (0x88), I/O ranges (small 0x47), a DWord below 4 GiB, a QWord I/O,
     * a small QWord, a large QWord, end tag */
    crs[n++] = 0x88; crs[n++] = 13; crs[n++] = 0; memset(crs + n, 0, 13); n += 13;
    crs[n++] = 0x47; memset(crs + n, 0, 7); n += 7;
    n += put_dword(crs + n, 0xa0000, 0xbffff);
    n += put_dword(crs + n, 0xe0000000, 0xfebfffff);
    n += put_qword(crs + n, 1, 0x1000, 0xffff);                       /* I/O: skipped */
    n += put_qword(crs + n, 0, 0x7c00000000ull, 0x7cffffffffull);      /* 4 GiB */
    n += put_qword(crs + n, 0, 0x10000000000ull, 0xfcffffffffffull);   /* the big one, past 48 bits clip */
    crs[n++] = 0x79; crs[n++] = 0;
    k = nvxnu_crs_mem_windows(crs, n, ws, 8);
    CHECK(k == 4);
    CHECK(ws[0].min == 0xa0000 && ws[1].max == 0xfebfffff);
    CHECK(ws[2].min == 0x7c00000000ull && ws[3].max == 0xfcffffffffffull);
    /* the walk stops at the end tag: what follows is not read */
    CHECK(nvxnu_crs_mem_windows(crs, n + 46, ws, 8) == 4);
    /* a truncated template keeps what was found before the bad item */
    CHECK(nvxnu_crs_mem_windows(crs, n - 30, ws, 8) == 3);
    CHECK(nvxnu_crs_mem_windows(NULL, 10, ws, 8) == 0);
    CHECK(nvxnu_crs_mem_windows(crs, n, ws, 2) == 2);

    k = nvxnu_crs_mem_windows(crs, n, ws, 8);
    /* 48-bit CPU: the big window wins, clipped to 2^48-1 and to IOKit's page limit (2^44 - 4097 + ...) */
    CHECK(nvxnu_bar_addr_max(48) == (0xffffffffull << 12) - 1);
    CHECK(nvxnu_bar_addr_max(40) == (1ull << 40) - 1);
    CHECK(nvxnu_bar_addr_max(0) == (1ull << 39) - 1);
    CHECK(nvxnu_bar1_pick_window(ws, k, 48, &w) == 1);
    CHECK(w.min == 0x10000000000ull && w.max == (0xffffffffull << 12) - 1);
    /* 39-bit CPU: the big window starts above the reach -> the 4 GiB one */
    CHECK(nvxnu_bar1_pick_window(ws, k, 39, &w) == 1);
    CHECK(w.min == 0x7c00000000ull && w.max == 0x7cffffffffull);
    /* only windows below 4 GiB: none */
    CHECK(nvxnu_bar1_pick_window(ws, 2, 48, &w) == 0);

    /* slot: 8 GiB BAR1 + 32 MiB BAR3 in the 4 GiB window does not fit */
    w.min = 0x7c00000000ull; w.max = 0x7cffffffffull;
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy, NULL, &base) == 0);
    /* in a 64 GiB window from 448 GiB: top slot, 8 GiB-aligned, leaving room for BAR3 */
    w.min = 0x7000000000ull; w.max = 0x7fffffffffull;
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy, NULL, &base) == 1);
    CHECK(base == 0x7c00000000ull && (base & (S8 - 1)) == 0 && base + S8 + B3 - 1 <= w.max);
    /* the top slot is busy (an NVMe BAR there): one down */
    busy_base[0] = 0x7d00000000ull; busy_len[0] = 0x4000;
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy, NULL, &base) == 1 && base == 0x7a00000000ull);
    /* everything busy: nothing */
    busy_base[1] = 0x7000000000ull; busy_len[1] = 0x1000000000ull;
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy, NULL, &base) == 0);
    memset(busy_len, 0, sizeof busy_len);
    /* a check that cannot run counts as busy */
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy_err, NULL, &base) == 0);
    /* bad sizes */
    CHECK(nvxnu_bar1_pick_slot(&w, 3 * G, 3 * G, busy, NULL, &base) == 0);
    CHECK(nvxnu_bar1_pick_slot(&w, S8, G, busy, NULL, &base) == 0);
    CHECK(nvxnu_bar1_pick_slot(&w, 0, G, busy, NULL, &base) == 0);
    /* never below the window */
    w.min = 0x7c00000001ull;
    CHECK(nvxnu_bar1_pick_slot(&w, S8, S8 + B3, busy, NULL, &base) == 0);

    /* the range a console may sit in while BAR1 moves: the old BAR1, or, when macOS left BAR1 without an address
     * (Resizable BAR on in the firmware), the 8 GiB at the place BAR1 is going to */
    nvxnu_bar1_console_range(0x840000000ull, 256ull << 20, 0x7c00000000ull, &base, &len);
    CHECK(base == 0x840000000ull && len == 256ull << 20);
    nvxnu_bar1_console_range(0, 0, 0x7c00000000ull, &base, &len);
    CHECK(base == 0x7c00000000ull && len == S8);

    /* the size: grow to the largest offered up to 8 GiB, shrink above it, move a full-size small one off the console */
    CHECK(nvxnu_bar1_target(64ull << 20, 0x3fc0u, 1) == S8);                       /* RTX 5050, firmware at 64 MiB */
    CHECK(nvxnu_bar1_target(0, 0x3fc0u, 0) == S8);                                 /* no address from macOS */
    CHECK(nvxnu_bar1_target(S8, 0x3fc0u, 1) == 0);                                 /* already there */
    CHECK(nvxnu_bar1_target(16 * G, 0x7fc0u, 0) == S8 && nvxnu_bar1_target(32 * G, 0xffc0u, 1) == S8);
    CHECK(nvxnu_bar1_target(256ull << 20, 0xffc0u, 0) == S8);                      /* 24 GiB card, ReBAR off */
    CHECK(nvxnu_bar1_target(16 * G, 0x4000u, 1) == 0);                             /* 8 GiB not offered */
    CHECK(nvxnu_bar1_target(64ull << 20, 0x1c0u, 0) == 256ull << 20);              /* Turing at 64 MiB */
    CHECK(nvxnu_bar1_target(256ull << 20, 0x1c0u, 1) == 256ull << 20);             /* Turing over the console: moves */
    CHECK(nvxnu_bar1_target(256ull << 20, 0x1c0u, 0) == 0);                        /* not over it: stays */
    CHECK(nvxnu_bar1_target(4 * G, 0x1fc0u, 1) == 0 && nvxnu_bar1_target(64ull << 20, 0, 1) == 0);
    CHECK(nvxnu_bar1_settle_ms(0x2184) == 10000 && nvxnu_bar1_settle_ms(0x1e84) == 10000 && nvxnu_bar1_settle_ms(0x1f82) == 10000);
    CHECK(nvxnu_bar1_settle_ms(0x2504) == 500 && nvxnu_bar1_settle_ms(0x2882) == 500 && nvxnu_bar1_settle_ms(0x2d83) == 500 &&
          nvxnu_bar1_settle_ms(0x2080) == 500);

    printf("test_bar1_auto: %d/%d checks\n", checks - fails, checks);
    return fails != 0;
}
