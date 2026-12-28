/*
 * Tamaño e imagen del cursor de hardware cuando el escritorio se escala al raster.
 * Especificación: docs/reescritura/nvgfb_cursor_scale.md
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
#ifndef NVGFB_CURSOR_SCALE_H
#define NVGFB_CURSOR_SCALE_H

#define NVGFB_CURSOR_SCALE_MAX 256u

/* len píxeles del escritorio en píxeles del raster: al más cercano (la mitad sube) y nunca 0. */
static inline unsigned nvgfb_cursor_len(unsigned len, unsigned raster, unsigned desktop)
{
    if (!len || !raster || !desktop || raster == desktop)
        return len;
    unsigned long long n = ((unsigned long long)len * raster + desktop / 2u) / desktop;
    if (n > 0xffffffffu)
        return 0xffffffffu;
    return n ? (unsigned)n : 1u;
}

/*
 * Parte común de las celdas i y j sobre un eje medido en 1/(src*dst): la celda de destino i ocupa src unidades y la de
 * origen j ocupa dst unidades.
 */
static inline unsigned nvgfb_cursor_overlap(unsigned i, unsigned src, unsigned j, unsigned dst)
{
    unsigned lo = i * src > j * dst ? i * src : j * dst;
    unsigned hi = (i + 1u) * src < (j + 1u) * dst ? (i + 1u) * src : (j + 1u) * dst;
    return hi > lo ? hi - lo : 0u;
}

/* El píxel (x, y) del destino: media por área, con el color además ponderado por alfa. */
static inline unsigned nvgfb_cursor_pixel(unsigned x, unsigned y, unsigned dw, unsigned dh,
                                          const unsigned *src, unsigned sw, unsigned sh)
{
    unsigned long long alpha = 0, color[3] = { 0, 0, 0 };
    for (unsigned j = y * sh / dh; j < sh && j * dh < (y + 1u) * sh; j++) {
        const unsigned long long wy = nvgfb_cursor_overlap(y, sh, j, dh);
        for (unsigned i = x * sw / dw; i < sw && i * dw < (x + 1u) * sw; i++) {
            const unsigned p = src[j * sw + i];
            const unsigned long long wa = wy * nvgfb_cursor_overlap(x, sw, i, dw) * (p >> 24);
            alpha += wa;
            for (unsigned c = 0; c < 3u; c++)
                color[c] += wa * ((p >> (8u * c)) & 0xffu);
        }
    }
    const unsigned long long area = (unsigned long long)sw * sh;
    const unsigned a = (unsigned)((alpha + area / 2u) / area);
    if (!a)
        return 0u;
    unsigned out = a << 24;
    for (unsigned c = 0; c < 3u; c++)
        out |= (unsigned)((color[c] + alpha / 2u) / alpha) << (8u * c);
    return out;
}

/* ARGB8888 no premultiplicado, sin relleno entre filas. 1 si escribe dst; 0 sin tocarlo. */
static inline int nvgfb_cursor_resample(unsigned *dst, unsigned dw, unsigned dh,
                                        const unsigned *src, unsigned sw, unsigned sh)
{
    if (!dst || !src || !dw || !dh || !sw || !sh)
        return 0;
    if (dw > NVGFB_CURSOR_SCALE_MAX || dh > NVGFB_CURSOR_SCALE_MAX ||
        sw > NVGFB_CURSOR_SCALE_MAX || sh > NVGFB_CURSOR_SCALE_MAX)
        return 0;
    for (unsigned y = 0; y < dh; y++)
        for (unsigned x = 0; x < dw; x++)
            dst[y * dw + x] = nvgfb_cursor_pixel(x, y, dw, dh, src, sw, sh);
    return 1;
}

#endif
