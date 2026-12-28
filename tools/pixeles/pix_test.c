/* SPDX-License-Identifier: GPL-3.0-only
 * Test de host de pix_core (Linux o Mac):
 *   pix_test                       autoprueba: escalado, desplazamiento de color, ruido, tres patrones, cuadro mezclado
 *   pix_test frames W H < raw      analiza cuadros RGBA8 seguidos (ffmpeg -f rawvideo -pix_fmt rgba) e imprime código y celdas */
#include "pix_core.h"
#include "pix_eval.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define EXPECT(c, ...) do { if (!(c)) { fails++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned rnd(void) { static unsigned s = 12345; s = s * 1103515245u + 12345u; return s >> 8; }

/* escala bilineal src (sw x sh) a dst en (dx,dy) con tamaño (tw x th), con desplazamiento de color y ruido */
static void blit(uint8_t *dst, int dw, int dh, int dx, int dy, int tw, int th, const uint8_t *src, int sw, int sh, int off, int noise)
{
    for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
        double fx = (x + 0.5) * sw / tw - 0.5, fy = (y + 0.5) * sh / th - 0.5;
        int x0 = fx < 0 ? 0 : (int)fx, y0 = fy < 0 ? 0 : (int)fy; int x1 = x0 + 1 < sw ? x0 + 1 : x0, y1 = y0 + 1 < sh ? y0 + 1 : y0;
        double ax = fx - x0, ay = fy - y0; if (ax < 0) ax = 0; if (ay < 0) ay = 0;
        uint8_t *p = dst + ((size_t)(dy + y) * dw + dx + x) * 4;
        if (dy + y >= dh || dx + x >= dw) continue;
        for (int c = 0; c < 3; c++) {
            double v = (1 - ax) * (1 - ay) * src[((size_t)y0 * sw + x0) * 4 + c] + ax * (1 - ay) * src[((size_t)y0 * sw + x1) * 4 + c]
                     + (1 - ax) * ay * src[((size_t)y1 * sw + x0) * 4 + c] + ax * ay * src[((size_t)y1 * sw + x1) * 4 + c];
            v += off + (noise ? (int)(rnd() % (2 * noise + 1)) - noise : 0);
            p[c] = v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
        }
        p[3] = 255;
    }
}

