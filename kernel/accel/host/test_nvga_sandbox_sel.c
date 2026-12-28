// SPDX-License-Identifier: GPL-3.0-only
// Host test: every method number NVGMetal and libnvg_abi send to NVGAccelerator's user clients from Safari's GPU
// process is one WebKit's sandbox lets through (com.apple.WebKit.GPUProcess.sb: iokit-connection "IOAccelerator" with
// the message filter, the x86 list), and NVGA_SEL_HOLD_SANDBOX is the same call as NVGA_SEL_HOLD.
#include <stdint.h>
#include <stdio.h>
#include "nvga_abi.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const uint32_t allowed[] = { 0, 1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 20, 24, 28, 29, 30, 31, 39,
                                    40, 256, 257, 258, 261, 263, 264, 267 };
static int passes(uint32_t s)
{
    for (unsigned i = 0; i < sizeof allowed / sizeof *allowed; i++)
        if (allowed[i] == s) return 1;
    return 0;
}

int main(void)
{
    /* NVGA_UC_CONTROL, as NVGMTLPresent.m and nvrm_backend.c send them (the hold under its sandbox number) */
    const uint32_t nvga[] = { NVGA_SEL_CAPS, NVGA_SEL_SURF_GRANT, NVGA_SEL_SURF_DIRTY, NVGA_SEL_HOLD_SANDBOX,
                              NVGA_SEL_SURF_STATE, NVGA_SEL_SURF_EXPORT };
    for (unsigned i = 0; i < sizeof nvga / sizeof *nvga; i++) CHECK(passes(nvga[i]));
    CHECK(!passes(NVGA_SEL_HOLD));   /* why the second number exists */
    CHECK(nvga_sel_canonical(NVGA_SEL_HOLD_SANDBOX) == NVGA_SEL_HOLD);
    for (uint32_t s = 0; s < NVGA_SEL_COUNT; s++) CHECK(nvga_sel_canonical(s) == s);
    CHECK(NVGA_SEL_HOLD_SANDBOX >= NVGA_SEL_COUNT && NVGA_SEL_HOLD_SANDBOX > 0x102u);   /* past every selector and selftest */
    CHECK(NVGA_SEL_SURF_STATES != NVGA_SEL_HOLD_SANDBOX && nvga_sel_canonical(NVGA_SEL_SURF_STATES) == NVGA_SEL_SURF_STATES);
    /* XnuNvgRMT through NVGA's door (native/rmt_xnvg.c): caps 0, rm 1, index 2, event wait 264 (3 filtered), map 4, unmap 5 */
    const uint32_t rmt[] = { 0, 1, 2, 264, 4, 5 };
    for (unsigned i = 0; i < sizeof rmt / sizeof *rmt; i++) CHECK(passes(rmt[i]));
    printf("test_nvga_sandbox_sel: %s\n", failures ? "FAIL" : "ok");
    return failures != 0;
}
