/* Host test of nvgfb_hdr: EDID fixtures built by hand from CTA-861-G, no monitor needed. */
#include <stdio.h>
#include <string.h>
#include "nvgfb_hdr.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void base(uint8_t *e, int ext)
{
    static const uint8_t m[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    memset(e, 0, 128 * (unsigned)(ext + 1));
    memcpy(e, m, 8);
    e[126] = (uint8_t)ext;
}
/* a CTA extension with the given data blocks; returns its offset of the first DTD */
static void cta(uint8_t *x, const uint8_t *blocks, unsigned n)
{
    memset(x, 0, 128);
    x[0] = 0x02; x[1] = 3; x[2] = (uint8_t)(4 + n);
    memcpy(x + 4, blocks, n);
}

int main(void)
{
    uint8_t e[256];
    struct nvgfb_hdr_caps c;
    struct nvgfb_hdr_meta m;
    char t[160];

    /* an HDR10 + HLG panel: HDR block (ext tag 6, 6 payload bytes), colorimetry (ext tag 5) with BT.2020 RGB */
    {
        const uint8_t b[] = {
            (7u << 5) | 6, 6, 0x0f, 0x01, 0x60, 0x50, 0x30,         /* SDR|HDRgamma|PQ|HLG, type1, 400, 320, min 0x30 */
            (7u << 5) | 3, 5, 0xe0, 0x00,                            /* BT.2020 cYCC, YCC, RGB */
            (3u << 5) | 0                                            /* an audio block of length 0: skipped */
        };
        base(e, 1); cta(e + 128, b, sizeof b);
    }
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 1);
    CHECK(c.present && c.type1 && c.bt2020);
    CHECK(c.eotf == (NVGFB_HDR_EOTF_SDR | NVGFB_HDR_EOTF_HDRG | NVGFB_HDR_EOTF_PQ | NVGFB_HDR_EOTF_HLG));
    /* 0x60 = 96 -> 50 * 2^3 = 400 cd/m2; 0x50 = 80 -> 50 * 2^2.5 = 282.8 */
    CHECK(c.max_milli == 400000u);
    CHECK(c.avg_milli > 282000u && c.avg_milli < 283000u);
    CHECK(c.min_milli > 0 && c.min_milli < 3000u);                    /* 400 * (48/255)^2 / 100 = 0.1417 */
    CHECK(c.min_milli == (uint32_t)(400000ull * 48 * 48 / (255ull * 255 * 100)));
    CHECK(nvgfb_hdr_pick(&c, "pq") == NVGFB_HDR_EOTF_PQ);
    CHECK(nvgfb_hdr_pick(&c, "hlg") == NVGFB_HDR_EOTF_HLG);
    CHECK(nvgfb_hdr_pick(&c, "sdr") == 0 && nvgfb_hdr_pick(&c, NULL) == 0 && nvgfb_hdr_pick(&c, "pqx") == 0);
    nvgfb_hdr_text(t, sizeof t, &c);
    CHECK(strstr(t, "HDR10") && strstr(t, "HLG") && strstr(t, "BT.2020") && strstr(t, "max 400"));
    nvgfb_hdr_meta(&c, &m);
    CHECK(m.max_lum == 400 && m.max_cll == 400 && m.max_fall == 282);
    CHECK(m.prim_x[0] == 35400 && m.prim_y[1] == 39850 && m.white_x == 15635 && m.white_y == 16450);
    CHECK(m.min_lum == c.min_milli * 10u);

    /* a PQ-only panel with no luminance bytes */
    {
        const uint8_t b[] = { (7u << 5) | 3, 6, 0x05, 0x01 };
        base(e, 1); cta(e + 128, b, sizeof b);
    }
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 1 && c.present && c.max_milli == 0 && !c.bt2020);
    CHECK(nvgfb_hdr_pick(&c, "pq") == NVGFB_HDR_EOTF_PQ && nvgfb_hdr_pick(&c, "hlg") == 0);
    nvgfb_hdr_meta(&c, &m);
    CHECK(m.max_lum == 1000 && m.min_lum == 50 && m.max_fall == 1000);   /* the documented fallback */

    /* HDR block without descriptor type 1: HDR is not offered */
    {
        const uint8_t b[] = { (7u << 5) | 3, 6, 0x04, 0x00 };
        base(e, 1); cta(e + 128, b, sizeof b);
    }
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 1 && c.present && !c.type1 && nvgfb_hdr_pick(&c, "pq") == 0);

    /* no extension, wrong extension tag, truncated block, and bad input */
    base(e, 0);
    CHECK(nvgfb_hdr_parse(e, 128, &c) == 1 && !c.present);
    nvgfb_hdr_text(t, sizeof t, &c);
    CHECK(!strcmp(t, "none"));
    {
        const uint8_t b[] = { (7u << 5) | 3, 6, 0x04, 0x01 };
        base(e, 1); cta(e + 128, b, sizeof b); e[128] = 0x70;          /* not a CTA-861 extension */
    }
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 1 && !c.present);
    {
        const uint8_t b[] = { (7u << 5) | 20, 6, 0x04, 0x01 };         /* claims 20 bytes, area holds 3 */
        base(e, 1); cta(e + 128, b, sizeof b);
    }
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 1 && !c.present);
    CHECK(nvgfb_hdr_parse(NULL, 256, &c) == 0 && !c.present);
    CHECK(nvgfb_hdr_parse(e, 100, &c) == 0);
    CHECK(nvgfb_hdr_parse(e, 130, &c) == 0);
    e[0] = 1;
    CHECK(nvgfb_hdr_parse(e, 256, &c) == 0);
    CHECK(nvgfb_hdr_parse(e, 256, NULL) == 0);

    /* luminance codes against CTA-861-G: 0 = unspecified, 32 = 100, 64 = 200, 255 = about 12500 */
    CHECK(nvgfb_hdr_max_milli(0) == 0 && nvgfb_hdr_max_milli(32) == 100000u && nvgfb_hdr_max_milli(64) == 200000u);
    CHECK(nvgfb_hdr_max_milli(255) > 12300000u && nvgfb_hdr_max_milli(255) < 12600000u);
    CHECK(nvgfb_hdr_max_milli(1) > 50000u && nvgfb_hdr_max_milli(1) < 51200u);
    CHECK(nvgfb_hdr_min_milli(0, 1000) == 0 && nvgfb_hdr_min_milli(5, 0) == 0);

    printf("nvgfb_hdr: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
