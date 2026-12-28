/*
 * NVGFramebuffer: what HDR the sink offers, read from its EDID. Pure, no IOKit and no NVKMS header: host/test_hdr.c
 * runs the same code as the kext.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Written from CTA-861-G (the HDR Static Metadata Data Block, extended tag 6; the Colorimetry Data Block, extended
 * tag 5) and VESA E-EDID 1.4 (the CTA-861 extension, tag 0x02). Reference for what to publish: the reference driver's NVGFramebuffer
 * (HDR attributes); no code taken from it.
 *
 * This only reads and decides. Putting an HDR signal on the wire needs the scanout surface in a float or 10-bit
 * format with the PQ/HLG transfer function in the head's configuration, and IOGraphics has no public HDR attribute to
 * ask for it; so the capability is published (property nvg-hdr on the framebuffer) and the metadata the infoframe
 * would carry is computed here, and the head is not touched.
 */
#ifndef NVGFB_HDR_H
#define NVGFB_HDR_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NVGFB_HDR_EOTF_SDR   0x1u      /* the sink's EOTF bits as CTA-861 byte 1 of the block */
#define NVGFB_HDR_EOTF_HDRG  0x2u      /* traditional gamma, HDR luminance range */
#define NVGFB_HDR_EOTF_PQ    0x4u      /* SMPTE ST 2084 */
#define NVGFB_HDR_EOTF_HLG   0x8u      /* ITU-R BT.2100 HLG */

struct nvgfb_hdr_caps {
    int       present;                 /* an HDR Static Metadata Data Block exists */
    uint32_t  eotf;                    /* NVGFB_HDR_EOTF_* mask */
    int       type1;                   /* static metadata descriptor type 1 supported */
    int       bt2020;                  /* BT.2020 RGB or YCC colorimetry listed */
    /* luminance in 1/1000 cd/m2 (milli-nits); 0 when the sink did not say */
    uint32_t  max_milli, avg_milli, min_milli;
};

/* Parses every CTA-861 extension of an EDID (len a multiple of 128). 0 if the EDID is not usable (NULL, short, bad
 * base-block header); *out is zeroed first and holds what was found. */
int  nvgfb_hdr_parse(const uint8_t *edid, uint32_t len, struct nvgfb_hdr_caps *out);

/* Desired luminance (cd/m2) code -> value: 50 * 2^(cv/32), as milli-nits. cv 0 = not specified = 0. */
uint32_t nvgfb_hdr_max_milli(unsigned cv);
/* Minimum luminance code, given the maximum (milli-nits): max * (cv/255)^2 / 100. 0 when cv or the maximum is 0. */
uint32_t nvgfb_hdr_min_milli(unsigned cv, uint32_t max_milli);

/* The mode to ask for from a content type: "pq", "hlg" or "sdr". Returns the EOTF bit to use (NVGFB_HDR_EOTF_*),
 * or 0 when the sink cannot show it (the caller stays on SDR). */
uint32_t nvgfb_hdr_pick(const struct nvgfb_hdr_caps *c, const char *want);

/* The values a Dynamic Range and Mastering infoframe carries for BT.2020 content on this sink: primaries and white
 * point in units of 0.00002, maximum mastering luminance in cd/m2, minimum in 0.0001 cd/m2 (what NVKMS's
 * NvKmsHDRStaticMetadata holds). Falls back to 1000 nits / 0.005 when the sink gave no luminance. */
struct nvgfb_hdr_meta {
    uint16_t prim_x[3], prim_y[3], white_x, white_y;
    uint16_t max_lum, min_lum, max_cll, max_fall;
};
void nvgfb_hdr_meta(const struct nvgfb_hdr_caps *c, struct nvgfb_hdr_meta *m);

/* One line for the registry: "HDR10 HLG, BT.2020, max 600 cd/m2 avg 400 min 0.0050" or "none". */
void nvgfb_hdr_text(char *out, unsigned n, const struct nvgfb_hdr_caps *c);

#ifdef __cplusplus
}
#endif
#endif
