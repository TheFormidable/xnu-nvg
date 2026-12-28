/*
 * NVGFramebuffer: gamma (output LUT), hardware cursor and scanout reserve. Portable core, no IOKit.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Same threading as nvgfb_core.h: every call on the work loop (command gate), except the pure helpers, which may run
 * anywhere. Everything that goes to NVKMS is the official KAPI from the selected OGKM release: the head's output LUT is a surface in the
 * layout nvidia-drm uses for a CRTC gamma (R16G16B16A16, one row, VSS header zeroed, 1025 entries), the cursor is a
 * premultiplied A8R8G8B8 plane named in the head's cursorRequestedConfig. No NVKMS change.
 */
#ifndef NVGFB_GC_H
#define NVGFB_GC_H
#include "nvgfb_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVGFB_LUT_ENTRIES      (NVKMS_LUT_ARRAY_SIZE + 1)     /* the table plus a copy of its last entry */
#define NVGFB_CURSOR_MAX_DIM   256u
#define NVGFB_CURSOR_MIN_DIM   32u

/* ---- pure helpers ------------------------------------------------------------------------------------------ */

/* IOGraphics' CLUT (channels 1 or 3, planar, `count` entries of `width` bits: bytes up to 8 bits, 16-bit words above)
 * resampled linearly to NVKMS's 1024-entry 16-bit ramps. 0 on success, -1 if the table is not one we accept
 * (channels not 1/3, count < 2 or > 4096, width 0 or > 16, NULL data). */
int  nvgfb_gamma_ramps(struct NvKmsLutRamps *out, NvU32 channels, NvU32 count, NvU32 width, const void *data);
/* 1 when every entry is zero (a client that blanks the table while the display reconnects). */
int  nvgfb_gamma_all_zero(NvU32 channels, NvU32 count, NvU32 width, const void *data);
/* Bytes of the LUT surface (header + NVGFB_LUT_ENTRIES entries, 256-aligned) and its fill from the ramps. */
NvU64 nvgfb_olut_bytes(void);
void nvgfb_olut_fill(void *kva, const struct NvKmsLutRamps *r);
/* The head's output-LUT fields the way nvidia-drm sets them (olut NULL: back to the identity). */
void nvgfb_head_olut(struct NvKmsKapiHeadRequestedConfig *h, struct NvKmsKapiSurface *olut);

/* Straight ARGB (w x h) to the premultiplied plane of dim x dim, rest cleared. 0, or -1 for a size that does not fit. */
int  nvgfb_cursor_pack(NvU32 *dst, NvU32 dim, const NvU32 *src, NvU32 w, NvU32 h);
/* The plane edge for a device: the largest of 32/64/128/256 not above maxCursorSizeInPixels (0 if below 32). */
NvU32 nvgfb_cursor_dim(NvU32 max_cursor_px);
/* A cursor position clamped to what the KAPI field (NvS16) holds. */
NvS16 nvgfb_cursor_clamp(NvS32 v);

/* Scanout reserve: what a head sets aside, with a floor that does not depend on the first EDID, and whether a monitor
 * identified later fits in what was really allocated (a DisplayPort monitor still waking up reports a placeholder
 * 1920x1080 display and its real modes arrive seconds later). */
#define NVGFB_RESERVE_FLOOR_W  3840u
#define NVGFB_RESERVE_FLOOR_H  2160u
NvU64 nvgfb_scanout_bytes32(NvU32 w, NvU32 h, NvU32 align);           /* 0 for 0 sizes or a non power-of-two align */
NvU64 nvgfb_scanout_reserve(NvU64 modes, NvU64 boot, NvU32 align);    /* max(modes, boot, 4K floor) */
NvBool nvgfb_scanout_fits(NvU32 w, NvU32 h, NvU32 align, NvU64 allocated);

/* ---- state ------------------------------------------------------------------------------------------------- */

