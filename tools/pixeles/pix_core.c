/* SPDX-License-Identifier: GPL-3.0-only — ver pix_core.h */
#include "pix_core.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int magenta(const uint8_t *p) { return p[0] > 180 && p[1] < 90 && p[2] > 180; }

void pix_palette(int i, uint8_t rgb[3])
{
    static const uint8_t lv[4] = { 0, 85, 170, 255 };
    int k = 0;
    for (int n = 0; n < 64; n++) {
        uint8_t c[3] = { lv[(n >> 4) & 3], lv[(n >> 2) & 3], lv[n & 3] };
        if (magenta(c)) continue;
        if (k == i) { memcpy(rgb, c, 3); return; }
        k++;
    }
    rgb[0] = rgb[1] = rgb[2] = 128;
}

static const uint8_t (*g_exp)[3];
void pix_set_expected(const uint8_t (*exp)[3]) { g_exp = exp; }

unsigned pix_check(unsigned code)
{
    code &= 0xffff;
    return ((code) ^ (code >> 4) ^ (code >> 8) ^ (code >> 12)) & 0xf;
}

void pix_compute_stats(const pix_img *im, pix_stats *s)
{
    double sum[3] = { 0, 0, 0 }; size_t n = (size_t)im->w * im->h, blk = 0;
    unsigned *hist = calloc(4096, sizeof *hist);
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = im->px + i * 4;
        sum[0] += p[0]; sum[1] += p[1]; sum[2] += p[2];
        int m = p[0] > p[1] ? p[0] : p[1]; if (p[2] > m) m = p[2];
        if (m < 16) blk++;
        if (hist) hist[(p[0] >> 4) << 8 | (p[1] >> 4) << 4 | (p[2] >> 4)]++;
    }
    unsigned best = 0; int bi = 0;
    for (int i = 0; hist && i < 4096; i++) if (hist[i] > best) { best = hist[i]; bi = i; }
    free(hist);
    for (int c = 0; c < 3; c++) s->mean[c] = n ? sum[c] / n : 0;
    s->black = n ? (double)blk / n : 0;
    s->gray_flat = n ? (double)best / n : 0;
    s->dom_rgb[0] = (bi >> 8 & 15) * 17; s->dom_rgb[1] = (bi >> 4 & 15) * 17; s->dom_rgb[2] = (bi & 15) * 17;
}

/* media y desviación del 50 % central de la celda (cx,cy) de la rejilla 12x10 dentro de la caja */
static void cell_mean(const pix_img *im, const pix_det *d, int cx, int cy, double m[3], double *sd)
{
    double cw = (d->x1 - d->x0 + 1) / (double)PIX_COLS, ch = (d->y1 - d->y0 + 1) / (double)PIX_ROWS;
    int xa = (int)(d->x0 + (cx + 0.25) * cw + 0.5), xb = (int)(d->x0 + (cx + 0.75) * cw - 0.5);
    int ya = (int)(d->y0 + (cy + 0.25) * ch + 0.5), yb = (int)(d->y0 + (cy + 0.75) * ch - 0.5);
    if (xb < xa) xb = xa;
    if (yb < ya) yb = ya;
    double s[3] = { 0, 0, 0 }, q = 0; long n = 0;
    for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) {
        const uint8_t *p = im->px + ((size_t)y * im->w + x) * 4;
        for (int c = 0; c < 3; c++) { s[c] += p[c]; q += (double)p[c] * p[c]; }
        n++;
    }
    double tot = 0;
    for (int c = 0; c < 3; c++) { m[c] = s[c] / n; tot += s[c]; }
    double mean = tot / (3.0 * n), var = q / (3.0 * n) - mean * mean;
    /* desviación respecto de la media de cada canal */
    double v = 0;
    for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) {
        const uint8_t *p = im->px + ((size_t)y * im->w + x) * 4;
        for (int c = 0; c < 3; c++) v += (p[c] - m[c]) * (p[c] - m[c]);
    }
    (void)var;
    *sd = sqrt(v / (3.0 * n));
}

static void decode(const pix_img *im, pix_det *d, int tol)
{
    unsigned bits = 0; double m[3], sd;
    for (int i = 0; i < 20; i++) {
        cell_mean(im, d, 1 + i % PIX_INNER_C, 1 + i / PIX_INNER_C, m, &sd);
        if ((m[0] + m[1] + m[2]) / 3.0 > 128) bits |= 1u << i;
    }
    d->code = bits & 0xffff;
    d->code_ok = ((bits >> 16) & 0xf) == pix_check(d->code);
    d->cells_ok = 0; d->cells_loose = 0; d->worst = 0; d->worst_sd = 0;
    for (int i = 0; i < PIX_PAL; i++) {
        uint8_t e[3]; if (g_exp) memcpy(e, g_exp[i], 3); else pix_palette(i, e);
        cell_mean(im, d, 1 + i % PIX_INNER_C, 3 + i / PIX_INNER_C, m, &sd);
        int err = 0;
        for (int c = 0; c < 3; c++) { int k = (int)fabs(m[c] - e[c]); if (k > err) err = k; }
        if (err > d->worst) d->worst = err;
        if (sd > d->worst_sd) d->worst_sd = sd;
        if (err <= tol) d->cells_ok++;
        if (err <= PIX_TOL_VIDEO) d->cells_loose++;
    }
}

