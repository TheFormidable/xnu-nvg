/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of the display pipe's transaction record choice (kext/nvga_ps_slot.h). */
#include "nvga_ps_slot.h"
#include <stdio.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
enum { F = 0, Q = 1, D = 2, P = 3 };

int main(void)
{
    int stale = -1;
    { const uint32_t st[4] = { Q, F, D, F }; const uint64_t sq[4] = { 4, 0, 1, 0 };
      CHECK(nvga_ps_slot(st, sq, 4, F, D, &stale) == 1 && stale == 0); }          /* a free one first             */
    { const uint32_t st[4] = { D, P, D, Q }; const uint64_t sq[4] = { 7, 1, 5, 2 };
      CHECK(nvga_ps_slot(st, sq, 4, F, D, &stale) == 2 && stale == 1); }          /* none free: the oldest done   */
    { const uint32_t st[4] = { Q, P, Q, Q }; const uint64_t sq[4] = { 1, 2, 3, 4 };
      CHECK(nvga_ps_slot(st, sq, 4, F, D, &stale) == 4 && stale == 0); }          /* all in flight: none          */
    printf("nvga ps slot: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
