/* NVGVideo: levels, parameter sets and stream headers. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_venc_priv.h"

/* H.264 level table: Std enum value, MaxMBPS, MaxFS (macroblocks), MaxDpbMbs */
static const struct {
    uint32_t idc;
    uint32_t mbps, fs, dpb;
} h264_levels[] = {
    {STD_VIDEO_H264_LEVEL_IDC_1_0, 1485, 99, 396},
    {STD_VIDEO_H264_LEVEL_IDC_1_1, 3000, 396, 900},
    {STD_VIDEO_H264_LEVEL_IDC_1_2, 6000, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_1_3, 11880, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_2_0, 11880, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_2_1, 19800, 792, 4752},
    {STD_VIDEO_H264_LEVEL_IDC_2_2, 20250, 1620, 8100},
    {STD_VIDEO_H264_LEVEL_IDC_3_0, 40500, 1620, 8100},
    {STD_VIDEO_H264_LEVEL_IDC_3_1, 108000, 3600, 18000},
    {STD_VIDEO_H264_LEVEL_IDC_3_2, 216000, 5120, 20480},
    {STD_VIDEO_H264_LEVEL_IDC_4_0, 245760, 8192, 32768},
    {STD_VIDEO_H264_LEVEL_IDC_4_1, 245760, 8192, 32768},
    {STD_VIDEO_H264_LEVEL_IDC_4_2, 522240, 8704, 34816},
    {STD_VIDEO_H264_LEVEL_IDC_5_0, 589824, 22080, 110400},
    {STD_VIDEO_H264_LEVEL_IDC_5_1, 983040, 36864, 184320},
    {STD_VIDEO_H264_LEVEL_IDC_5_2, 2073600, 36864, 184320},
    {STD_VIDEO_H264_LEVEL_IDC_6_0, 4177920, 139264, 696320},
    {STD_VIDEO_H264_LEVEL_IDC_6_1, 8355840, 139264, 696320},
    {STD_VIDEO_H264_LEVEL_IDC_6_2, 16711680, 139264, 696320},
};
/* HEVC (Main tier): Std enum value, MaxLumaPs, MaxLumaSr */
static const struct {
    uint32_t idc;
    uint64_t ps, sr;
} h265_levels[] = {
    {STD_VIDEO_H265_LEVEL_IDC_1_0, 36864, 552960},
    {STD_VIDEO_H265_LEVEL_IDC_2_0, 122880, 3686400},
    {STD_VIDEO_H265_LEVEL_IDC_2_1, 245760, 7372800},
    {STD_VIDEO_H265_LEVEL_IDC_3_0, 552960, 16588800},
    {STD_VIDEO_H265_LEVEL_IDC_3_1, 983040, 33177600},
    {STD_VIDEO_H265_LEVEL_IDC_4_0, 2228224, 66846720},
    {STD_VIDEO_H265_LEVEL_IDC_4_1, 2228224, 133693440},
    {STD_VIDEO_H265_LEVEL_IDC_5_0, 8912896, 267386880},
    {STD_VIDEO_H265_LEVEL_IDC_5_1, 8912896, 534773760},
    {STD_VIDEO_H265_LEVEL_IDC_5_2, 8912896, 1069547520},
    {STD_VIDEO_H265_LEVEL_IDC_6_0, 35651584, 1069547520},
    {STD_VIDEO_H265_LEVEL_IDC_6_1, 35651584, 2139095040},
    {STD_VIDEO_H265_LEVEL_IDC_6_2, 35651584, 4278190080ull},
};
/* AV1: Std enum value, MaxPicSize, MaxDisplayRate (the levels with a 2-in-4 pattern: 2.0, 2.1, 3.0, 3.1, 4.0, 4.1, 5.0 ... 6.3)
 */
static const struct {
    uint32_t idc;
    uint64_t ps, sr;
} av1_levels[] = {
    {STD_VIDEO_AV1_LEVEL_2_0, 147456, 4379648},
    {STD_VIDEO_AV1_LEVEL_2_1, 278784, 8359936},
    {STD_VIDEO_AV1_LEVEL_3_0, 665856, 19975680},
    {STD_VIDEO_AV1_LEVEL_3_1, 1065024, 31950720},
    {STD_VIDEO_AV1_LEVEL_4_0, 2359296, 70778880},
    {STD_VIDEO_AV1_LEVEL_4_1, 2359296, 141557760},
    {STD_VIDEO_AV1_LEVEL_5_0, 8912896, 267386880},
    {STD_VIDEO_AV1_LEVEL_5_1, 8912896, 534773760},
    {STD_VIDEO_AV1_LEVEL_5_2, 8912896, 1069547520},
    {STD_VIDEO_AV1_LEVEL_5_3, 8912896, 1069547520},
    {STD_VIDEO_AV1_LEVEL_6_0, 35651584, 1069547520},
    {STD_VIDEO_AV1_LEVEL_6_1, 35651584, 2139095040},
    {STD_VIDEO_AV1_LEVEL_6_2, 35651584, 4278190080ull},
    {STD_VIDEO_AV1_LEVEL_6_3, 35651584, 4278190080ull},
};

