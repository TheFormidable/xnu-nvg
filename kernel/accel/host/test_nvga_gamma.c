/* host test of kext/nvga_gamma_core.c (NVGA 0.6.46, gamma through the display pipe) */
#include "nvga_gamma_core.h"
#include <stdio.h>
#include <string.h>
static int fails, runs;
#define T(c) do { runs++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static uint32_t fb(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
int main(void)
{
    uint8_t e[NVGA_AGDC_ENTRY_BYTES]; memset(e, 0, sizeof e);
    nvga_gamma_agdc_entry(e);
    T(rd64(e + 4) == 1); T(rd32(e + 0x10) == 0x200); T(rd32(e + 0x24) == fb(1.0f)); T(rd32(e + 0x20) == 0);
    T(rd64(e + 0x28) == 1024);
    T(nvga_gamma_q16(fb(1.0f)) == 65536); T(nvga_gamma_q16(fb(0.5f)) == 32768); T(nvga_gamma_q16(fb(-2.0f)) == -131072);
    T(nvga_gamma_q16(fb(0.0f)) == 0); T(nvga_gamma_q16(fb(1e-40f)) == 0); T(nvga_gamma_q16(0x7fc00000u) == 0);
    T(nvga_gamma_q16(fb(1e30f)) == INT32_MAX); T(nvga_gamma_q16(fb(-1e30f)) == INT32_MIN);
    T(nvga_gamma_q16(fb(0.25f)) == 16384); T(nvga_gamma_q16(fb(3.0f / 65536)) == 3);
    /* identity, 256 -> 1024 */
    static uint32_t t[256][3]; static uint16_t o[3 * 1024];
    for (int i = 0; i < 256; i++) t[i][0] = t[i][1] = t[i][2] = fb((float) i / 255.0f);
    T(nvga_gamma_to_u16(&t[0][0], 256, fb(0), fb(1), o, 1024) == 0);
    T(o[0] == 0 && o[1023] == 65535 && o[1024] == 0 && o[2047] == 65535 && o[3 * 1024 - 1] == 65535);
    int mono = 1, maxerr = 0;
    for (int i = 1; i < 1024; i++) mono &= o[i] >= o[i - 1];
    for (int i = 0; i < 1024; i++) { int ex = (int) (i * 65535.0 / 1023 + 0.5), d = o[i] - ex; if (d < 0) d = -d; if (d > maxerr) maxerr = d; }
    T(mono); T(maxerr <= 2);
    /* channels kept apart, clamping, other range */
    static uint32_t u[2][3]; u[0][0] = fb(0); u[1][0] = fb(1); u[0][1] = fb(1); u[1][1] = fb(0); u[0][2] = fb(-1); u[1][2] = fb(5);
    T(nvga_gamma_to_u16(&u[0][0], 2, fb(0), fb(1), o, 3) == 0);
    T(o[0] == 0 && o[2] == 65535 && o[3] == 65535 && o[5] == 0 && o[6] == 0 && o[8] == 65535);
    T(o[1] >= 32767 && o[1] <= 32768);
    u[0][0] = fb(0); u[1][0] = fb(2);
    T(nvga_gamma_to_u16(&u[0][0], 2, fb(0), fb(2), o, 3) == 0 && o[0] == 0 && o[2] == 65535);
    /* refused */
    T(nvga_gamma_to_u16(&u[0][0], 1, fb(0), fb(1), o, 3) == -1); T(nvga_gamma_to_u16(&u[0][0], 2, fb(1), fb(1), o, 3) == -1);
    T(nvga_gamma_to_u16(&u[0][0], 2, fb(0), fb(1), o, 1) == -1); T(nvga_gamma_to_u16(NULL, 2, fb(0), fb(1), o, 3) == -1);
    /* 4096 -> 1024 downsampling keeps the ends */
    static uint32_t w[4096][3];
    for (int i = 0; i < 4096; i++) w[i][0] = w[i][1] = w[i][2] = fb(1.0f - (float) i / 4095.0f);
    T(nvga_gamma_to_u16(&w[0][0], 4096, fb(0), fb(1), o, 1024) == 0 && o[0] == 65535 && o[1023] == 0);
    /* a dark table is reported dark */
    { uint16_t d[6] = { 0, 10, 0, 0x0fff, 0, 3 }; T(nvga_gamma_peak(d, 2) == 0x0fff); T(nvga_gamma_peak(d, 2) < NVGA_GAMMA_MIN_PEAK);
      T(nvga_gamma_peak(NULL, 2) == 0); }
    T(nvga_gamma_to_u16(&t[0][0], 256, fb(0), fb(1), o, 1024) == 0 && nvga_gamma_peak(o, 1024) == 65535);
    printf("test_nvga_gamma: %d/%d\n", runs - fails, runs);
    return fails != 0;
}
