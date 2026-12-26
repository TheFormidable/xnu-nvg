/* NVGVideo's VideoToolbox-shaped layer. See nvg_vt.h. GPL-3.0-only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_vt.h"
#include "nvg_dpb.h"

struct nvg_vt {
    nvg_video *v;
    nvg_vdec *d;
    nvg_vt_ops ops;
    int annexb;
    uint64_t host_frames;                /* PA7: frames written straight into the buffer's pages */
    uint64_t host_moved;                 /* PA7: frames whose kept import was on pages the surface no longer uses */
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
    if (fourcc == NVG_VT_CODEC_AV01) return NVG_VCODEC_AV1;
    if (fourcc == NVG_VT_CODEC_VP09) return NVG_VCODEC_VP9;
    return 0;
}

/* nvg_video_info.dec: H.264, HEVC, AV1, VP9 */
static int dec_index(int c) { return c == NVG_VCODEC_H264 ? 0 : c == NVG_VCODEC_H265 ? 1 : c == NVG_VCODEC_AV1 ? 2 : 3; }

int nvg_vt_create(nvg_video *v, uint32_t codec, const uint8_t *extradata, size_t n, const nvg_vt_ops *ops, nvg_vt **out, char *why, size_t why_len)
{
    *out = NULL;
    int c = codec_of(codec);
    if (!c) { if (why && why_len) strncpy(why, "codec not handled by NVGVideo", why_len - 1), why[why_len - 1] = 0; return NVG_VT_ERR_UNSUPPORTED; }
    if (!ops || !ops->acquire || !ops->deliver) return NVG_VT_ERR_MALFUNCTION;
    /* Annex B only for H.264/HEVC without extradata; AV1 samples are low-overhead OBUs, VP9 samples frames */
    const int annexb = extradata == NULL && (c == NVG_VCODEC_H264 || c == NVG_VCODEC_H265);
    if (c == NVG_VCODEC_AV1 && !extradata) { if (why && why_len) strncpy(why, "AV1 needs its av1C", why_len - 1), why[why_len - 1] = 0; return NVG_VT_ERR_BAD_DATA; }
    int rc = nvg_vdec_probe(v, c, extradata, n, annexb, why, why_len);
    if (rc) return status_of(rc);
    nvg_vt *s = calloc(1, sizeof *s);
    if (!s) return NVG_VT_ERR_ALLOCATION;
    s->v = v; s->ops = *ops; s->annexb = annexb;
    rc = nvg_vdec_create(v, c, &s->d, why, why_len);
    if (!rc && extradata) rc = nvg_vdec_set_extradata(s->d, extradata, n, why, why_len);
    if (!rc && extradata) rc = nvg_vdec_open_session(s->d, why, why_len);   /* refused now, VideoToolbox takes its next decoder */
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

void nvg_vt_host_stats(const nvg_vt *s, uint64_t *frames, uint64_t *moved)
{
    *frames = s ? s->host_frames : 0;
    *moved = s ? s->host_moved : 0;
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
        if (st == NVG_VT_OK) {
            int rc = NVG_VIDEO_E_UNSUPPORTED;
            if (b.key && s->ops.keep.keep && s->ops.keep.drop) {
                /* the import is kept for the surface's next pictures; NVGVIDEO_HOST=1 (key 0) imports for this frame only */
                const char *hk = getenv("NVGVIDEO_HOST");
                rc = nvg_vdec_read_host(s->d, &fr[i], b.plane, b.stride, hk && hk[0] == '1' ? 0 : b.key, &s->ops.keep, why, why_len);
                s->host_frames += rc == NVG_VIDEO_OK;
                if (rc == NVG_VIDEO_E_UNSUPPORTED && strstr(why, "pages moved") && s->host_moved++ < 8)
                    fprintf(stderr, "NVGVideo: %s\n", why);   /* PA7: the evidence for the flicker of kept imports */
            }
            if (rc == NVG_VIDEO_E_UNSUPPORTED) rc = nvg_vdec_read(s->d, &fr[i], b.plane, b.stride, why, why_len);
            st = status_of(rc);
        }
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

/* VideoToolbox's FinishDelayedFrames: every picture held back goes out, but the stream goes on. AVFoundation calls it after
 * the preroll picture (QuickTime: the movie opens paused at frame 0) and then sends the P pictures that follow, so the
 * references stay: emptying the DPB here gave gray pictures until the next IDR (K1 14-dic, avplay --view, frames 1..58). */
int nvg_vt_finish(nvg_vt *s, char *why, size_t why_len)
{
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf = 0;
    int rc = nvg_vdec_drain(s->d, fr, &nf, why, why_len);
    if (rc) return status_of(rc);
    emit(s, fr, nf, why, why_len);
    return NVG_VT_OK;
}

size_t nvg_vt_pixel_formats(const nvg_video *v, uint32_t codec, uint32_t *out, size_t cap)
{
    int c = codec_of(codec); size_t n = 0;
    if (!c) return 0;
    const nvg_video_codec_info *ci = &nvg_video_get_info(v)->dec[dec_index(c)];
    if (!ci->probed || !ci->implemented) return 0;
    if ((ci->formats & 1) && n < cap) out[n++] = NVG_VT_PIX_420V;
    if ((ci->formats & 2) && n < cap) out[n++] = NVG_VT_PIX_X420;
    return n;
}