int venc_pick_level(nvg_venc *e, uint32_t max_idc, int has_max, char *why, size_t wl)
{
    uint64_t px = (uint64_t)e->cw * e->ch;
    double fps = (double)e->cfg.fps_num / (double)e->cfg.fps_den;
    if (e->cfg.codec == NVG_VCODEC_H264) {
        uint32_t mbs = (e->cw / 16) * (e->ch / 16);
        for (size_t i = 0; i < sizeof h264_levels / sizeof *h264_levels; i++)
            if (mbs <= h264_levels[i].fs && mbs * fps <= h264_levels[i].mbps &&
                h264_levels[i].dpb / mbs >= (uint32_t)e->cfg.num_refs) {
                if (has_max && h264_levels[i].idc > max_idc)
                    break;
                e->level = h264_levels[i].idc;
                return 0;
            }
    } else if (e->cfg.codec == NVG_VCODEC_H265) {
        for (size_t i = 0; i < sizeof h265_levels / sizeof *h265_levels; i++)
            if (px <= h265_levels[i].ps && (double)px * fps <= (double)h265_levels[i].sr) {
                if (has_max && h265_levels[i].idc > max_idc)
                    break;
                e->level = h265_levels[i].idc;
                return 0;
            }
    } else {
        for (size_t i = 0; i < sizeof av1_levels / sizeof *av1_levels; i++)
            if (px <= av1_levels[i].ps && (double)px * fps <= (double)av1_levels[i].sr) {
                if (has_max && av1_levels[i].idc > max_idc)
                    break;
                e->level = av1_levels[i].idc;
                return 0;
            }
    }
    say(why, wl, "no %s level covers %ux%u at %.2f fps within the hardware's maximum level", venc_ename(e->cfg.codec), e->cw, e->ch,
        fps);
    return NVG_VIDEO_E_UNSUPPORTED;
}

/* ------------------------------------------------------------------ parameter sets */

