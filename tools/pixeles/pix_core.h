/* SPDX-License-Identifier: GPL-3.0-only
 * pix_core: análisis de píxeles de capturas de apps reales (sin dependencias; lo usan nvgpix.m en el Mac y el test de host).
 *
 * Patrón NVG v1 (lo generan gen_assets.py, pagina.html y los vídeos): rejilla de 12x10 celdas iguales. El anillo exterior
 * es magenta puro (255,0,255) y sirve para encontrar el patrón a cualquier escala. Dentro, 10x8 celdas:
 *   - filas 0-1 (20 celdas): bits en blanco (1) / negro (0), de izquierda a derecha y de arriba abajo; bits 0-15 = código
 *     de cuadro, bits 16-19 = XOR de los cuatro nibbles del código. Un código inválido = cuadro mezclado (tearing) o roto.
 *   - filas 2-7 (60 celdas): colores fijos de pix_palette(). Se mide la media del 50 % central de cada celda.
 * Píxeles RGBA8 en sRGB, filas de w*4 bytes. */
#ifndef PIX_CORE_H
#define PIX_CORE_H
#include <stdint.h>
#include <stddef.h>

#define PIX_COLS 12
#define PIX_ROWS 10
#define PIX_INNER_C 10
#define PIX_INNER_R 8
#define PIX_PAL 60
#define PIX_MAXDET 8
#define PIX_TOL_VIDEO 80   /* sigue cazando gris (todo 128) y canales cambiados (~255) */

typedef struct { int w, h; const uint8_t *px; } pix_img;   /* RGBA8, stride w*4 */

typedef struct {
    double mean[3];        /* media por canal */
    double black;          /* fracción con max(r,g,b) < 16 */
    double gray_flat;      /* fracción del color dominante (pantalla plana: gris/negro/blanco uniforme) */
    int    dom_rgb[3];     /* color dominante (cuantizado a 4 bits por canal) */
} pix_stats;

typedef struct {
    int x0, y0, x1, y1;    /* caja del anillo magenta, inclusiva */
    int code_ok;           /* 1 si el nibble de control cuadra */
    unsigned code;         /* bits 0-15 */
    int cells_ok;          /* celdas de paleta dentro de tolerancia (de PIX_PAL) */
    int cells_loose;       /* dentro de PIX_TOL_VIDEO (vídeo: 4:2:0 y BT.709 mueven los colores saturados) */
    int worst;             /* peor error por canal entre las celdas de paleta */
    double worst_sd;       /* peor desviación típica dentro de una celda (basura/corrupción) */
} pix_det;

void pix_palette(int i, uint8_t rgb[3]);
/* colores esperados de la paleta en el espacio de color de la captura (la app gestiona el color sRGB -> pantalla, y los
   colores fuera de la gama de la pantalla se recortan: no se puede volver a sRGB). NULL = los sRGB de pix_palette. */
void pix_set_expected(const uint8_t (*exp)[3]);
unsigned pix_check(unsigned code);                         /* nibble de control */
void pix_compute_stats(const pix_img *im, pix_stats *s);
/* busca hasta max patrones; devuelve cuántos. tol = error máximo por canal admitido en la paleta */
int pix_find(const pix_img *im, int tol, pix_det *out, int max);
/* fracción de píxeles con algún canal distinto en más de tol; -1 si tamaños distintos */
double pix_diff(const pix_img *a, const pix_img *b, int tol, double *mean_abs);
/* dibuja el patrón en un búfer RGBA8 (para el test de host) */
void pix_draw(uint8_t *px, int w, int h, unsigned code);
#endif
