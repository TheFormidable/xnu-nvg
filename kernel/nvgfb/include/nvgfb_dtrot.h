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

/* A timing that is neither turned nor scaled is one of the plain modes again (the verdict found its raster and clock in
 * them). Listed a second time, macOS gives it the "default mode" mark, CoreGraphics keeps only the plain id, and no mode
 * it has is the default: Settings > Displays never loads ("_defaultMode is nil", reinicio22 and 24 with HDR10, 24-dic).
 * Accept it in validateDetailedTiming (rotations are built from it), but do not list it. */
static inline int nvgfb_dt_repeats_plain(const struct nvgfb_dtrot_req *r)
{
    return !(r->scaler_flags & NVGFB_SCALE_ROTATE_MASK) &&
           ((!r->h_scaled && !r->v_scaled) || (r->h_scaled == r->h_active && r->v_scaled == r->v_active));
}

/* HiDPI without being asked (no nvgfbhidpi boot-arg): 4K and wider, or 1440p-class at 150 pixels per inch or more
 * (nat_w and width_mm: the EDID's preferred width and image width; 0 mm = not given). macOS does the same: scaled
 * HiDPI sizes are for dense panels, not for a 1080p or 27" 1440p desktop monitor. */
static inline int nvgfb_hidpi_wanted(uint32_t nat_w, uint32_t width_mm)
{
    if (nat_w >= 3840u) return 1;
    return nat_w >= 2560u && width_mm && (uint64_t)nat_w * 254u >= 1500u * (uint64_t)width_mm;
}

/* The size WindowServer draws for a rotated timing: the turned raster. */
static inline void nvgfb_dtrot_desktop(uint32_t raster_w, uint32_t raster_h, uint32_t scaler_flags, uint32_t *w, uint32_t *h)
{
    const int swap = (scaler_flags & NVGFB_SCALE_SWAP_AXES) != 0;
    if (w) *w = swap ? raster_h : raster_w;
    if (h) *h = swap ? raster_w : raster_h;
}

#endif