struct nvgfb_gc {
    struct NvKmsLutRamps ramps;                 /* ~6 KB: this structure is never on a stack */
    NvU8   gamma_on;
    struct { struct NvKmsKapiMemory *mem; void *kva; struct NvKmsKapiSurface *surf; } olut[2];
    NvU32  olut_next;
    struct NvKmsKapiSurface *olut_cur;          /* the surface the head scans, NULL = identity */
    NvU64  gamma_commits, gamma_fails;
    /* cursor */
    struct NvKmsKapiMemory *cmem; void *ckva; struct NvKmsKapiSurface *csurf; NvU32 cdim;
    NvU8   c_have_image, c_visible, c_shown_known;
    struct NvKmsKapiSurface *c_shown;
    NvS32  c_x, c_y;                            /* image origin as IOKit gives it: desktop pixels */
    /* The plane is on the raster, so on a scaled desktop the image and the position are sized by raster/desktop. */
    NvU32  c_w, c_h, c_hx, c_hy;                /* the image and hot spot as given */
    NvU32  c_rw, c_rh, c_dw, c_dh;              /* raster and desktop the plane was last packed for */
    NvU32  c_phx, c_phy;                        /* hot spot on the plane */
    NvU32  c_src[NVGFB_CURSOR_MAX_DIM * NVGFB_CURSOR_MAX_DIM];   /* kept to size it again after a mode change */
    NvU32  c_tmp[NVGFB_CURSOR_MAX_DIM * NVGFB_CURSOR_MAX_DIM];
    NvU32  c_rot[NVGFB_CURSOR_MAX_DIM * NVGFB_CURSOR_MAX_DIM];
    NvU8   c_turn;                              /* rotation WindowServer composites (NVGFB_TURN_*) */
    NvU64  cursor_commits, cursor_fails;
    NvU8   vrr_on;                              /* variable refresh requested for the head (a display that supports it) */
};

/* kIOFB rotate bits */
#define NVGFB_TURN_SWAP 1u
#define NVGFB_TURN_INVX 2u
#define NVGFB_TURN_INVY 4u

/* The head scans an unrotated raster into which WindowServer composites the turned desktop: the hardware cursor
 * (image, hot spot, position, all given in desktop pixels) is turned the same way. 0 = not rotated. */
void nvgfb_gc_set_turn(struct nvgfb_dev *d, NvU32 turn);
/* Attach zeroed state to the device. nvgfb_light then carries the LUT and the cursor into every modeset. */
void nvgfb_gc_attach(struct nvgfb_dev *d, struct nvgfb_gc *g);
/* Frees the LUT and cursor surfaces and detaches. Call before nvgfb_close (the KAPI device must still be alive). */
void nvgfb_gc_release(struct nvgfb_dev *d);
/* Modeset requests built by nvgfb_light pass through here: adds the head's LUT and cursor. */
void nvgfb_gc_decorate(const struct nvgfb_dev *d, struct NvKmsKapiHeadRequestedConfig *h);

/* A modeset built through nvgfb_gc_decorate was committed: the cursor on screen is what it carried. */
void nvgfb_gc_modeset_done(struct nvgfb_dev *d);

/* WindowServer's gamma. Stored always; committed on its own (no mode change, no flip wait) when the head is lit.
 * *applied is 1 when a commit went through. A failed commit keeps the previous LUT in hardware. */
enum nvgfb_status nvgfb_gc_set_gamma(struct nvgfb_dev *d, NvU32 channels, NvU32 count, NvU32 width, const void *data,
                                     NvU32 *applied);
/* Variable refresh rate on the driven head. NVGFB_ERR_UNSUPPORTED when the display does not offer it. Carried through
 * modesets (nvgfb_gc_decorate). */
enum nvgfb_status nvgfb_gc_set_vrr(struct nvgfb_dev *d, NvBool on);

/* The cursor image (straight ARGB, w x h, hot spot hx,hy), its plane made on first use. NVGFB_ERR_UNSUPPORTED when the device cannot
 * show a premultiplied A8R8G8B8 cursor of that size. */
enum nvgfb_status nvgfb_gc_cursor_image(struct nvgfb_dev *d, const NvU32 *argb, NvU32 w, NvU32 h,
                                        NvU32 hx, NvU32 hy);
void nvgfb_gc_cursor_drop_image(struct nvgfb_dev *d);
/* Position (image origin, desktop pixels) and visibility; a move sends the position alone, the surface only when it changes. */
enum nvgfb_status nvgfb_gc_cursor_state(struct nvgfb_dev *d, NvS32 x, NvS32 y, NvBool visible);

#ifdef __cplusplus
}
#endif
#endif
