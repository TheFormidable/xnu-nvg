/* SPDX-License-Identifier: GPL-3.0-only — ver pix_eval.h */
#include "pix_eval.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

unsigned pix_eval_video_mask;

#define CELLS_MIN (PIX_PAL - 2)     /* margen para un control de la app encima de una celda */
#define FLAT 0.995                  /* un solo color en casi toda la ventana (un documento en blanco con texto ronda 0,92-0,97) */
#define FLICKER 0.02                 /* escena quieta: más de un 2 % de píxeles cambiados entre capturas = parpadeo */

static void set(pix_result *r, int ok, const char *fmt, const char *a)
{
    snprintf(r->verdict, sizeof r->verdict, "%s", ok ? "PASS" : "FAIL");
    snprintf(r->detail, sizeof r->detail, fmt, a);
}

static int eval_static(const pix_frame *f, int nf, int expected, pix_result *r)
{
    int miss = 0, badcode = 0, badpal = 0, flick = 0, worst = 0; double maxd = 0;
    for (int i = 0; i < nf; i++) {
        if (f[i].n < 1) { miss++; continue; }
        const pix_det *d = &f[i].d[0];
        if (!d->code_ok || (expected >= 0 && d->code != (unsigned)expected)) badcode++;
        if (d->cells_ok < CELLS_MIN) badpal++;
        if (d->worst > worst) worst = d->worst;
        if (f[i].diff_prev > maxd) maxd = f[i].diff_prev;
        if (f[i].diff_prev > FLICKER) flick++;
    }
    char b[200];
    snprintf(b, sizeof b, "capturas %d, sin patrón %d, código mal %d, paleta mal %d (peor %d), parpadeo %d (máx %.3f)",
             nf, miss, badcode, badpal, worst, flick, maxd);
    set(r, nf > 0 && !miss && !badcode && !badpal && !flick, "%s", b);
    return 1;
}

static int eval_app(const pix_frame *f, int nf, pix_result *r)
{
    int black = 0, flat = 0, flick = 0; double maxd = 0;
    for (int i = 0; i < nf; i++) {
        if (f[i].st.black > 0.90) black++;
        if (f[i].st.gray_flat > FLAT) flat++;
        if (f[i].diff_prev > maxd) maxd = f[i].diff_prev;
        if (f[i].diff_prev > FLICKER) flick++;
    }
    char b[200];
    snprintf(b, sizeof b, "capturas %d, negras %d, planas %d, parpadeo %d (máx %.3f)", nf, black, flat, flick, maxd);
    set(r, nf > 0 && !black && !flat && !flick, "%s", b);
    return 1;
}

static int eval_anim(const pix_frame *f, int nf, int panels, pix_result *r, int max)
{
    if (panels > PIX_MAXDET) panels = PIX_MAXDET;
    if (panels > max) panels = max;
    /* cajas de referencia: la primera captura con todos los paneles */
    int ref = -1;
    for (int i = 0; i < nf; i++) if (f[i].n == panels) { ref = i; break; }
    if (ref < 0) {   /* ninguna captura con todos los paneles: no se sabe cuál falta; todos FAIL con lo que se vio */
        int best = 0; for (int i = 0; i < nf; i++) if (f[i].n > best) best = f[i].n;
        for (int p = 0; p < panels; p++) {
            snprintf(r[p].verdict, sizeof r[p].verdict, "FAIL");
            snprintf(r[p].detail, sizeof r[p].detail, "ninguna captura con los %d paneles (como mucho %d); mira ultima.png con nvgpix analiza", panels, best);
        }
        return panels;
    }
    for (int p = 0; p < panels; p++) {
        int seen = 0, badcode = 0, badpal = 0, worst = 0, distinct = 0, stale = 0, run = 0, maxrun = 0, back = 0;
        long prev = -1;
        for (int i = 0; ref >= 0 && i < nf; i++) {
            const pix_det *d = NULL;
            if (f[i].n == panels) d = &f[i].d[p];
            else {   /* el más cercano a la caja de referencia */
                const pix_det *R = &f[ref].d[p]; long best = -1;
                for (int k = 0; k < f[i].n; k++) {
                    long dx = (f[i].d[k].x0 + f[i].d[k].x1 - R->x0 - R->x1) / 2, dy = (f[i].d[k].y0 + f[i].d[k].y1 - R->y0 - R->y1) / 2;
                    long dd = dx * dx + dy * dy;
                    if (dd < 400 * 4 && (best < 0 || dd < best)) { best = dd; d = &f[i].d[k]; }
                }
            }
            if (!d) { run = 0; continue; }
            seen++;
            if (!d->code_ok) { badcode++; continue; }
            if ((pix_eval_video_mask >> p & 1 ? d->cells_loose : d->cells_ok) < CELLS_MIN) badpal++;
            if (d->worst > worst) worst = d->worst;
            if ((long)d->code == prev) { if (++run > maxrun) maxrun = run; }
            else {
                distinct++; run = 0;
                /* retroceso: solo vale el salto del bucle (de un código alto a uno bajo) */
                if (prev >= 0 && (long)d->code < prev && !(prev - (long)d->code > 120)) back++;
            }
            prev = d->code;
        }
        stale = maxrun >= 3;   /* el mismo código en 4 capturas seguidas */
        int ok = ref >= 0 && seen >= nf * 95 / 100 && !badcode && !badpal && !stale && !back && distinct >= nf / 3;
        snprintf(r[p].verdict, sizeof r[p].verdict, "%s", ok ? "PASS" : "FAIL");
        snprintf(r[p].detail, sizeof r[p].detail,
                 "panel %d: visible %d/%d, cuadro mezclado %d, paleta mal %d (peor %d), códigos distintos %d, repetido seguido máx %d, retrocesos %d",
                 p, seen, nf, badcode, badpal, worst, distinct, maxrun + (prev >= 0 ? 1 : 0), back);
    }
    return panels;
}

/* juego: escena animada; vale cualquier cambio, pero ninguna captura negra o plana (parpadeo a negro) */
static int eval_game(const pix_frame *f, int nf, pix_result *r)
{
    int black = 0, flat = 0, moved = 0;
    for (int i = 0; i < nf; i++) {
        if (f[i].st.black > 0.90) black++;
        if (f[i].st.gray_flat > FLAT) flat++;
        if (f[i].diff_prev > 0.001) moved++;
    }
    char b[200];
    snprintf(b, sizeof b, "capturas %d, negras %d, planas %d, con movimiento %d", nf, black, flat, moved);
    set(r, nf > 0 && !black && !flat, "%s", b);   /* un diálogo quieto (sin red) es legítimo: el movimiento solo se informa */
    return 1;
}

int pix_eval(const char *mode, const pix_frame *f, int nf, int panels, int expected, pix_result *r, int max)
{
    if (max < 1) return 0;
    if (!strcmp(mode, "estatico")) return eval_static(f, nf, expected, r);
    if (!strcmp(mode, "app")) return eval_app(f, nf, r);
    if (!strcmp(mode, "juego")) return eval_game(f, nf, r);
    if (!strcmp(mode, "animado")) return eval_anim(f, nf, panels < 1 ? 1 : panels, r, max);
    snprintf(r->verdict, sizeof r->verdict, "FAIL"); snprintf(r->detail, sizeof r->detail, "modo desconocido %s", mode);
    return 1;
}
