/* NVGVideo: what a stream would need, and whether it decodes. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

/* ------------------------------------------------------------------ probing a stream before registering a session */

static int probe_frame_codec(nvg_video *v, int codec, const uint8_t *x, size_t n, char *why, size_t wl)
{
    const nvg_video_codec_info *ci = &v->info.dec[vdec_codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    int depth = 8, chroma = 1, std = 0, fg = 0; uint32_t w = 0, h = 0;
    if (codec == NVG_VCODEC_AV1 && n > 4) {
        nvg_av1_dec *a = malloc(sizeof *a);
        if (!a) return NVG_VIDEO_E_NOMEM;
        nvg_av1_init(a);
        int rc = nvg_av1_parse_seq_obus(a, x + 4, n - 4, NULL, NULL);
        const nvg_av1_seq *sq = &a->seq;
        if (rc) { free(a); say(why, wl, "no sequence header in av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        depth = sq->bit_depth; chroma = sq->mono ? 0 : vdec_chroma_of(sq->subx, sq->suby); std = sq->profile; fg = sq->film_grain_present; w = sq->max_w; h = sq->max_h;
        free(a);
    } else if (codec == NVG_VCODEC_VP9 && n >= 8) {
        const uint8_t *c = x[0] == 1 && n >= 12 ? x + 4 : x;      /* vpcC is a full box: version and flags first */
        std = c[0]; depth = c[2] >> 4; int cs = (c[2] >> 1) & 7; chroma = cs <= 1 ? 1 : cs == 2 ? 2 : 3;
    }
    if (chroma != 1 || depth > 10) { say(why, wl, "%d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", depth, chroma == 0 ? "monochrome" : chroma == 2 ? "4:2:2" : "4:4:4"); return NVG_VIDEO_E_UNSUPPORTED; }
    vprofile vp; vcaps c;
    vdec_fill_profile(&vp, codec, std, depth, chroma, fg);
    VkResult r = vdec_query_caps(v, codec, &vp, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%s, %d-bit): %d", vdec_codec_name(codec), depth, r); return NVG_VIDEO_E_UNSUPPORTED; }
    if (w > c.c.maxCodedExtent.width || h > c.c.maxCodedExtent.height) { say(why, wl, "%ux%u is larger than the hardware's %ux%u", w, h, c.c.maxCodedExtent.width, c.c.maxCodedExtent.height); return NVG_VIDEO_E_UNSUPPORTED; }
    if (c.c.maxDpbSlots < 9) { say(why, wl, "the hardware offers %u DPB slots, %s needs 9", c.c.maxDpbSlots, vdec_codec_name(codec)); return NVG_VIDEO_E_UNSUPPORTED; }
    return NVG_VIDEO_OK;
}

static pthread_mutex_t g_probe = PTHREAD_MUTEX_INITIALIZER;     /* the parameter-set structs below are too big for a stack: static, one probe at a time */

static int probe(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, nvg_vdec_traits *t, char *why, size_t wl)
{
    say(why, wl, "ok");
    if (codec == NVG_VCODEC_AV1 || codec == NVG_VCODEC_VP9) return probe_frame_codec(v, codec, x, n, why, wl);
    if (codec != NVG_VCODEC_H264 && codec != NVG_VCODEC_H265) { say(why, wl, "codec %d is not implemented in this build", codec); return NVG_VIDEO_E_UNSUPPORTED; }
    const nvg_video_codec_info *ci = &v->info.dec[vdec_codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    nvg_ps_list pl; nvg_nal list[64]; size_t cnt = 0; const nvg_nal *nl = NULL;
    if (annexb) { cnt = nvg_annexb_split(x, n, list, 64); if (cnt > 64) cnt = 64; nl = list; }
    else {
        int rc = codec == NVG_VCODEC_H264 ? nvg_avcc_parse(x, n, &pl) : nvg_hvcc_parse(x, n, &pl);
        if (rc) { say(why, wl, "malformed extradata"); return NVG_VIDEO_E_BAD_STREAM; }
        nl = pl.nals; cnt = pl.count;
    }
    int depth = 0, chroma = 0, std = 0, interlaced = 0; uint32_t w = 0, h = 0, dpb = 0;
    if (codec == NVG_VCODEC_H264) {
        static nvg_h264_sps s; int ok = 0;
        for (size_t i = 0; i < cnt; i++) if ((nl[i].data[0] & 31) == 7 && !nvg_h264_parse_sps(nl[i].data, nl[i].size, &s, NULL, NULL)) { ok = 1; break; }
        if (!ok) { say(why, wl, "no SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        if (s.unsupported) { say(why, wl, "lossless or separate-plane H.264 is not a hardware profile"); return NVG_VIDEO_E_UNSUPPORTED; }
        depth = vdec_vk_depth_of(s.std.bit_depth_luma_minus8); chroma = s.chroma_array_type == 0 ? 1 : s.chroma_array_type; std = vdec_h264_std_profile((int)s.std.profile_idc);
        w = s.width; h = s.height; dpb = (uint32_t)s.max_dpb_frames + 2; interlaced = !s.std.flags.frame_mbs_only_flag;
        t->monochrome = s.chroma_array_type == 0;
    } else {
        static nvg_hevc_ps ps; int ok = 0;
        memset(&ps, 0, sizeof ps);
        for (size_t i = 0; i < cnt; i++) if (((nl[i].data[0] >> 1) & 63) == 33 && nvg_hevc_parse_param_nal(&ps, nl[i].data, nl[i].size, NULL, NULL) >= -2) { ok = 1; }
        const nvg_hevc_sps *s = NULL;
        for (int i = 0; i < NVG_HEVC_MAX_SPS; i++) if (ps.sps[i].valid) { s = &ps.sps[i]; break; }
        if (!ok || !s) { say(why, wl, "no SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        if (s->unsupported) { say(why, wl, "HEVC multilayer, 3D or screen-content extensions are not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
        depth = vdec_vk_depth_of(s->std.bit_depth_luma_minus8); chroma = s->chroma_array_type == 0 ? 1 : s->chroma_array_type; std = vdec_h265_std_profile((int)s->ptl.general_profile_idc);
        w = s->width; h = s->height; dpb = (uint32_t)s->dpb.max_dec_pic_buffering_minus1[s->std.sps_max_sub_layers_minus1] + 3;
        t->monochrome = s->chroma_array_type == 0;
    }
    t->bit_depth = depth; t->chroma = chroma; t->interlaced = interlaced;
    if (depth > 10) { say(why, wl, "%d-bit video is not decoded", depth); return NVG_VIDEO_E_UNSUPPORTED; }
    vprofile vp; vcaps c;
    vdec_fill_profile(&vp, codec, std, depth, chroma, interlaced);
    VkResult r = vdec_query_caps(v, codec, &vp, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%d-bit, chroma %d): %d", depth, chroma, r); return NVG_VIDEO_E_UNSUPPORTED; }
    if (w > c.c.maxCodedExtent.width || h > c.c.maxCodedExtent.height) { say(why, wl, "%ux%u is larger than the hardware's %ux%u", w, h, c.c.maxCodedExtent.width, c.c.maxCodedExtent.height); return NVG_VIDEO_E_UNSUPPORTED; }
    if (dpb > c.c.maxDpbSlots) { say(why, wl, "needs %u DPB slots, the hardware offers %u", dpb, c.c.maxDpbSlots); return NVG_VIDEO_E_UNSUPPORTED; }
    return NVG_VIDEO_OK;
}

int nvg_vdec_probe_traits(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, nvg_vdec_traits *t, char *why, size_t wl)
{
    nvg_vdec_traits none;
    if (!t) t = &none;
    memset(t, 0, sizeof *t);
    pthread_mutex_lock(&g_probe);
    int rc = probe(v, codec, x, n, annexb, t, why, wl);
    pthread_mutex_unlock(&g_probe);
    return rc;
}

int nvg_vdec_probe(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, char *why, size_t wl)
{
    return nvg_vdec_probe_traits(v, codec, x, n, annexb, NULL, why, wl);
}

/* Builds the session now, from the extradata's parameter sets, instead of at the first picture. A device that cannot open one (no
 * free decoder, no memory, a size it refuses) then fails here, where the caller can still give the stream to another decoder
 * (K1 13-dic: VideoToolbox kept feeding pictures to a session that failed at each of them). Nothing to do for VP9, or without a
 * usable sequence header. */
int nvg_vdec_open_session(nvg_vdec *d, char *why, size_t wl)
{
    if (d->have_stream) return 0;
    if (d->codec == NVG_VCODEC_H264) {
        const nvg_h264_sps *sp = NULL;
        for (int i = 0; i < NVG_H264_MAX_PPS && !sp; i++)
            if (d->pps264[i].valid && d->sps264[d->pps264[i].std.seq_parameter_set_id].valid) sp = &d->sps264[d->pps264[i].std.seq_parameter_set_id];
        if (!sp || sp->unsupported) return 0;
        d->interlaced = !sp->std.flags.frame_mbs_only_flag;
        d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
        return vdec_ensure_session(d, sp->width, sp->height, vdec_vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                              vdec_h264_std_profile((int)sp->std.profile_idc), sp->max_dpb_frames, sp->num_reorder_frames, why, wl);
    }
    if (d->codec == NVG_VCODEC_H265) {
        const nvg_hevc_sps *sp = NULL;
        for (int i = 0; i < NVG_HEVC_MAX_PPS && !sp; i++)
            if (d->ps265.pps[i].valid && d->ps265.sps[d->ps265.pps[i].std.pps_seq_parameter_set_id].valid) sp = &d->ps265.sps[d->ps265.pps[i].std.pps_seq_parameter_set_id];
        if (!sp || sp->unsupported) return 0;
        d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
        int hi = sp->std.sps_max_sub_layers_minus1;
        return vdec_ensure_session(d, sp->width, sp->height, vdec_vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                              vdec_h265_std_profile((int)sp->ptl.general_profile_idc), sp->dpb.max_dec_pic_buffering_minus1[hi] + 1, sp->dpb.max_num_reorder_pics[hi], why, wl);
    }
    if (d->codec == NVG_VCODEC_AV1) {
        const nvg_av1_seq *sq = &d->av1.seq;
        if (!sq->valid || sq->mono || vdec_chroma_of(sq->subx, sq->suby) != 1 || sq->bit_depth > 10 || ((sq->op_idc >> 8) & 0xe)) return 0;
        return vdec_fc_ensure_session(d, sq->max_w, sq->max_h, sq->bit_depth, 1, sq->profile, sq->film_grain_present, why, wl);
    }
    return 0;
}
