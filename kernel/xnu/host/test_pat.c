/* Host test of nvxnu_pat.h. SPDX-License-Identifier: GPL-3.0-only */
#include "nvxnu_pat.h"
#include <stdio.h>
#include <string.h>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
int main(void)
{
    struct nvxnu_pat_verdict v;
    char buf[256];
    CHECK(nvxnu_pat_entry(NVXNU_PAT_STOCK, 6) == NVXNU_PAT_WC && nvxnu_pat_entry(NVXNU_PAT_STOCK, 0) == NVXNU_PAT_WB);
    CHECK(nvxnu_pat_entry(NVXNU_PAT_FIX_A, 6) == NVXNU_PAT_UCM && nvxnu_pat_entry(NVXNU_PAT_FIX_A, 2) == NVXNU_PAT_UCM);
    nvxnu_pat_decode(NVXNU_PAT_STOCK, 1, &v);
    CHECK(v.wc == NVXNU_PAT_IS_WC && v.pa6 == NVXNU_PAT_WC && !strcmp(v.table, "macOS's own"));
    nvxnu_pat_decode(NVXNU_PAT_FIX_A, 1, &v);
    CHECK(v.wc == NVXNU_PAT_NOT_WC && v.pa6 == NVXNU_PAT_UCM && !strcmp(v.table, "AMD fix-PAT (default)") && strstr(v.words, "uncached-minus"));
    nvxnu_pat_decode(NVXNU_PAT_FIX_B, 1, &v);
    CHECK(v.wc == NVXNU_PAT_BY_MTRR && v.pa6 == NVXNU_PAT_WB);
    nvxnu_pat_decode(NVXNU_PAT_RESET, 1, &v);
    CHECK(v.wc == NVXNU_PAT_NOT_WC && !strcmp(v.table, "the power-on table, entry 6 never set"));
    nvxnu_pat_decode(0x0000000000000000ull, 1, &v);                      /* all UC */
    CHECK(v.wc == NVXNU_PAT_NOT_WC && v.pa6 == NVXNU_PAT_UC && strstr(v.words, "one store at a time"));
    nvxnu_pat_decode(0x0004040404040404ull, 1, &v);                      /* entry 6 write-through */
    CHECK(v.wc == NVXNU_PAT_NOT_WC && v.pa6 == NVXNU_PAT_WT);
    nvxnu_pat_decode(0x0005040600070406ull, 1, &v);
    CHECK(v.wc == NVXNU_PAT_NOT_WC && v.pa6 == NVXNU_PAT_WP);
    nvxnu_pat_decode(NVXNU_PAT_STOCK, 0, &v);
    CHECK(v.wc == NVXNU_PAT_UNKNOWN && !strcmp(v.table, "not read"));
    nvxnu_pat_decode(0x0002040600070406ull, 1, &v);                      /* reserved encoding 2 */
    CHECK(v.wc == NVXNU_PAT_UNKNOWN && !strcmp(v.table, "unrecognised"));
    nvxnu_pat_decode(0x0807040600070406ull, 1, &v);                      /* reserved bit 3 of entry 7 */
    CHECK(v.wc == NVXNU_PAT_UNKNOWN);
    CHECK(nvxnu_pat_has_reserved(0x0003040600070406ull) && !nvxnu_pat_has_reserved(NVXNU_PAT_FIX_A));
    CHECK(nvxnu_pat_with_wc6(NVXNU_PAT_FIX_A) == 0x0001010600070106ull);
    CHECK(nvxnu_pat_with_wc6(NVXNU_PAT_FIX_B) == 0x0601060606060606ull);
    CHECK(nvxnu_pat_with_wc6(NVXNU_PAT_STOCK) == NVXNU_PAT_STOCK);        /* idempotent on a table that is right */
    CHECK(nvxnu_pat_with_wc6(0x00ff000000000000ull) == 0x0001000000000000ull);   /* the five reserved bits go too */
    CHECK(nvxnu_pat_fix_wanted(NVXNU_PAT_FIX_A, 1) == 1 && nvxnu_pat_fix_wanted(NVXNU_PAT_FIX_B, 1) == 1);
    CHECK(nvxnu_pat_fix_wanted(NVXNU_PAT_STOCK, 1) == 0);                 /* pat_init's own test: already WC */
    CHECK(nvxnu_pat_fix_wanted(NVXNU_PAT_FIX_A, 0) == 0);                 /* not read: nothing is written */
    CHECK(nvxnu_pat_fix_wanted(0x0003040600070406ull, 1) == 0);           /* reserved: left alone */
    CHECK(nvxnu_pat_fix_wanted(nvxnu_pat_with_wc6(NVXNU_PAT_FIX_A), 1) == 0);   /* after the fix, nothing more to do */
    nvxnu_pat_decode(NVXNU_PAT_FIX_A, 1, &v);
    CHECK(nvxnu_pat_text(buf, sizeof buf, NVXNU_PAT_FIX_A, NVXNU_PAT_FIX_A, 1, &v) > 40 &&
          strstr(buf, "entry 6 UC-") && strstr(buf, "entry 2 UC-"));
    CHECK(strstr(buf, "0x0007010600070106") != NULL);
    nvxnu_pat_decode(0, 0, &v);
    CHECK(nvxnu_pat_text(buf, sizeof buf, 0, 0, 0, &v) > 0 && strstr(buf, "entry 6 -"));
    printf("test_pat: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
