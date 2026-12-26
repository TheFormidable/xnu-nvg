/* NVGFramebuffer: HDR capability of the sink from its EDID (nvgfb_hdr.h). SPDX-License-Identifier: GPL-3.0-only */
#include "nvgfb_hdr.h"
#ifdef KERNEL
#include <sys/systm.h>
#else
#include <stdio.h>
#endif

static int is_base(const uint8_t *e)
{
    static const uint8_t magic[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    unsigned i;
    for (i = 0; i < 8; i++) if (e[i] != magic[i]) return 0;
    return 1;
}

/* 2^(k/32) for k in 0..31, times 1024 (rounded) */
static const uint16_t pow32[32] = {
    1024, 1047, 1070, 1094, 1117, 1142, 1167, 1193, 1218, 1245, 1272, 1300, 1328, 1357, 1387, 1417,
    1448, 1480, 1512, 1545, 1579, 1613, 1649, 1685, 1722, 1760, 1798, 1838, 1878, 1919, 1961, 2004
};

uint32_t nvgfb_hdr_max_milli(unsigned cv)
{
    uint64_t v;
    if (!cv) return 0;
    v = 50000ull * pow32[cv % 32] / 1024ull;      /* milli-nits */
    v <<= cv / 32;                                 /* times 2^(cv/32 integer part): cv <= 255 gives at most 2^7 */
    return v > 0xffffffffull ? 0xffffffffu : (uint32_t)v;
}

uint32_t nvgfb_hdr_min_milli(unsigned cv, uint32_t max_milli)
{
    uint64_t v;
    if (!cv || !max_milli) return 0;
    v = (uint64_t)max_milli * cv * cv / (255ull * 255ull * 100ull);
    return (uint32_t)v;
}

static void block(const uint8_t *b, unsigned n, struct nvgfb_hdr_caps *o)
{
    /* b[0] = extended tag, b[1..n-1] the payload; n counts the extended tag byte */
    if (b[0] == 6 && n >= 3) {                     /* HDR Static Metadata Data Block */
        o->present = 1;
        o->eotf = b[1] & 0xfu;
        o->type1 = (b[2] & 1u) != 0;
        if (n >= 4) o->max_milli = nvgfb_hdr_max_milli(b[3]);
        if (n >= 5) o->avg_milli = nvgfb_hdr_max_milli(b[4]);
        if (n >= 6) o->min_milli = nvgfb_hdr_min_milli(b[5], o->max_milli);
    } else if (b[0] == 5 && n >= 2) {              /* Colorimetry Data Block: bits 5..7 = BT.2020 cYCC, YCC, RGB */
        if (b[1] & 0xe0u) o->bt2020 = 1;
    }
}

int nvgfb_hdr_parse(const uint8_t *edid, uint32_t len, struct nvgfb_hdr_caps *out)
{
    uint32_t blk, nblk;
    unsigned i;
    uint8_t *z = (uint8_t *)out;

    if (!out) return 0;
    for (i = 0; i < sizeof *out; i++) z[i] = 0;
    if (!edid || len < 128 || len % 128u || !is_base(edid)) return 0;
    nblk = len / 128u;
    if (nblk > 8) nblk = 8;
    for (blk = 1; blk < nblk; blk++) {
        const uint8_t *e = edid + blk * 128u;
        unsigned dtd, pos;
        if (e[0] != 0x02 || e[1] < 3) continue;   /* a CTA-861 extension */
        dtd = e[2];                                /* offset of the first detailed timing = end of the data blocks */
        if (dtd < 4 || dtd > 127) continue;
        pos = 4;
        while (pos < dtd) {
            const unsigned tag = e[pos] >> 5, n = e[pos] & 0x1fu;
            if (pos + 1 + n > dtd) break;          /* a block that runs past the area: stop, keep what we have */
            if (tag == 7 && n >= 1) block(e + pos + 1, n, out);
            pos += 1 + n;
        }
    }
    return 1;
}

uint32_t nvgfb_hdr_pick(const struct nvgfb_hdr_caps *c, const char *want)
{
    if (!c || !c->present || !want || !c->type1) return 0;
    if (want[0] == 'p' && want[1] == 'q' && !want[2]) return (c->eotf & NVGFB_HDR_EOTF_PQ) ? NVGFB_HDR_EOTF_PQ : 0;
    if (want[0] == 'h' && want[1] == 'l' && want[2] == 'g' && !want[3])
        return (c->eotf & NVGFB_HDR_EOTF_HLG) ? NVGFB_HDR_EOTF_HLG : 0;
    return 0;
}

void nvgfb_hdr_meta(const struct nvgfb_hdr_caps *c, struct nvgfb_hdr_meta *m)
{
    /* BT.2020 primaries and the D65 white point, in units of 0.00002 */
    static const uint16_t px[3] = { 35400, 8500, 6550 }, py[3] = { 14600, 39850, 2300 };
    unsigned i;
    uint32_t mx = c ? c->max_milli : 0, mn = c ? c->min_milli : 0;
    for (i = 0; i < 3; i++) { m->prim_x[i] = px[i]; m->prim_y[i] = py[i]; }
    m->white_x = 15635; m->white_y = 16450;
    if (!mx) mx = 1000000u;
    if (!mn) mn = 5u;                                /* 0.005 cd/m2 = 5 milli-nits */
    m->max_lum = (uint16_t)(mx / 1000u > 0xffffu ? 0xffffu : mx / 1000u);
    m->min_lum = (uint16_t)(mn * 10u > 0xffffu ? 0xffffu : mn * 10u);   /* milli-nits -> 0.0001 units */
    m->max_cll = m->max_lum;
    m->max_fall = (uint16_t)((c && c->avg_milli) ? (c->avg_milli / 1000u > 0xffffu ? 0xffffu : c->avg_milli / 1000u) : m->max_lum);
}

void nvgfb_hdr_text(char *out, unsigned n, const struct nvgfb_hdr_caps *c)
{
    if (!c || !c->present) { snprintf(out, n, "none"); return; }
    snprintf(out, n, "%s%s%s%s%s%s max %u cd/m2 avg %u min %u.%04u",
             (c->eotf & NVGFB_HDR_EOTF_PQ) ? "HDR10 " : "", (c->eotf & NVGFB_HDR_EOTF_HLG) ? "HLG " : "",
             (c->eotf & NVGFB_HDR_EOTF_HDRG) ? "HDRgamma " : "", (c->eotf & NVGFB_HDR_EOTF_SDR) ? "SDR " : "",
             c->type1 ? "type1, " : "", c->bt2020 ? "BT.2020," : "sRGB only,",
             (unsigned)(c->max_milli / 1000u), (unsigned)(c->avg_milli / 1000u),
             (unsigned)(c->min_milli / 1000u), (unsigned)((c->min_milli % 1000u) * 10u));
}