int venc_make_params(nvg_venc *e, char *why, size_t wl)
{
    nvg_video *v = e->v;
    const nvg_venc_config *c = &e->cfg;
    VkVideoSessionParametersCreateInfoKHR pc = {
        VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 0, VK_NULL_HANDLE, e->session};
    VkResult r;
    uint32_t cropr = (e->cw - c->width) / 2, cropb = (e->ch - c->height) / 2;
    if (c->codec == NVG_VCODEC_H264) {
        StdVideoH264SpsVuiFlags vf;
        memset(&vf, 0, sizeof vf);
        StdVideoH264SequenceParameterSetVui vui;
        memset(&vui, 0, sizeof vui);
        vui.flags.timing_info_present_flag = 1;
        vui.flags.fixed_frame_rate_flag = 1;
        vui.num_units_in_tick = c->fps_den;
        vui.time_scale = c->fps_num * 2; /* H.264 counts field periods */
        StdVideoH264SequenceParameterSet sps;
        memset(&sps, 0, sizeof sps);
        sps.flags.direct_8x8_inference_flag = 1;
        sps.flags.frame_mbs_only_flag = 1;
        sps.flags.frame_cropping_flag = (cropr || cropb);
        sps.flags.vui_parameters_present_flag = 1;
        sps.profile_idc = c->h264_main ? STD_VIDEO_H264_PROFILE_IDC_MAIN : STD_VIDEO_H264_PROFILE_IDC_HIGH;
        sps.level_idc = (StdVideoH264LevelIdc)e->level;
        sps.chroma_format_idc = STD_VIDEO_H264_CHROMA_FORMAT_IDC_420;
        sps.log2_max_frame_num_minus4 = 12;
        sps.pic_order_cnt_type = STD_VIDEO_H264_POC_TYPE_0;
        sps.log2_max_pic_order_cnt_lsb_minus4 = 12;
        sps.max_num_ref_frames = (uint8_t)c->num_refs;
        sps.pic_width_in_mbs_minus1 = e->cw / 16 - 1;
        sps.pic_height_in_map_units_minus1 = e->ch / 16 - 1;
        sps.frame_crop_right_offset = cropr;
        sps.frame_crop_bottom_offset = cropb;
        sps.pSequenceParameterSetVui = &vui;
        StdVideoH264PictureParameterSet pps;
        memset(&pps, 0, sizeof pps);
        pps.flags.transform_8x8_mode_flag = !c->h264_main; /* Main has no 8x8 transform */
        pps.flags.deblocking_filter_control_present_flag = 1;
        pps.flags.entropy_coding_mode_flag = 1;
        pps.pic_init_qp_minus26 = (int8_t)(c->qp - 26);
        VkVideoEncodeH264SessionParametersAddInfoKHR add = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, 1, &sps, 1, &pps};
        VkVideoEncodeH264SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 1, 1, &add};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    } else if (c->codec == NVG_VCODEC_H265) {
        StdVideoH265ProfileTierLevel ptl;
        memset(&ptl, 0, sizeof ptl);
        ptl.flags.general_progressive_source_flag = 1;
        ptl.flags.general_frame_only_constraint_flag = 1;
        ptl.flags.general_non_packed_constraint_flag = 1;
        ptl.general_profile_idc = c->bit_depth == 8 ? STD_VIDEO_H265_PROFILE_IDC_MAIN : STD_VIDEO_H265_PROFILE_IDC_MAIN_10;
        ptl.general_level_idc = (StdVideoH265LevelIdc)e->level;
        StdVideoH265DecPicBufMgr dpbm;
        memset(&dpbm, 0, sizeof dpbm);
        dpbm.max_dec_pic_buffering_minus1[0] = (uint8_t)c->num_refs;
        StdVideoH265VideoParameterSet vps;
        memset(&vps, 0, sizeof vps);
        vps.flags.vps_temporal_id_nesting_flag = 1;
        vps.flags.vps_sub_layer_ordering_info_present_flag = 1;
        vps.flags.vps_timing_info_present_flag = 1;
        vps.vps_num_units_in_tick = c->fps_den;
        vps.vps_time_scale = c->fps_num;
        vps.pDecPicBufMgr = &dpbm;
        vps.pProfileTierLevel = &ptl;
        uint32_t ctb_log2 = 4; /* chosen below from the driver's sizes */
        {
            ecaps cc;
            if (venc_query_ecaps(v, c->codec, &e->prof, &cc) == VK_SUCCESS) {
                uint32_t m = cc.x.h265.ctbSizes;
                ctb_log2 = (m & VK_VIDEO_ENCODE_H265_CTB_SIZE_64_BIT_KHR)   ? 6
                           : (m & VK_VIDEO_ENCODE_H265_CTB_SIZE_32_BIT_KHR) ? 5
                                                                            : 4;
            }
        }
        StdVideoH265SequenceParameterSetVui vui;
        memset(&vui, 0, sizeof vui);
        vui.flags.vui_timing_info_present_flag = 1;
        vui.vui_num_units_in_tick = c->fps_den;
        vui.vui_time_scale = c->fps_num;
        StdVideoH265SequenceParameterSet sps;
        memset(&sps, 0, sizeof sps);
        sps.flags.sps_temporal_id_nesting_flag = 1;
        sps.flags.sps_sub_layer_ordering_info_present_flag = 1;
        sps.flags.conformance_window_flag = (cropr || cropb);
        sps.flags.sample_adaptive_offset_enabled_flag = 1;
        sps.flags.strong_intra_smoothing_enabled_flag = 1;
        sps.flags.vui_parameters_present_flag = 1;
        sps.chroma_format_idc = STD_VIDEO_H265_CHROMA_FORMAT_IDC_420;
        sps.pic_width_in_luma_samples = e->cw;
        sps.pic_height_in_luma_samples = e->ch;
        sps.bit_depth_luma_minus8 = sps.bit_depth_chroma_minus8 = (uint8_t)(c->bit_depth - 8);
        sps.log2_max_pic_order_cnt_lsb_minus4 = 12;
        sps.log2_min_luma_coding_block_size_minus3 = 0;
        sps.log2_diff_max_min_luma_coding_block_size = (uint8_t)(ctb_log2 - 3);
        sps.log2_min_luma_transform_block_size_minus2 = 0;
        sps.log2_diff_max_min_luma_transform_block_size = (uint8_t)((ctb_log2 > 5 ? 5 : ctb_log2) - 2);
        /* the whole range, log2(CTB) - log2(smallest transform): NVENC codes the transform tree as if it were that, whatever the
         * SPS says, so with 2 every P picture of a 32x32 CTB stream decoded wrong (RTX 5050, 620.70.06) */
        sps.max_transform_hierarchy_depth_inter = sps.max_transform_hierarchy_depth_intra = (uint8_t)(ctb_log2 - 2);
        sps.conf_win_right_offset = cropr;
        sps.conf_win_bottom_offset = cropb;
        sps.pProfileTierLevel = &ptl;
        sps.pDecPicBufMgr = &dpbm;
        sps.pSequenceParameterSetVui = &vui;
        StdVideoH265PictureParameterSet pps;
        memset(&pps, 0, sizeof pps);
        pps.flags.transform_skip_enabled_flag = 1;
        pps.flags.cu_qp_delta_enabled_flag = c->rate_control != 0;
        pps.flags.pps_loop_filter_across_slices_enabled_flag = 1;
        pps.init_qp_minus26 = (int8_t)(c->qp - 26);
        VkVideoEncodeH265SessionParametersAddInfoKHR add = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, 1, &vps, 1, &sps, 1, &pps};
        VkVideoEncodeH265SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 1, 1, 1, &add};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    } else {
        StdVideoAV1ColorConfig cc;
        memset(&cc, 0, sizeof cc);
        cc.BitDepth = (uint8_t)c->bit_depth;
        cc.subsampling_x = cc.subsampling_y = 1;
        cc.color_primaries = STD_VIDEO_AV1_COLOR_PRIMARIES_UNSPECIFIED;
        cc.transfer_characteristics = STD_VIDEO_AV1_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
        cc.matrix_coefficients = STD_VIDEO_AV1_MATRIX_COEFFICIENTS_UNSPECIFIED;
        StdVideoAV1TimingInfo ti;
        memset(&ti, 0, sizeof ti);
        ti.flags.equal_picture_interval = 1;
        ti.num_units_in_display_tick = c->fps_den;
        ti.time_scale = c->fps_num;
        StdVideoAV1SequenceHeader sh;
        memset(&sh, 0, sizeof sh);
        sh.flags.use_128x128_superblock = !e->sb64;
        sh.flags.enable_intra_edge_filter = 1;
        sh.flags.enable_order_hint = 1;
        sh.flags.enable_cdef = 1;
        sh.flags.timing_info_present_flag = 1;
        sh.seq_profile = STD_VIDEO_AV1_PROFILE_MAIN;
        sh.frame_width_bits_minus_1 = 15;
        sh.frame_height_bits_minus_1 = 15;
        sh.max_frame_width_minus_1 = (uint16_t)(e->cw - 1);
        sh.max_frame_height_minus_1 = (uint16_t)(e->ch - 1);
        sh.order_hint_bits_minus_1 = 7;
        sh.seq_force_integer_mv = STD_VIDEO_AV1_SELECT_INTEGER_MV;
        sh.seq_force_screen_content_tools = STD_VIDEO_AV1_SELECT_SCREEN_CONTENT_TOOLS;
        sh.pColorConfig = &cc;
        sh.pTimingInfo = &ti;
        StdVideoEncodeAV1OperatingPointInfo op;
        memset(&op, 0, sizeof op);
        op.seq_level_idx = (uint8_t)e->level;
        VkVideoEncodeAV1SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, &sh, NULL, 1, &op};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    }
    if (r) {
        say(why, wl, "vkCreateVideoSessionParametersKHR: %d", r);
        e->params = VK_NULL_HANDLE;
        return NVG_VIDEO_E_DEVICE;
    }
    return 0;
}

