// SPDX-License-Identifier: GPL-3.0-only
// Medida de bloques sobre el volcado por pases de NVGMetal (NVG_PASS_DUMP, ver pases.py): para cada .nvgp, el salto
// medio del canal 0 a través de los bordes de periodo P (x%P==P-1 / y%P==P-1) dividido por el salto medio en el resto
// (1.0 = sin rejilla; >1.3 = bordes marcados), el % de valores no finitos, el % de celdas PxP enteras a cero, los
// valores en el máximo de half (65504, saturación al escribir un R16F/RGBA16F) y el color medio de la franja superior
// (15 %) y de toda la imagen. Recorre los pases en orden: el primero con rejilla cuyas entradas salen limpias es el
// sospechoso. Sin dependencias.
//   cc -O2 -o bloques bloques.c && ./bloques DIR/p*.nvgp            periodo 8
//   PER=4 ./bloques ...                                               otro periodo (p. ej. un destino a media resolución)
//   ./bloques --recorte X Y fichero.nvgp                              16x16 valores del canal 0 desde (X,Y), | cada P
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float h2f(uint16_t h)
{
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? (m ? NAN : INFINITY) : ldexpf((float)(m | 1024), (int)e - 25);
    return s ? -v : v;
}

static float fsmall(uint32_t v, int mb) /* float de 11 o 10 bits sin signo (RG11B10Float) */
{
    uint32_t e = v >> mb, m = v & ((1u << mb) - 1);
    if (e == 0) return ldexpf((float)m, -14 - mb);
    if (e == 31) return m ? NAN : INFINITY;
    return ldexpf((float)(m | (1u << mb)), (int)e - 15 - mb);
}

/* MTLPixelFormat -> bytes por píxel y hasta 3 canales; 0 = formato no decodificado. half: el canal 0 es un half. */
static int dec(int pf, const uint8_t *b, float *c, int *half)
{
    uint16_t h[4];
    uint32_t v;
    float f[3];
    c[0] = c[1] = c[2] = 0;
    *half = 0;
    switch (pf) {
    case 70: case 71: for (int i = 0; i < 3; i++) c[i] = b[i] / 255.f; return 4;      /* RGBA8Unorm(_sRGB) */
    case 80: case 81: c[0] = b[2] / 255.f; c[1] = b[1] / 255.f; c[2] = b[0] / 255.f; return 4; /* BGRA8 */
    case 10: c[0] = c[1] = c[2] = b[0] / 255.f; return 1;                               /* R8Unorm */
    case 30: c[0] = b[0] / 255.f; c[1] = b[1] / 255.f; return 2;                        /* RG8Unorm */
    case 32: c[0] = (int8_t)b[0] / 127.f; c[1] = (int8_t)b[1] / 127.f; return 2;        /* RG8Snorm */
    case 25: memcpy(h, b, 2); c[0] = c[1] = c[2] = h2f(h[0]); *half = 1; return 2;      /* R16Float */
    case 55: memcpy(f, b, 4); c[0] = c[1] = c[2] = f[0]; return 4;                      /* R32Float */
    case 65: memcpy(h, b, 4); c[0] = h2f(h[0]); c[1] = h2f(h[1]); *half = 1; return 4;  /* RG16Float */
    case 105: memcpy(f, b, 8); c[0] = f[0]; c[1] = f[1]; return 8;                      /* RG32Float */
    case 115: memcpy(h, b, 8); for (int i = 0; i < 3; i++) c[i] = h2f(h[i]); *half = 1; return 8; /* RGBA16Float */
    case 125: memcpy(c, b, 12); return 16;                                              /* RGBA32Float */
    case 90: memcpy(&v, b, 4);                                                          /* RGB10A2Unorm */
        c[0] = (v & 1023) / 1023.f; c[1] = ((v >> 10) & 1023) / 1023.f; c[2] = ((v >> 20) & 1023) / 1023.f; return 4;
    case 92: memcpy(&v, b, 4);                                                          /* RG11B10Float */
        c[0] = fsmall(v & 2047, 6); c[1] = fsmall((v >> 11) & 2047, 6); c[2] = fsmall(v >> 22, 5); return 4;
    }
    return 0;
}

typedef struct { uint8_t *d; int w, h, pf, bpb, row; } img_t;

static int carga(const char *path, img_t *im)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t hd[6];
    im->d = n >= 24 ? malloc((size_t)n) : NULL;
    int ok = im->d && fread(im->d, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    if (!ok) { free(im->d); return -1; }
    memcpy(hd, im->d, 24);
    if (hd[0] != 0x5047564e) { free(im->d); return -1; } /* "NVGP" */
    im->w = (int)hd[1]; im->h = (int)hd[2]; im->pf = (int)hd[3]; im->bpb = (int)hd[4]; im->row = (int)hd[5];
    if (24 + (long)im->row * im->h > n) { free(im->d); return -1; }
    return 0;
}