static int cmp_det(const void *a, const void *b)
{
    const pix_det *p = a, *q = b;
    if (p->y1 < q->y0 || q->y1 < p->y0) return p->y0 - q->y0;   /* sin solape vertical: de arriba abajo */
    return p->x0 - q->x0;                                         /* misma franja: de izquierda a derecha */
}

int pix_find(const pix_img *im, int tol, pix_det *out, int max)
{
    size_t n = (size_t)im->w * im->h; int found = 0;
    uint8_t *seen = calloc(n, 1); int *stk = malloc(sizeof(int) * 2 * (n < 4000000 ? n : 4000000));
    if (!seen || !stk) { free(seen); free(stk); return 0; }
    for (size_t i = 0; i < n && found < max; i++) {
        if (seen[i] || !magenta(im->px + i * 4)) continue;
        /* relleno 4-conexo */
        long sp = 0, area = 0; int x0 = im->w, y0 = im->h, x1 = -1, y1 = -1;
        stk[sp++] = (int)(i % im->w); stk[sp++] = (int)(i / im->w); seen[i] = 1;
        while (sp) {
            int y = stk[--sp], x = stk[--sp]; area++;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
            static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
            for (int k = 0; k < 4; k++) {
                int nx = x + dx[k], ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= im->w || ny >= im->h) continue;
                size_t j = (size_t)ny * im->w + nx;
                if (seen[j] || !magenta(im->px + j * 4)) continue;
                if (sp + 2 > 2 * 4000000L) continue;
                seen[j] = 1; stk[sp++] = nx; stk[sp++] = ny;
            }
        }
        int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
        if (bw < 48 || bh < 40) continue;
        /* anillo de 12x10 celdas: 40 de 120 celdas = 0,333 del área */
        double fill = (double)area / ((double)bw * bh);
        if (fill < 0.22 || fill > 0.45) continue;
        /* un lado tapado en parte (barra de título encima del vídeo): su franja magenta sale más delgada que la del
           lado opuesto; se recoloca ese borde con el grosor del opuesto (1 celda) */
        int mx = (x0 + x1) / 2, my = (y0 + y1) / 2, t[4] = { 0, 0, 0, 0 };   /* arriba, abajo, izquierda, derecha */
        while (y0 + t[0] <= y1 && magenta(im->px + ((size_t)(y0 + t[0]) * im->w + mx) * 4)) t[0]++;
        while (y1 - t[1] >= y0 && magenta(im->px + ((size_t)(y1 - t[1]) * im->w + mx) * 4)) t[1]++;
        while (x0 + t[2] <= x1 && magenta(im->px + ((size_t)my * im->w + x0 + t[2]) * 4)) t[2]++;
        while (x1 - t[3] >= x0 && magenta(im->px + ((size_t)my * im->w + x1 - t[3]) * 4)) t[3]++;
        if (t[0] * 5 < t[1] * 4) y0 = y1 + 1 - PIX_ROWS * t[1];
        else if (t[1] * 5 < t[0] * 4) y1 = y0 - 1 + PIX_ROWS * t[0];
        if (t[2] * 5 < t[3] * 4) x0 = x1 + 1 - PIX_COLS * t[3];
        else if (t[3] * 5 < t[2] * 4) x1 = x0 - 1 + PIX_COLS * t[2];
        if (y0 < 0 || x0 < 0 || y1 >= im->h || x1 >= im->w) continue;
        pix_det d = { x0, y0, x1, y1, 0, 0, 0, 0, 0, 0 };
        decode(im, &d, tol);
        out[found++] = d;
    }
    free(seen); free(stk);
    qsort(out, found, sizeof *out, cmp_det);
    return found;
}

double pix_diff(const pix_img *a, const pix_img *b, int tol, double *mean_abs)
{
    if (a->w != b->w || a->h != b->h) return -1;
    size_t n = (size_t)a->w * a->h, bad = 0; double sum = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *p = a->px + i * 4, *q = b->px + i * 4; int over = 0;
        for (int c = 0; c < 3; c++) { int d = abs(p[c] - q[c]); sum += d; if (d > tol) over = 1; }
        bad += over;
    }
    if (mean_abs) *mean_abs = n ? sum / (3.0 * n) : 0;
    return n ? (double)bad / n : 0;
}

void pix_draw(uint8_t *px, int w, int h, unsigned code)
{
    unsigned bits = (code & 0xffff) | pix_check(code) << 16;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int cx = x * PIX_COLS / w, cy = y * PIX_ROWS / h; uint8_t c[3];
        if (cx == 0 || cy == 0 || cx == PIX_COLS - 1 || cy == PIX_ROWS - 1) { c[0] = 255; c[1] = 0; c[2] = 255; }
        else if (cy <= 2) { int i = (cy - 1) * PIX_INNER_C + cx - 1; uint8_t v = (bits >> i & 1) ? 255 : 0; c[0] = c[1] = c[2] = v; }
        else pix_palette((cy - 3) * PIX_INNER_C + cx - 1, c);
        uint8_t *p = px + ((size_t)y * w + x) * 4; p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; p[3] = 255;
    }
}
