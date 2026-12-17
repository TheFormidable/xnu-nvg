/* SPDX-License-Identifier: Apache-2.0
 * pix_eval: veredicto de una serie de capturas de una app real (ver pix_core.h). Modos:
 *   estatico  un patrón fijo (Vista Previa): en cada captura el patrón con el código esperado y la paleta bien, sin parpadeo
 *   animado   N paneles con código que avanza (Firefox, QuickTime): cada panel visible, código válido (sin cuadro mezclado),
 *             paleta bien y código que avanza (sin contenido viejo)
 *   juego     escena animada sin patrón (Angry Birds): ninguna captura negra o plana, y algo se mueve
 *   app       app sin patrón (Ajedrez, TextEdit): ni negra ni plana, y sin parpadeo entre capturas de una escena quieta */
#ifndef PIX_EVAL_H
#define PIX_EVAL_H
#include "pix_core.h"

typedef struct {
    int n; pix_det d[PIX_MAXDET];
    pix_stats st;
    double diff_prev;      /* fracción distinta frente a la captura anterior; -1 en la primera o si cambió el tamaño */
    int w, h;
} pix_frame;

typedef struct {
    char verdict[8];       /* PASS / FAIL */
    char detail[256];
} pix_result;

/* paneles (bit p) de vídeo: su paleta se mide con PIX_TOL_VIDEO */
extern unsigned pix_eval_video_mask;

/* devuelve cuántos resultados escribe (uno por panel; uno en estatico y app) */
int pix_eval(const char *mode, const pix_frame *f, int nf, int panels, int expected, pix_result *r, int max);
#endif
