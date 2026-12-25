/* Rotation by WindowServer through IOKit detailed timings (boot-arg nvgfbxform=1).
 *
 * The display engine does not turn a window 90/270 degrees (nvkms-evo3.c skips SCAN_COLUMN rotation), so the head
 * always scans an unrotated, raster-sized frame. With kIOScaleCanRotate in the scaler info, CoreDisplay proposes
 * rotated timings: the raster of one of our modes (horizontalActive x verticalActive) with the turned desktop as the
 * scaled size and the rotation in scalerFlags. WindowServer then composites the turned desktop into raster-oriented
 * frames on the GPU. This header decides which of those timings the driver takes; pure C, tested on the host.
 *
 * Unrotated timings of our rasters and their rotations are taken: a scaled desktop other than the turned raster would need the head scaler, which NVKMS
 * refused through KAPI (K1 13-dic), so those stay refused here.
 */
#ifndef NVGFB_DTROT_H
#define NVGFB_DTROT_H

#include <stdint.h>

/* IOGraphicsTypes.h scaler flags (kIOScale*) */
enum {
    NVGFB_SCALE_STRETCH = 0x01u,
    NVGFB_SCALE_ROTATE_MASK = 0xf0u,
    NVGFB_SCALE_SWAP_AXES = 0x10u,
    NVGFB_SCALE_INVERT_X = 0x20u,
    NVGFB_SCALE_INVERT_Y = 0x40u,
};

/* the fields of IODetailedTimingInformationV2 the verdict reads */
struct nvgfb_dtrot_req {
    uint64_t pixel_clock;
    uint32_t h_active, v_active, h_scaled, v_scaled;
    uint32_t scaler_flags;
    uint32_t h_inset, v_inset, borders;   /* borders: sum of the four border fields */
};

/* one unscaled mode of the display: its raster and pixel clock */
struct nvgfb_dtrot_raster {
    uint32_t w, h;
    uint64_t pixel_clock;
};

/* Index of the raster the timing is built on, or -1 with *why set. */
static inline int nvgfb_dtrot_verdict(const struct nvgfb_dtrot_req *r, const struct nvgfb_dtrot_raster *ras, uint32_t n,
                                      uint32_t hidpi_w, uint32_t hidpi_h, const char **why)
{
    const char *w = 0;
    int idx = -1;
    uint32_t i;
    const uint32_t rot = r->scaler_flags & NVGFB_SCALE_ROTATE_MASK;
    if (r->h_inset || r->v_inset) w = "inset";
    else if (r->borders) w = "borders";
    else if (r->scaler_flags & ~(uint32_t)(NVGFB_SCALE_STRETCH | NVGFB_SCALE_ROTATE_MASK)) w = "unknown scaler flags";
    else if (rot & ~(uint32_t)(NVGFB_SCALE_SWAP_AXES | NVGFB_SCALE_INVERT_X | NVGFB_SCALE_INVERT_Y)) w = "unknown rotation";
    else if (!r->pixel_clock || !r->h_active || !r->v_active) w = "empty timing";
    else if (!rot) {
        /* an unrotated timing of one of our rasters is valid too: CoreDisplay builds its rotated variants only from
         * timings the driver accepted (K1 14-dic: every base timing refused, no rotated one was ever proposed) */
        if ((r->h_scaled || r->v_scaled) && (r->h_scaled != r->h_active || r->v_scaled != r->v_active)) {
            /* HiDPI (nvgfbhidpi=1; hidpi_w x hidpi_h is the panel's raster): a desktop 1x to 2x that raster */
            if (r->h_active != hidpi_w || r->v_active != hidpi_h || r->h_scaled < hidpi_w || r->v_scaled < hidpi_h ||
                r->h_scaled > 2u * hidpi_w || r->v_scaled > 2u * hidpi_h)
                w = "scaled desktop (needs the head scaler)";
        }
    }
    else if (!r->h_scaled || !r->v_scaled) w = "rotation without a desktop size";
    else {
        const int swap = (rot & NVGFB_SCALE_SWAP_AXES) != 0;
        const uint32_t tw = swap ? r->v_active : r->h_active, th = swap ? r->h_active : r->v_active;
        if (r->h_scaled != tw || r->v_scaled != th) w = "scaled rotated desktop (needs the head scaler)";
    }
    if (!w) {
        for (i = 0; i < n && idx < 0; i++) {
            const uint64_t pc = ras[i].pixel_clock, d = pc > r->pixel_clock ? pc - r->pixel_clock : r->pixel_clock - pc;
            if (ras[i].w == r->h_active && ras[i].h == r->v_active && pc && d * 200u <= pc) idx = (int)i;   /* 0.5 % */
        }
        if (idx < 0) w = "raster not in the mode list";
    }
    if (why) *why = w;
    return idx;
}

