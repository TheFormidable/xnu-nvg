/* NVGVideo: the decoder: create/destroy, parameter sets, sample in, drain/flush. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

int nvg_vdec_create(nvg_video *v, int codec, nvg_vdec **out, char *why, size_t wl)
{
    say(why, wl, "ok");
    *out = NULL;
    if (codec != NVG_VCODEC_H264 && codec != NVG_VCODEC_H265 && codec != NVG_VCODEC_AV1 && codec != NVG_VCODEC_VP9) { say(why, wl, "decoding codec %d is not implemented in this build", codec); return NVG_VIDEO_E_UNSUPPORTED; }
    const nvg_video_codec_info *ci = &v->info.dec[vdec_codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    nvg_vdec *d = calloc(1, sizeof *d);
    if (!d) { say(why, wl, "out of memory"); return NVG_VIDEO_E_NOMEM; }
    d->v = v; d->codec = codec;
    d->frame_codec = codec == NVG_VCODEC_AV1 || codec == NVG_VCODEC_VP9;
    nvg_av1_init(&d->av1); nvg_vp9_reset(&d->vp9);
    *out = d;
    return NVG_VIDEO_OK;
}

void nvg_vdec_destroy(nvg_vdec *d)
{
    if (!d) return;
    vdec_session_teardown(d);
    for (size_t i = 0; i < sizeof d->host / sizeof *d->host; i++) if (d->host[i].b) vdec_host_drop(d, &d->host[i]);
    free(d->tu);
    for (size_t i = 0; i < sizeof d->raw_sps / sizeof *d->raw_sps; i++) free(d->raw_sps[i].d);
    for (size_t i = 0; i < sizeof d->raw_pps / sizeof *d->raw_pps; i++) free(d->raw_pps[i].d);
    for (size_t i = 0; i < sizeof d->raw_vps / sizeof *d->raw_vps; i++) free(d->raw_vps[i].d);
    free(d);
}

/* a parameter set arrived: remember its bytes, mark the parameters dirty only when they changed */
static int store_raw(rawps *r, const uint8_t *nal, size_t n)
{
    if (r->d && r->n == n && !memcmp(r->d, nal, n)) return 0;
    uint8_t *c = realloc(r->d, n);
    if (!c) return -1;
    memcpy(c, nal, n); r->d = c; r->n = n;
    return 1;
}

