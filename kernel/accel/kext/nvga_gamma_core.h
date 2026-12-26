/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA 0.6.46: gamma through the display pipe (research/display-pipe-gamma/NOTAS.md, TRANSACCION.md).
 *
 * With the display-pipe route CoreDisplay takes NVIDIA's gamma from IOPresentment (useIOP_gamma_onNVIDIA = 1), never from
 * IOFramebuffer::setGammaTable. IOPresentment learns a plane's gamma from AGDC command 0x711, capability type 2; without
 * an answer CoreDisplay logs "plane with no gamma" and sends no table at all (K1 17-dic: gamma-commits 0). With one, it
 * sends the pipe's post-gamma table in each transaction: count entries of three floats in [min, max].
 *
 * The pure part, testable on the host: the AGDC gamma entry NVGA answers, and the float table turned into the
 * 3-channel, 16-bit planar table NVGFramebuffer::setGammaTable takes. Integer arithmetic only (kexts have no floating
 * point): floats arrive as their IEEE-754 bits. Plain C, valid C++, no Apple header, no libc.
 */
#ifndef NVGA_GAMMA_CORE_H
#define NVGA_GAMMA_CORE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_AGDC_CAP_GAMMA     2u      /* 0x711 capability type: gamma */
#define NVGA_AGDC_ENTRY_BYTES   0x32cu
#define NVGA_GAMMA_TYPE_16BIT   0x200u  /* AGDCGammaType CoreDisplay maps to a 16-bit table */
#define NVGA_GAMMA_ENTRIES      1024u   /* MaximumSize: NVKMS's output LUT has 1024 entries (NVKMS_LUT_ARRAY_SIZE) */
#define NVGA_GAMMA_MAX_IN       0x20000u /* the family's own limit on a table's count */

/* One AGDC gamma entry (0x32c bytes, zeroed by the caller) for plane 0: 16-bit, NVGA_GAMMA_ENTRIES entries, 0.0..1.0. */
void nvga_gamma_agdc_entry(uint8_t *entry);

/* IEEE-754 single bits to Q16.16, saturated to [-32768, 32767.99]; NaN gives 0. */
int32_t nvga_gamma_q16(uint32_t fbits);

/* The table the transaction carries (r, g, b float bits per entry, interleaved: rgb[3*n], n entries, min and max bits) resampled to m entries
 * per channel of 16 bits, planar (red m, green m, blue m) in out[3*m]. Returns 0, or -1 when the table cannot be used
 * (n < 2, m < 2, max <= min). Values outside [min, max] are clamped. */
int nvga_gamma_to_u16(const uint32_t *rgb, uint32_t n, uint32_t min_bits, uint32_t max_bits, uint16_t *out, uint32_t m);

/* The brightest value of the table (out[3*m]). A table whose peak is under NVGA_GAMMA_MIN_PEAK (1/16 of full scale) is not
 * applied: K1 reinicio6 18:29 turned the screen black with one (a garbage range). Night Shift, True Tone, ColorSync and
 * the brightness fades never go that low; WindowServer's fade to black at log out has its own path (DPMS). */
#define NVGA_GAMMA_MIN_PEAK 0x1000u
uint16_t nvga_gamma_peak(const uint16_t *out, uint32_t m);

#ifdef __cplusplus
}
#endif
#endif