/* With HDR10 on, macOS adds an HDR10 timing next to each plain mode; for the native mode only one such copy is kept
 * and SDR copies are left out. CoreGraphics lists the plain modes, never the HDR10 copies (K1 reinicio27), so the
 * default mark goes on every plain mode of the native raster (nvgfb_modes.inc), not on a copy. */
struct nvgfb_dt_totals {
    uint64_t pixel_clock;
    uint32_t w, h, h_total, v_total;
};

static inline int nvgfb_dt_twins_native(const struct nvgfb_dtrot_req *r, uint32_t h_total, uint32_t v_total,
                                        const struct nvgfb_dt_totals *nat)
{
    if (r->scaler_flags & NVGFB_SCALE_ROTATE_MASK) return 0;
    if ((r->h_scaled || r->v_scaled) && (r->h_scaled != r->h_active || r->v_scaled != r->v_active)) return 0;
    return r->h_active == nat->w && r->v_active == nat->h && r->pixel_clock == nat->pixel_clock &&
           h_total == nat->h_total && v_total == nat->v_total;
}

static inline int nvgfb_dt_hdr_twin(int hdr10, const struct nvgfb_dtrot_req *r, uint32_t h_total, uint32_t v_total,
                                    const struct nvgfb_dt_totals *nat)
{
    return hdr10 && nvgfb_dt_twins_native(r, h_total, v_total, nat);
}

/* HiDPI without being asked (no nvgfbhidpi boot-arg): 4K and wider, or 1440p-class at 150 pixels per inch or more
 * (nat_w and width_mm: the EDID's preferred width and image width; 0 mm = not given). macOS does the same: scaled
 * HiDPI sizes are for dense panels, not for a 1080p or 27" 1440p desktop monitor. */
static inline int nvgfb_hidpi_wanted(uint32_t nat_w, uint32_t width_mm)
{
    if (nat_w >= 3840u) return 1;
    return nat_w >= 2560u && width_mm && (uint64_t)nat_w * 254u >= 1500u * (uint64_t)width_mm;
}

/* IOServiceRequestProbe options of a rotation (kIOFBSetTransform 0x400, transform in the high half). IOFramebuffer
 * turns the cursor itself when the transform has the low-nibble bits, sizing it by the turned desktop rather than the
 * raster we scan: move them to the scaler's nibble (kIOScaleRotate*), so the driver turns it, as the reference. */
static inline uint32_t nvgfb_probe_options(uint32_t options)
{
    const uint32_t t = options >> 16;
    if (!(options & 0x400u) || !(t & 0xfu)) return options;
    return (options & 0xffffu) | (((t & ~0xffu) | ((t & 0xfu) << 4)) << 16);
}

/* The size WindowServer draws for a rotated timing: the turned raster. */
static inline void nvgfb_dtrot_desktop(uint32_t raster_w, uint32_t raster_h, uint32_t scaler_flags, uint32_t *w, uint32_t *h)
{
    const int swap = (scaler_flags & NVGFB_SCALE_SWAP_AXES) != 0;
    if (w) *w = swap ? raster_h : raster_w;
    if (h) *h = swap ? raster_w : raster_h;
}

#endif