static void selftest(void)
{
    int sw = 600, sh = 500; uint8_t *a = malloc((size_t)sw * sh * 4), *b = malloc((size_t)sw * sh * 4);
    pix_draw(a, sw, sh, 0x1234); pix_draw(b, sw, sh, 0xbeef);
    int W = 1400, H = 800; uint8_t *win = malloc((size_t)W * H * 4);
    for (size_t i = 0; i < (size_t)W * H; i++) { win[i * 4] = 236; win[i * 4 + 1] = 236; win[i * 4 + 2] = 236; win[i * 4 + 3] = 255; }
    blit(win, W, H, 20, 30, 420, 350, a, sw, sh, 0, 0);        /* reducido */
    blit(win, W, H, 470, 60, 400, 333, b, sw, sh, 10, 6);      /* color desplazado + ruido */
    blit(win, W, H, 900, 20, 480, 760, a, sw, sh, -8, 3);      /* estirado */
    pix_img im = { W, H, win }; pix_det d[PIX_MAXDET];
    int n = pix_find(&im, 32, d, PIX_MAXDET);
    EXPECT(n == 3, "patrones %d", n);
    unsigned want[3] = { 0x1234, 0xbeef, 0x1234 };
    for (int i = 0; i < n && i < 3; i++) {
        EXPECT(d[i].code_ok && d[i].code == want[i], "det %d código %04x ok %d", i, d[i].code, d[i].code_ok);
        EXPECT(d[i].cells_ok == PIX_PAL, "det %d celdas %d peor %d", i, d[i].cells_ok, d[i].worst);
    }
    /* cuadro mezclado: mitad superior de un código, inferior de otro -> el control no cuadra */
    uint8_t *m = malloc((size_t)sw * sh * 4); memcpy(m, a, (size_t)sw * sh * 4);
    memcpy(m + (size_t)sw * 4 * 100, b + (size_t)sw * 4 * 100, (size_t)sw * 4 * (sh - 100));   /* la 2.ª fila de bits ya es del otro */
    pix_img mi = { sw, sh, m }; n = pix_find(&mi, 32, d, PIX_MAXDET);
    EXPECT(n == 1 && !d[0].code_ok, "mezclado detectado n=%d ok=%d", n, n ? d[0].code_ok : -1);
    /* paleta mal (rojo y azul cambiados) */
    for (size_t i = 0; i < (size_t)sw * sh; i++) { uint8_t t = a[i * 4]; a[i * 4] = a[i * 4 + 2]; a[i * 4 + 2] = t; }
    pix_img ai = { sw, sh, a }; n = pix_find(&ai, 32, d, PIX_MAXDET);
    EXPECT(n == 1 && d[0].cells_ok < PIX_PAL - 10, "R/B cambiados: celdas %d", n ? d[0].cells_ok : -1);
    /* barra de título encima: las 30 primeras filas (de 50 del anillo) tapadas */
    pix_draw(a, sw, sh, 0x0042); memset(a, 200, (size_t)sw * 4 * 30);
    n = pix_find(&ai, 32, d, PIX_MAXDET);
    EXPECT(n == 1 && d[0].code_ok && d[0].code == 0x42 && d[0].y0 == 0, "tapado arriba: n=%d código %04x y0 %d", n, n ? d[0].code : 0, n ? d[0].y0 : -1);
    /* estadísticas y diff */
    pix_stats s; uint8_t *k = calloc((size_t)sw * sh, 4); pix_img ki = { sw, sh, k };
    pix_compute_stats(&ki, &s); EXPECT(s.black > 0.99 && s.gray_flat > 0.99, "negro %f plano %f", s.black, s.gray_flat);
    double ma; pix_img bi = { sw, sh, b };
    EXPECT(pix_diff(&bi, &bi, 8, &ma) == 0, "diff igual");
    EXPECT(pix_diff(&bi, &ki, 8, &ma) > 0.5, "diff distinto");
    /* pix_eval */
    pix_frame fr[20]; pix_result r[4]; memset(fr, 0, sizeof fr);
    for (int i = 0; i < 20; i++) {
        fr[i].n = 2; fr[i].diff_prev = i ? 0.001 : -1;
        for (int p = 0; p < 2; p++) { pix_det *q = &fr[i].d[p]; q->x0 = p * 400; q->x1 = q->x0 + 360; q->y0 = 0; q->y1 = 300;
            q->code = 10 + i * 7; q->code_ok = 1; q->cells_ok = PIX_PAL; q->worst = 4; }
    }
    EXPECT(pix_eval("animado", fr, 20, 2, -1, r, 4) == 2 && !strcmp(r[0].verdict, "PASS") && !strcmp(r[1].verdict, "PASS"), "animado bueno: %s | %s", r[0].detail, r[1].detail);
    for (int i = 5; i < 10; i++) fr[i].d[1].code = fr[4].d[1].code;              /* panel 1 se queda con contenido viejo */
    fr[12].n = 1;                                                               /* panel 1 desaparece en una captura */
    pix_eval("animado", fr, 20, 2, -1, r, 4);
    EXPECT(!strcmp(r[0].verdict, "PASS") && !strcmp(r[1].verdict, "FAIL"), "viejo: %s | %s", r[0].detail, r[1].detail);
    fr[3].d[0].code_ok = 0; pix_eval("animado", fr, 20, 2, -1, r, 4);
    EXPECT(!strcmp(r[0].verdict, "FAIL"), "mezclado: %s", r[0].detail);
    for (int i = 0; i < 20; i++) { fr[i].n = 1; fr[i].d[0].code = 0x1234; fr[i].d[0].code_ok = 1; }
    pix_eval("estatico", fr, 20, 1, 0x1234, r, 4); EXPECT(!strcmp(r[0].verdict, "PASS"), "estático: %s", r[0].detail);
    fr[7].diff_prev = 0.3; pix_eval("estatico", fr, 20, 1, 0x1234, r, 4); EXPECT(!strcmp(r[0].verdict, "FAIL"), "parpadeo: %s", r[0].detail);
    fr[7].diff_prev = 0.001; fr[9].st.black = 0.99; pix_eval("app", fr, 20, 1, -1, r, 4); EXPECT(!strcmp(r[0].verdict, "FAIL"), "negra: %s", r[0].detail);
    fr[9].st.black = 0; pix_eval("app", fr, 20, 1, -1, r, 4); EXPECT(!strcmp(r[0].verdict, "PASS"), "app: %s", r[0].detail);
    printf("autoprueba pix_core: %s\n", fails ? "FAIL" : "PASS");
    free(a); free(b); free(win); free(m); free(k);
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "frames")) {
        int w = atoi(argv[2]), h = atoi(argv[3]); size_t sz = (size_t)w * h * 4; uint8_t *buf = malloc(sz); int i = 0, bad = 0;
        while (fread(buf, 1, sz, stdin) == sz) {
            pix_img im = { w, h, buf }; pix_det d[PIX_MAXDET]; int n = pix_find(&im, 32, d, PIX_MAXDET);
            if (n != 1 || !d[0].code_ok || d[0].code != (unsigned)i || d[0].cells_ok < PIX_PAL) bad++;
            if (n != 1 || i % 60 == 0 || !d[0].code_ok || d[0].code != (unsigned)i)
                printf("cuadro %d: patrones %d código %04x ok %d celdas %d peor %d\n", i, n, n ? d[0].code : 0, n ? d[0].code_ok : 0, n ? d[0].cells_ok : 0, n ? d[0].worst : 0);
            i++;
        }
        printf("cuadros %d malos %d -> %s\n", i, bad, bad ? "FAIL" : "PASS");
        return bad != 0;
    }
    selftest();
    return fails != 0;
}
