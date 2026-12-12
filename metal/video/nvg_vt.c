/* NVGVideo's VideoToolbox-shaped layer. See nvg_vt.h. Apache-2.0. */
#include <stdlib.h>
#include <string.h>
#include "nvg_vt.h"
#include "nvg_dpb.h"

struct nvg_vt {
    nvg_video *v;
    nvg_vdec *d;
    nvg_vt_ops ops;
    int annexb;
};

static int status_of(int rc)
{
    switch (rc) {
    case NVG_VIDEO_OK: return NVG_VT_OK;
    case NVG_VIDEO_E_BAD_STREAM: return NVG_VT_ERR_BAD_DATA;
    case NVG_VIDEO_E_UNSUPPORTED: return NVG_VT_ERR_UNSUPPORTED;
    case NVG_VIDEO_E_NOMEM: return NVG_VT_ERR_ALLOCATION;
    default: return NVG_VT_ERR_MALFUNCTION;
    }
}

static int codec_of(uint32_t fourcc)
{
    if (fourcc == NVG_VT_CODEC_AVC1) return NVG_VCODEC_H264;
    if (fourcc == NVG_VT_CODEC_HVC1 || fourcc == NVG_VT_CODEC_HEV1) return NVG_VCODEC_H265;
    return 0;
}

int nvg_vt_create(nvg_video *v, uint32_t codec, const uint8_t *extradata, size_t n, const nvg_vt_ops *ops, nvg_vt **out, char *why, size_t why_len)
{
    *out = NULL;
    int c = codec_of(codec);
    if (!c) { if (why && why_len) strncpy(why, "codec not handled by NVGVideo", why_len - 1), why[why_len - 1] = 0; return NVG_VT_ERR_UNSUPPORTED; }
    if (!ops || !ops->acquire || !ops->deliver) return NVG_VT_ERR_MALFUNCTION;
    int rc = nvg_vdec_probe(v, c, extradata, n, extradata == NULL, why, why_len);
    if (rc) return status_of(rc);
    nvg_vt *s = calloc(1, sizeof *s);
    if (!s) return NVG_VT_ERR_ALLOCATION;
    s->v = v; s->ops = *ops; s->annexb = extradata == NULL;
    rc = nvg_vdec_create(v, c, &s->d, why, why_len);
    if (!rc && extradata) rc = nvg_vdec_set_extradata(s->d, extradata, n, why, why_len);
    if (rc) { nvg_vdec_destroy(s->d); free(s); return status_of(rc); }
    *out = s;
    return NVG_VT_OK;
}

void nvg_vt_destroy(nvg_vt *s)
{
    if (!s) return;
    nvg_vdec_destroy(s->d);
    free(s);
}

/* Writes each frame into the buffer the plugin gives and delivers it; the slot is released either way. */
static int emit(nvg_vt *s, const nvg_frame *fr, int nf, char *why, size_t why_len)
{
    int worst = NVG_VT_OK;
    for (int i = 0; i < nf; i++) {
        nvg_vt_buf b; memset(&b, 0, sizeof b);
        int st = NVG_VT_OK;
        uint32_t pf = fr[i].bit_depth > 8 ? NVG_VT_PIX_X420 : NVG_VT_PIX_420V;
        if (fr[i].chroma != 1) st = NVG_VT_ERR_UNSUPPORTED;           /* 4:2:2 has no pixel format here yet */
        else if (s->ops.acquire(s->ops.ctx, pf, fr[i].width, fr[i].height, &b)) st = NVG_VT_ERR_ALLOCATION;
        if (st == NVG_VT_OK) st = status_of(nvg_vdec_read(s->d, &fr[i], b.plane, b.stride, why, why_len));
        nvg_vdec_release(s->d, &fr[i]);
        s->ops.deliver(s->ops.ctx, &b, fr[i].user, st);
        if (st && !worst) worst = st;
    }
    return worst;
}

int nvg_vt_decode(nvg_vt *s, const uint8_t *sample, size_t n, uint64_t user, char *why, size_t why_len)
{
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf = 0;
    int rc = nvg_vdec_decode(s->d, sample, n, s->annexb, user, fr, &nf, why, why_len);
    if (rc == NVG_VIDEO_E_RECONFIG) {      /* a new SPS: everything of the old stream goes out first, then the sample again */
        int dn = 0; nvg_frame dr[NVG_DPB_MAX_OUT];
        rc = nvg_vdec_flush(s->d, dr, &dn, why, why_len);
        if (rc) return status_of(rc);
        emit(s, dr, dn, why, why_len);   /* a frame that could not be written was delivered with its status */
        rc = nvg_vdec_decode(s->d, sample, n, s->annexb, user, fr, &nf, why, why_len);
    }
    if (rc) return status_of(rc);
    emit(s, fr, nf, why, why_len);
    return NVG_VT_OK;
}

int nvg_vt_finish(nvg_vt *s, char *why, size_t why_len)
{
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf = 0;
    int rc = nvg_vdec_flush(s->d, fr, &nf, why, why_len);
    if (rc) return status_of(rc);
    emit(s, fr, nf, why, why_len);
    return NVG_VT_OK;
}

size_t nvg_vt_pixel_formats(const nvg_video *v, uint32_t codec, uint32_t *out, size_t cap)
{
    int c = codec_of(codec); size_t n = 0;
    if (!c) return 0;
    const nvg_video_codec_info *ci = &nvg_video_get_info(v)->dec[c == NVG_VCODEC_H264 ? 0 : 1];
    if (!ci->probed || !ci->implemented) return 0;
    if ((ci->formats & 1) && n < cap) out[n++] = NVG_VT_PIX_420V;
    if ((ci->formats & 2) && n < cap) out[n++] = NVG_VT_PIX_X420;
    return n;
}
