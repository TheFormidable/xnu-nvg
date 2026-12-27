/* NVGVideo: IVF container reader for the host tests (AV1 and VP9 test clips). Pure C11. GPL-3.0-only. */
#ifndef NVG_IVF_H
#define NVG_IVF_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct nvg_ivf_frame { const uint8_t *d; size_t n; uint64_t pts; } nvg_ivf_frame;
typedef struct nvg_ivf { uint8_t *buf; size_t n; char fourcc[5]; uint32_t w, h; nvg_ivf_frame *fr; size_t nfr; } nvg_ivf;

static inline int nvg_ivf_load(nvg_ivf *v, const char *path)
{
    memset(v, 0, sizeof *v);
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 32) { fclose(f); return -1; }
    v->buf = malloc((size_t)n); v->n = (size_t)n;
    if (!v->buf || fread(v->buf, 1, v->n, f) != v->n) { fclose(f); free(v->buf); v->buf = NULL; return -1; }
    fclose(f);
    if (memcmp(v->buf, "DKIF", 4)) return -1;
    size_t hl = (size_t)v->buf[6] | ((size_t)v->buf[7] << 8);
    memcpy(v->fourcc, v->buf + 8, 4); v->fourcc[4] = 0;
    v->w = (uint32_t)v->buf[12] | ((uint32_t)v->buf[13] << 8); v->h = (uint32_t)v->buf[14] | ((uint32_t)v->buf[15] << 8);
    size_t cap = 0, o = hl;
    while (o + 12 <= v->n) {
        size_t sz = (size_t)v->buf[o] | ((size_t)v->buf[o + 1] << 8) | ((size_t)v->buf[o + 2] << 16) | ((size_t)v->buf[o + 3] << 24);
        uint64_t pts = 0; for (int i = 7; i >= 0; i--) pts = (pts << 8) | v->buf[o + 4 + (size_t)i];
        if (o + 12 + sz > v->n) return -1;
        if (v->nfr == cap) { cap = cap ? cap * 2 : 64; v->fr = realloc(v->fr, cap * sizeof *v->fr); if (!v->fr) return -1; }
        v->fr[v->nfr++] = (nvg_ivf_frame){ v->buf + o + 12, sz, pts };
        o += 12 + sz;
    }
    return 0;
}
static inline void nvg_ivf_free(nvg_ivf *v) { free(v->buf); free(v->fr); memset(v, 0, sizeof *v); }
#endif