static int periodo(void)
{
    const char *e = getenv("PER");
    int p = e ? atoi(e) : 8;
    return p >= 2 ? p : 8;
}

static int recorte(int x0, int y0, const char *path)
{
    img_t im;
    float c[3];
    int half, P = periodo();
    if (carga(path, &im)) { fprintf(stderr, "%s: no es un .nvgp\n", path); return 1; }
    if (!dec(im.pf, im.d + 24, c, &half)) { fprintf(stderr, "%s: formato %d sin decodificar\n", path, im.pf); return 1; }
    for (int y = y0; y < y0 + 16 && y < im.h; y++) {
        for (int x = x0; x < x0 + 16 && x < im.w; x++) {
            dec(im.pf, im.d + 24 + (long)y * im.row + (long)x * im.bpb, c, &half);
            printf(fabsf(c[0]) >= 1000 ? " %9.1f" : " %9.4f", c[0]);
            if (x % P == P - 1) printf(" |");
        }
        printf("\n");
        if (y % P == P - 1) printf("\n");
    }
    free(im.d);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "--recorte")) return recorte(atoi(argv[2]), atoi(argv[3]), argv[4]);
    if (argc < 2) { fprintf(stderr, "uso: bloques fichero.nvgp... | bloques --recorte X Y fichero.nvgp\n"); return 2; }
    int P = periodo();
    for (int a = 1; a < argc; a++) {
        img_t im;
        float c[3];
        int half;
        const char *nm = strrchr(argv[a], '/');
        nm = nm ? nm + 1 : argv[a];
        if (carga(argv[a], &im)) { printf("%s | no es un .nvgp\n", nm); continue; }
        if (!dec(im.pf, im.d + 24, c, &half) || dec(im.pf, im.d + 24, c, &half) != im.bpb) {
            printf("%s %dx%d pf%d | sin decodificar\n", nm, im.w, im.h, im.pf);
            free(im.d);
            continue;
        }
        long W = im.w, H = im.h, nan = 0, sat = 0;
        float *v = malloc(sizeof(float) * 3 * (size_t)(W * H));
        if (!v) { free(im.d); return 1; }
        for (long y = 0; y < H; y++)
            for (long x = 0; x < W; x++) {
                float *q = v + 3 * (y * W + x);
                dec(im.pf, im.d + 24 + y * im.row + x * im.bpb, q, &half);
                if (half && fabsf(q[0]) == 65504.f) sat++;
                for (int k = 0; k < 3; k++)
                    if (!isfinite(q[k])) { nan++; q[k] = 0; }
            }
        double sb[2] = {0}, so[2] = {0};
        long cb[2] = {0}, co[2] = {0};
        for (long y = 0; y < H; y++)
            for (long x = 0; x + 1 < W; x++) {
                double df = fabs(v[3 * (y * W + x + 1)] - v[3 * (y * W + x)]);
                if (x % P == P - 1) { sb[0] += df; cb[0]++; } else { so[0] += df; co[0]++; }
            }
        for (long y = 0; y + 1 < H; y++)
            for (long x = 0; x < W; x++) {
                double df = fabs(v[3 * ((y + 1) * W + x)] - v[3 * (y * W + x)]);
                if (y % P == P - 1) { sb[1] += df; cb[1]++; } else { so[1] += df; co[1]++; }
            }
        double r[2];
        for (int i = 0; i < 2; i++) r[i] = (sb[i] / (cb[i] ? cb[i] : 1)) / (so[i] / (co[i] ? co[i] : 1) + 1e-12);
        long z = 0, tb = 0;
        for (long by = 0; by + P <= H; by += P)
            for (long bx = 0; bx + P <= W; bx += P) {
                int allz = 1;
                for (long y = by; y < by + P && allz; y++)
                    for (long x = bx; x < bx + P; x++)
                        if (v[3 * (y * W + x)] != 0) { allz = 0; break; }
                z += allz;
                tb++;
            }
        double sk[3] = {0}, mn[3] = {0};
        long ns = 0, top = H * 15 / 100;
        for (long y = 0; y < H; y++)
            for (long x = 0; x < W; x++) {
                for (int k = 0; k < 3; k++) {
                    mn[k] += v[3 * (y * W + x) + k];
                    if (y < top) sk[k] += v[3 * (y * W + x) + k];
                }
                if (y < top) ns++;
            }
        ns = ns ? ns : 1;
        printf("%s %ldx%ld pf%d | bx %.2f by %.2f (P=%d) | nan %.2f%% | cero %.1f%% | 65504 %ld | arriba %.3f %.3f %.3f | "
               "media %.3f %.3f %.3f\n", nm, W, H, im.pf, r[0], r[1], P, 100.0 * nan / (3.0 * W * H),
               100.0 * z / (tb ? tb : 1), sat, sk[0] / ns, sk[1] / ns, sk[2] / ns, mn[0] / (W * H), mn[1] / (W * H),
               mn[2] / (W * H));
        free(v);
        free(im.d);
    }
    return 0;
}