/* The parameter sets as the driver encoded them. */
int venc_get_headers(nvg_venc *e, char *why, size_t wl)
{
    nvg_video *v = e->v;
    if (!v->vk.GetEncodedVideoSessionParametersKHR) {
        say(why, wl, "the driver lacks vkGetEncodedVideoSessionParametersKHR");
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    VkVideoEncodeH264SessionParametersGetInfoKHR g264 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_GET_INFO_KHR, NULL, VK_TRUE, VK_TRUE, 0, 0};
    VkVideoEncodeH265SessionParametersGetInfoKHR g265 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_GET_INFO_KHR, NULL, VK_TRUE, VK_TRUE, VK_TRUE, 0, 0, 0};
    const void *pn = e->cfg.codec == NVG_VCODEC_H264   ? (const void *)&g264
                     : e->cfg.codec == NVG_VCODEC_H265 ? (const void *)&g265
                                                       : NULL;
    VkVideoEncodeSessionParametersGetInfoKHR gi = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_GET_INFO_KHR, pn, e->params};
    VkVideoEncodeSessionParametersFeedbackInfoKHR fb = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_FEEDBACK_INFO_KHR};
    size_t n = 0;
    VkResult r = v->vk.GetEncodedVideoSessionParametersKHR(v->dev, &gi, &fb, &n, NULL);
    if (r || n == 0) {
        say(why, wl, "vkGetEncodedVideoSessionParametersKHR (size): %d, %zu bytes", r, n);
        return NVG_VIDEO_E_DEVICE;
    }
    e->hdr = malloc(n);
    if (!e->hdr)
        return NVG_VIDEO_E_NOMEM;
    if ((r = v->vk.GetEncodedVideoSessionParametersKHR(v->dev, &gi, &fb, &n, e->hdr))) {
        say(why, wl, "vkGetEncodedVideoSessionParametersKHR: %d", r);
        return NVG_VIDEO_E_DEVICE;
    }
    e->hdr_n = n;
    return 0;
}
