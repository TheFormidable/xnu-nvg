/* NVGVideo: samples and codec records for a VideoToolbox encoder (nvg_vtenc.h). GPL-3.0-only. Pure C11. */
#include "nvg_vtenc.h"
#include <stdlib.h>
#include <string.h>
#include "nvg_av1.h"
#include "nvg_nal.h"
#include "nvg_video.h"

#define MAX_NALS 256

static int nal_type(int codec, const uint8_t *nal) { return codec == NVG_VCODEC_H264 ? nal[0] & 31 : (nal[0] >> 1) & 63; }
static int is_param(int codec, int t) { return codec == NVG_VCODEC_H264 ? t == 7 || t == 8 || t == 9 || t == 13 || t == 15 : t >= 32 && t <= 35; }

int nvg_vtenc_param_sets(int codec, const uint8_t *hdr, size_t n, const uint8_t **ps, size_t *ps_len, int max)
{
    nvg_nal nals[MAX_NALS];
    size_t cnt = nvg_annexb_split(hdr, n, nals, MAX_NALS);
    int k = 0;
    if (cnt > MAX_NALS) cnt = MAX_NALS;
    /* in the order the record builders want them, whatever order the driver wrote */
    const int want[3] = { codec == NVG_VCODEC_H264 ? 7 : 32, codec == NVG_VCODEC_H264 ? 8 : 33, codec == NVG_VCODEC_H264 ? -1 : 34 };
    for (int w = 0; w < 3; w++) {
        if (want[w] < 0) continue;
        for (size_t i = 0; i < cnt && k < max; i++)    /* the first of each kind (one SPS, one PPS: what nvg_venc writes) */
            if (nals[i].size && nal_type(codec, nals[i].data) == want[w]) { ps[k] = nals[i].data; ps_len[k] = nals[i].size; k++; break; }
    }
    return k;
}

static int leb128(const uint8_t *p, size_t n, size_t *len, uint64_t *v)
{
    *v = 0;
    for (size_t i = 0; i < 8 && i < n; i++) { *v |= (uint64_t)(p[i] & 0x7f) << (7 * i); if (!(p[i] & 0x80)) { *len = i + 1; return 0; } }
    return -1;
}

/* walks the OBUs: calls keep for each, with its whole bytes (header to payload end) */
static size_t av1_obus(const uint8_t *p, size_t n, int (*keep)(int type, void *ctx), void *ctx, uint8_t *out, size_t cap)
{
    size_t o = 0, w = 0;
    while (o < n) {
        size_t start = o; uint8_t hb = p[o++];
        if (hb & 0x80) return 0;
        int type = (hb >> 3) & 15, ext = (hb >> 2) & 1, has_size = (hb >> 1) & 1;
        if (ext) { if (o >= n) return 0; o++; }
        uint64_t sz; size_t l;
        if (has_size) { if (leb128(p + o, n - o, &l, &sz)) return 0; o += l; } else sz = n - o;
        if (sz > n - o) return 0;
        o += (size_t)sz;
        if (keep(type, ctx)) { if (cap - w < o - start) return 0; memcpy(out + w, p + start, o - start); w += o - start; }
    }
    return w;
}
static int not_td(int type, void *ctx) { (void)ctx; return type != 2; }
static int only_seq(int type, void *ctx) { int *seen = ctx; if (type != 1 || *seen) return 0; *seen = 1; return 1; }

size_t nvg_vtenc_sample(int codec, const uint8_t *pkt, size_t n, uint8_t *out, size_t cap)
{
    if (codec == NVG_VCODEC_AV1) return av1_obus(pkt, n, not_td, NULL, out, cap);
    nvg_nal nals[MAX_NALS];
    size_t cnt = nvg_annexb_split(pkt, n, nals, MAX_NALS), w = 0;
    if (!cnt || cnt > MAX_NALS) return 0;
    for (size_t i = 0; i < cnt; i++) {
        if (!nals[i].size || is_param(codec, nal_type(codec, nals[i].data))) continue;
        if (cap - w < 4 + nals[i].size) return 0;
        const uint32_t s = (uint32_t)nals[i].size;
        out[w] = (uint8_t)(s >> 24); out[w + 1] = (uint8_t)(s >> 16); out[w + 2] = (uint8_t)(s >> 8); out[w + 3] = (uint8_t)s;
        memcpy(out + w + 4, nals[i].data, nals[i].size); w += 4 + nals[i].size;
    }
    return w;
}

size_t nvg_vtenc_av1c(const uint8_t *obus, size_t n, uint8_t *out, size_t cap)
{
    if (cap < 4) return 0;
    int seen = 0;
    size_t sl = av1_obus(obus, n, only_seq, &seen, out + 4, cap - 4);
    if (!sl) return 0;
    nvg_av1_dec *d = calloc(1, sizeof *d);
    if (!d) return 0;
    nvg_av1_init(d);
    int rc = nvg_av1_parse_seq_obus(d, out + 4, sl, NULL, NULL);
    const nvg_av1_seq *s = &d->seq;
    if (!rc) {
        out[0] = 0x81;                                                                      /* marker, version 1 */
        out[1] = (uint8_t)((s->profile & 7) << 5 | (s->level & 31));
        out[2] = (uint8_t)((s->tier & 1) << 7 | (s->bit_depth > 8) << 6 | (s->bit_depth == 12) << 5 | (s->mono & 1) << 4 |
                           (s->subx & 1) << 3 | (s->suby & 1) << 2 | (s->cc.chroma_sample_position & 3));
        out[3] = 0;                                                                         /* no initial_presentation_delay */
    }
    free(d);
    return rc ? 0 : 4 + sl;
}
