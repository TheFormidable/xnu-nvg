/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 08 §4.3 and §8)
 * and NVGA's own code only.
 *
 * The copy path of a display pipe transaction: an IOSurface (or a resource with a CPU mapping) that cannot be flipped is
 * converted row by row into the live scan-out. macOS 26 composes the login window and the lock screen in 'l10r', so
 * without this path they stay black. This file is the pure part of that path: which sources and scan-outs are
 * accepted, with the exact IOReturn of each refusal (spec 08 §4.3), and the pixel rules (spec 08 §8). Plain C, valid
 * C++, no Apple or NVIDIA header, no libc: the kext builds it freestanding, the host test (host/test_nvga_fam_pixconv.c)
 * runs every rule.
 *
 * It is not wired yet: nvga_present.cpp (P8's owner) calls it from NVGADisplayPipe::performTransaction. The order of the
 * calls, and what stays the caller's, is in 2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §5.
 *
 * Source formats (FourCC as IOSurface reports it; nvga_present_core.h names them):
 *   'BGRA'  32-bit LE word: B 0-7, G 8-15, R 16-23, A 24-31                       4 bytes per pixel
 *   'l10r'  32-bit LE word (ARGB2101010): B 0-9, G 10-19, R 20-29, A 30-31          4 bytes per pixel
 *   'RGhA'  four IEEE half floats, LE, in the order R, G, B, A                      8 bytes per pixel
 * Scan-out layouts (the live scan-out's 30-bit flag chooses):
 *   X8R8G8B8     32-bit LE word: B 0-7, G 8-15, R 16-23, X 24-31
 *   X2B10G10R10  32-bit LE word: R 0-9, G 10-19, B 20-29, bits 30-31 = 11
 */
#ifndef NVGA_FAM_PIXCONV_H
#define NVGA_FAM_PIXCONV_H
#include <stdint.h>
#include "nvga_present_core.h"   /* NVGA_FOURCC_BGRA, NVGA_FOURCC_L10R, NVGA_FOURCC_RGHA */
#include "nvga_fam_ioreturn.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_PX_MAX_DIM   16384u          /* spec 08 §4.3 step 7.4: W, H <= 16384 */
#define NVGA_PX_MAX_PITCH (16384ull * 8u) /* spec 08 §4.3 step 7.4: P <= 16384 * 8 */

/* What is being read: a surface's (or resource's) CPU mapping, `height` rows `pitch` bytes apart. */
struct nvga_px_source {
    const void *base;
    uint32_t fourcc;          /* NVGA_FOURCC_BGRA, NVGA_FOURCC_L10R or NVGA_FOURCC_RGHA */
    uint32_t width, height;
    uint64_t pitch;
};

/* The live scan-out, as the framebuffer describes it (spec 08 §7): its CPU mapping and its layout. */
struct nvga_px_scanout {
    void *kva;
    uint32_t width, height;
    uint64_t pitch;
    int bits30;               /* nonzero: X2B10G10R10 (a 10-bit mode); zero: X8R8G8B8 */
};

/* Bytes per pixel of a source format: 8 for 'RGhA', 4 for 'BGRA' and 'l10r', 0 for any other (not accepted). */
uint32_t nvga_px_bpp(uint32_t fourcc);

/* Spec 08 §4.3 step 7.3 and 7.4, a surface as the source: the format, then W, H > 0, W, H <= 16384, P >= 4,
 * P <= 16384*8, P >= bpp*W, P a multiple of 4. NVGA_IOR_UNSUPPORTED for another format, NVGA_IOR_BAD_ARGUMENT for the
 * geometry, NVGA_IOR_SUCCESS and *bpp otherwise (bpp may be NULL). */
uint32_t nvga_px_check_surface(uint32_t fourcc, uint32_t width, uint32_t height, uint64_t pitch, uint32_t *bpp);

/* Spec 08 §4.3 step 7.6: the bytes the caller's read-only mapping of the surface must cover (H * P). */
uint64_t nvga_px_map_bytes(uint32_t height, uint64_t pitch);

/* Spec 08 §4.3 step 5, a resource with a CPU mapping and no surface as the source: pitch < 4*W is
 * NVGA_IOR_BAD_ARGUMENT, H*P beyond the video memory's bytes is NVGA_IOR_OVERRUN. */
uint32_t nvga_px_check_resource(uint32_t width, uint32_t height, uint64_t pitch, uint64_t vid_bytes);

/* Spec 08 §4.3 steps 8 to 10, once the source is chosen and the scan-out described (so is NULL when the framebuffer
 * could not describe it): source W, H > 0 and P >= 4, else NVGA_IOR_BAD_ARGUMENT; no scan-out, no kva, scan-out pitch
 * < 4 or height 0: NVGA_IOR_NOT_READY; source size not the scan-out's: NVGA_IOR_BAD_ARGUMENT. The caller then goes home
 * (step 11) and converts (nvga_px_convert, which checks step 12). */
uint32_t nvga_px_check_target(uint32_t src_width, uint32_t src_height, uint64_t src_pitch,
                              const struct nvga_px_scanout *so);

/* Spec 08 §4.3 steps 12 and 13: every row of the source converted into the scan-out (spec 08 §8). Checked again here,
 * so that no call can read or write out of bounds: a source format of nvga_px_bpp 0 is NVGA_IOR_UNSUPPORTED; no
 * mapping, no scan-out, a size that differs, W or H 0, source pitch < bpp*W, scan-out pitch < 4*W (step 12) are
 * NVGA_IOR_BAD_ARGUMENT. The bytes between the end of a row and the pitch are neither read nor written. */
uint32_t nvga_px_convert(const struct nvga_px_source *src, const struct nvga_px_scanout *so);

/* The rules of spec 08 §8, one pixel. src points at the pixel's first byte (4 or 8 bytes, see nvga_px_bpp); bits30
 * chooses the scan-out layout. 0 for a format nvga_px_bpp does not accept. */
uint32_t nvga_px_pixel(uint32_t fourcc, const uint8_t *src, int bits30);

/* Half float -> unorm10 (0..1023), spec 08 §8: negative -> 0; exponent 31: infinity -> 1023, NaN -> 0; exponent 0
 * (zero, denormal) -> 0; exponent >= 15 (>= 1.0) -> 1023; else round((1024 + mantissa) * 1023 / 2^(25 - exponent)),
 * halves rounded up. */
uint32_t nvga_px_half_to_unorm10(uint16_t h);
/* unorm10 (0..1023) -> unorm8, spec 08 §8: (c * 255 + 511) / 1023. */
uint32_t nvga_px_unorm10_to_8(uint32_t c);
/* unorm8 (0..255) -> unorm10 by bit replication, spec 08 §8: (c << 2) | (c >> 6); 255 -> 1023. */
uint32_t nvga_px_unorm8_to_10(uint32_t c);

/* Spec 08 §4.3 step 14 (diagnostics): 8x8 points of a 32-bit image, at x = W*(2j+1)/16, y = H*(2i+1)/16; 1 when all 64
 * have the same low 24 bits (a "blank frame"), 0 otherwise or for an empty image. */
int nvga_px_uniform(const void *base, uint64_t pitch, uint32_t width, uint32_t height);

#ifdef __cplusplus
}
#endif
#endif