static int h264_param_nal(nvg_vdec *d, const uint8_t *nal, size_t n, char *why, size_t wl)
{
    int t = nal[0] & 31;
    if (t == 7) {
        nvg_h264_sps s;
        int rc = nvg_h264_parse_sps(nal, n, &s, NULL, NULL);
        if (rc) { say(why, wl, "malformed SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        int id = s.std.seq_parameter_set_id, ch = store_raw(&d->raw_sps[id], nal, n);
        if (ch < 0) return NVG_VIDEO_E_NOMEM;
        d->sps264[id] = s; nvg_h264_sps_fix(&d->sps264[id]);
        if (ch) d->params_dirty = 1;
    } else if (t == 8) {
        nvg_h264_pps p;
        int rc = nvg_h264_parse_pps(nal, n, d->sps264, &p, NULL, NULL);
        if (rc == -2) { say(why, wl, "PPS with slice groups (FMO/ASO) is not decoded by the hardware"); return NVG_VIDEO_E_UNSUPPORTED; }
        if (rc) { say(why, wl, "malformed PPS"); return NVG_VIDEO_E_BAD_STREAM; }
        int id = p.std.pic_parameter_set_id, ch = store_raw(&d->raw_pps[id], nal, n);
        if (ch < 0) return NVG_VIDEO_E_NOMEM;
        d->pps264[id] = p; nvg_h264_pps_fix(&d->pps264[id]);
        if (ch) d->params_dirty = 1;
    }
    return 0;
}

static int h265_param_nal(nvg_vdec *d, const uint8_t *nal, size_t n, char *why, size_t wl)
{
    int t = (nal[0] >> 1) & 63;
    if (t < 32 || t > 34) return 0;              /* hvcC arrays may also carry SEI (39, 40): nothing for the session (K1 13-dic: refused) */
    int rc = nvg_hevc_parse_param_nal(&d->ps265, nal, n, NULL, NULL);
    if (rc == -1) { say(why, wl, "malformed HEVC parameter set (type %d)", t); return NVG_VIDEO_E_BAD_STREAM; }
    if (rc == -2) say(why, wl, "HEVC multilayer, 3D or screen-content parameter set (type %d)", t);
    /* -2: stored with unsupported set; it errors when a picture needs it */
    rawps *r = t == 32 ? &d->raw_vps[d->ps265.last_id] : t == 33 ? &d->raw_sps[d->ps265.last_id] : &d->raw_pps[d->ps265.last_id];
    int ch = store_raw(r, nal, n);
    if (ch < 0) return NVG_VIDEO_E_NOMEM;
    if (ch) d->params_dirty = 1;
    return rc;
}

int nvg_vdec_set_extradata(nvg_vdec *d, const uint8_t *x, size_t n, char *why, size_t wl)
{
    nvg_ps_list pl;
    say(why, wl, "ok");
    if (d->codec == NVG_VCODEC_VP9) return 0;                    /* vpcC carries nothing the frame headers do not */
    if (d->codec == NVG_VCODEC_AV1) {                            /* av1C: marker/version, profile, flags, then configOBUs (the sequence header) */
        if (n < 4 || !(x[0] & 0x80)) { say(why, wl, "malformed av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        if (n > 4 && nvg_av1_parse_seq_obus(&d->av1, x + 4, n - 4, NULL, NULL)) { say(why, wl, "malformed sequence header in av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        d->params_dirty = 1;
        return 0;
    }
    int rc = d->codec == NVG_VCODEC_H264 ? nvg_avcc_parse(x, n, &pl) : nvg_hvcc_parse(x, n, &pl);
    if (rc) { say(why, wl, "malformed %s", d->codec == NVG_VCODEC_H264 ? "avcC" : "hvcC"); return NVG_VIDEO_E_BAD_STREAM; }
    d->nal_len_size = pl.nal_len_size;
    for (size_t i = 0; i < pl.count; i++) {
        rc = d->codec == NVG_VCODEC_H264 ? h264_param_nal(d, pl.nals[i].data, pl.nals[i].size, why, wl) : h265_param_nal(d, pl.nals[i].data, pl.nals[i].size, why, wl);
        if (rc) return rc;
    }
    return 0;
}

int nvg_vdec_decode(nvg_vdec *d, const uint8_t *sample, size_t n, int annexb, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    say(why, wl, "ok");
    *nout = 0;
    if (d->codec == NVG_VCODEC_AV1) { if (annexb) { say(why, wl, "AV1 Annex B (length-delimited) streams are not decoded; give low-overhead OBUs"); return NVG_VIDEO_E_UNSUPPORTED; } return vdec_fc_sample_av1(d, sample, n, user, out, nout, why, wl); }
    if (d->codec == NVG_VCODEC_VP9) return vdec_fc_sample_vp9(d, sample, n, user, out, nout, why, wl);
    size_t maxn = 4096;
    nvg_nal *nals = malloc(maxn * sizeof *nals);
    if (!nals) { say(why, wl, "out of memory"); return NVG_VIDEO_E_NOMEM; }
    long cnt;
    if (annexb || d->nal_len_size == 0) { cnt = (long)nvg_annexb_split(sample, n, nals, maxn); if ((size_t)cnt > maxn) cnt = (long)maxn; }
    else cnt = nvg_lenpfx_split(sample, n, d->nal_len_size, nals, maxn);
    if (cnt < 0) { free(nals); say(why, wl, "malformed length-prefixed sample"); return NVG_VIDEO_E_BAD_STREAM; }
    pic_in *pi = calloc(1, sizeof *pi);
    if (!pi) { free(nals); return NVG_VIDEO_E_NOMEM; }
    int rc = 0, have = 0, total_out = 0;
    nvg_h264_slice s264, first264; nvg_hevc_slice s265, first265;
    memset(&first264, 0, sizeof first264); memset(&first265, 0, sizeof first265);
    for (long i = 0; i <= cnt && !rc; i++) {
        int boundary = 0, vcl = 0;
        if (i < cnt) {
            const uint8_t *nal = nals[i].data; size_t sz = nals[i].size;
            if (d->codec == NVG_VCODEC_H264) {
                int t = nal[0] & 31;
                if (t == 7 || t == 8) {
                    if (have) boundary = 1; else { rc = h264_param_nal(d, nal, sz, why, wl); continue; }
                } else if (t == 1 || t == 5) {
                    vcl = 1;
                    if (nvg_h264_parse_slice(nal, sz, d->sps264, d->pps264, &s264, NULL, NULL)) {
                        say(why, wl, "slice header refers to a missing or malformed parameter set"); rc = NVG_VIDEO_E_STATE; break;
                    }
                    if (have && s264.first_mb == 0) boundary = 1;
                } else if (have && (t == 9 || t == 6)) boundary = 1;
            } else {
                int t = (nal[0] >> 1) & 63;
                if (t >= 32 && t <= 34) {
                    if (have) boundary = 1; else { rc = h265_param_nal(d, nal, sz, why, wl); continue; }
                } else if (t < 22) {
                    vcl = 1;
                    if (nvg_hevc_parse_slice(&d->ps265, nal, sz, &s265, NULL, NULL)) {
                        say(why, wl, "slice header refers to a missing or malformed parameter set"); rc = NVG_VIDEO_E_STATE; break;
                    }
                    if (have && s265.first_slice_segment_in_pic) boundary = 1;
                } else if (have && (t == 35 || t == 39)) boundary = 1;
            }
        } else boundary = have;
        if (boundary && have) {
            nvg_frame fr[NVG_DPB_MAX_OUT]; int nf = 0;
            rc = d->codec == NVG_VCODEC_H264 ? vdec_finish_picture264(d, pi, &first264, fr, &nf, why, wl) : vdec_finish_picture265(d, pi, &first265, fr, &nf, why, wl);
            for (int k = 0; k < nf && total_out < NVG_DPB_MAX_OUT; k++) out[total_out++] = fr[k];
            have = 0; pi->n = 0; pi->intra = 0;
            /* parameter sets that came after the slices apply to the next picture */
            if (!rc && i < cnt && !vcl) { rc = d->codec == NVG_VCODEC_H264 ? h264_param_nal(d, nals[i].data, nals[i].size, why, wl) : h265_param_nal(d, nals[i].data, nals[i].size, why, wl); continue; }
        }
        if (i < cnt && vcl && !rc) {
            if (!have) {
                pi->user = user; pi->intra = 1; have = 1;
                if (d->codec == NVG_VCODEC_H264) first264 = s264; else first265 = s265;
            }
            if (pi->n >= MAXSLICES) { say(why, wl, "more than %d slices in a picture", MAXSLICES); rc = NVG_VIDEO_E_UNSUPPORTED; break; }
            int is_i = d->codec == NVG_VCODEC_H264 ? (s264.slice_type == 2 || s264.slice_type == 4) : s265.slice_type == 2;
            if (!is_i) pi->intra = 0;
            pi->nal[pi->n] = nals[i].data; pi->size[pi->n] = nals[i].size; pi->n++;
        }
    }
    *nout = total_out;
    free(pi); free(nals);
    return rc;
}

int nvg_vdec_drain(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t wl)
{
    nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    say(why, wl, "ok");
    if (!d->have_stream || d->frame_codec) { *nout = 0; return 0; }
    nvg_dpb_drain(&d->dpb, o, &no);
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return 0;
}

int nvg_vdec_flush(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t wl)
{
    nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    say(why, wl, "ok");
    if (!d->have_stream || d->frame_codec) { *nout = 0; return 0; }       /* AV1 and VP9 output in decode order: nothing is held back */
    nvg_dpb_flush(&d->dpb, o, &no);
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return 0;
}
