#include "nvg_hevc.h"
#include <string.h>

static const uint8_t k_def8_intra[64] = {16,16,16,16,16,16,16,16,16,16,17,16,17,16,17,18,17,18,18,17,18,21,19,20,21,20,19,21,24,22,22,24,
    24,22,22,24,25,25,27,30,27,25,25,29,31,35,35,31,29,36,41,44,41,36,47,54,54,47,65,70,65,88,88,115};
static const uint8_t k_def8_inter[64] = {16,16,16,16,16,16,16,16,16,16,17,17,17,17,17,18,18,18,18,18,18,20,20,20,20,20,20,20,24,24,24,24,
    24,24,24,24,25,25,25,25,25,25,25,28,28,28,28,28,28,33,33,33,33,33,41,41,41,41,54,54,54,71,71,91};

static int ceil_log2(unsigned v) { int n = 0; while ((1u << n) < v) n++; return n; }

static int nal_header(nvg_br *b, int *type, int *layer, int *tid)
{
    nvg_u(b, "forbidden_zero_bit", 1);
    *type = (int)nvg_u(b, "nal_unit_type", 6);
    *layer = (int)nvg_u(b, "nuh_layer_id", 6);
    *tid = (int)nvg_u(b, "nuh_temporal_id_plus1", 3) - 1;
    return b->err || *tid < 0;
}

/* profile_tier_level(1, max_sub_layers_minus1): only the elements a decoder uses are traced */
static void ptl(nvg_br *b, StdVideoH265ProfileTierLevel *p, int msl)
{
    memset(p, 0, sizeof *p);
    nvg_u(b, "general_profile_space", 2);
    p->flags.general_tier_flag = nvg_u(b, "general_tier_flag", 1);
    p->general_profile_idc = (StdVideoH265ProfileIdc)nvg_u(b, "general_profile_idc", 5);
    nvg_skip(b, 32);
    p->flags.general_progressive_source_flag = nvg_u(b, "general_progressive_source_flag", 1);
    p->flags.general_interlaced_source_flag = nvg_u(b, "general_interlaced_source_flag", 1);
    p->flags.general_non_packed_constraint_flag = nvg_u(b, "general_non_packed_constraint_flag", 1);
    p->flags.general_frame_only_constraint_flag = nvg_u(b, "general_frame_only_constraint_flag", 1);
    nvg_skip(b, 44);
    p->general_level_idc = (StdVideoH265LevelIdc)nvg_u(b, "general_level_idc", 8);
    uint8_t pp[8] = {0}, lp[8] = {0};
    for (int i = 0; i < msl && !b->err; i++) {
        pp[i] = (uint8_t)nvg_u(b, nvg_nm(b, "sub_layer_profile_present_flag[%d]", i), 1);
        lp[i] = (uint8_t)nvg_u(b, nvg_nm(b, "sub_layer_level_present_flag[%d]", i), 1);
    }
    if (msl > 0) for (int i = msl; i < 8 && !b->err; i++) nvg_u(b, nvg_nm(b, "reserved_zero_2bits[%d]", i), 2);
    for (int i = 0; i < msl && !b->err; i++) {
        if (pp[i]) nvg_skip(b, 88);
        if (lp[i]) nvg_skip(b, 8);
    }
}

static void sub_layer_hrd(nvg_br *b, StdVideoH265SubLayerHrdParameters *s, int cpb_cnt, int sub_pic)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i <= cpb_cnt && i < (int)STD_VIDEO_H265_CPB_CNT_LIST_SIZE && !b->err; i++) {
        s->bit_rate_value_minus1[i] = nvg_ue(b, nvg_nm(b, "bit_rate_value_minus1[%d]", i));
        s->cpb_size_value_minus1[i] = nvg_ue(b, nvg_nm(b, "cpb_size_value_minus1[%d]", i));
        if (sub_pic) {
            s->cpb_size_du_value_minus1[i] = nvg_ue(b, nvg_nm(b, "cpb_size_du_value_minus1[%d]", i));
            s->bit_rate_du_value_minus1[i] = nvg_ue(b, nvg_nm(b, "bit_rate_du_value_minus1[%d]", i));
        }
        if (nvg_u(b, nvg_nm(b, "cbr_flag[%d]", i), 1)) s->cbr_flag |= 1u << i;
    }
    if (cpb_cnt >= (int)STD_VIDEO_H265_CPB_CNT_LIST_SIZE) b->err = 1;
}

static void hrd(nvg_br *b, StdVideoH265HrdParameters *h, StdVideoH265SubLayerHrdParameters *nal, StdVideoH265SubLayerHrdParameters *vcl, int common, int msl)
{
    memset(h, 0, sizeof *h);
    int sub_pic = 0;
    if (common) {
        h->flags.nal_hrd_parameters_present_flag = nvg_u(b, "nal_hrd_parameters_present_flag", 1);
        h->flags.vcl_hrd_parameters_present_flag = nvg_u(b, "vcl_hrd_parameters_present_flag", 1);
        if (h->flags.nal_hrd_parameters_present_flag || h->flags.vcl_hrd_parameters_present_flag) {
            sub_pic = h->flags.sub_pic_hrd_params_present_flag = nvg_u(b, "sub_pic_hrd_params_present_flag", 1);
            if (sub_pic) {
                h->tick_divisor_minus2 = (uint8_t)nvg_u(b, "tick_divisor_minus2", 8);
                h->du_cpb_removal_delay_increment_length_minus1 = (uint8_t)nvg_u(b, "du_cpb_removal_delay_increment_length_minus1", 5);
                h->flags.sub_pic_cpb_params_in_pic_timing_sei_flag = nvg_u(b, "sub_pic_cpb_params_in_pic_timing_sei_flag", 1);
                h->dpb_output_delay_du_length_minus1 = (uint8_t)nvg_u(b, "dpb_output_delay_du_length_minus1", 5);
            }
            h->bit_rate_scale = (uint8_t)nvg_u(b, "bit_rate_scale", 4);
            h->cpb_size_scale = (uint8_t)nvg_u(b, "cpb_size_scale", 4);
            if (sub_pic) h->cpb_size_du_scale = (uint8_t)nvg_u(b, "cpb_size_du_scale", 4);
            h->initial_cpb_removal_delay_length_minus1 = (uint8_t)nvg_u(b, "initial_cpb_removal_delay_length_minus1", 5);
            h->au_cpb_removal_delay_length_minus1 = (uint8_t)nvg_u(b, "au_cpb_removal_delay_length_minus1", 5);
            h->dpb_output_delay_length_minus1 = (uint8_t)nvg_u(b, "dpb_output_delay_length_minus1", 5);
        }
    }
    for (int i = 0; i <= msl && !b->err; i++) {
        int general = (int)nvg_u(b, nvg_nm(b, "fixed_pic_rate_general_flag[%d]", i), 1);
        int within = 1, low_delay = 0, cpb_cnt = 0;
        if (general) h->flags.fixed_pic_rate_general_flag |= 1u << i;
        if (!general) within = (int)nvg_u(b, nvg_nm(b, "fixed_pic_rate_within_cvs_flag[%d]", i), 1);
        if (within) h->flags.fixed_pic_rate_within_cvs_flag |= 1u << i;
        if (within) h->elemental_duration_in_tc_minus1[i] = (uint16_t)nvg_ue(b, nvg_nm(b, "elemental_duration_in_tc_minus1[%d]", i));
        else low_delay = (int)nvg_u(b, nvg_nm(b, "low_delay_hrd_flag[%d]", i), 1);
        if (low_delay) h->flags.low_delay_hrd_flag |= 1u << i;
        if (!low_delay) cpb_cnt = (int)nvg_ue(b, nvg_nm(b, "cpb_cnt_minus1[%d]", i));
        h->cpb_cnt_minus1[i] = (uint8_t)cpb_cnt;
        if (h->flags.nal_hrd_parameters_present_flag && i < 8) sub_layer_hrd(b, &nal[i], cpb_cnt, sub_pic);
        if (h->flags.vcl_hrd_parameters_present_flag && i < 8) sub_layer_hrd(b, &vcl[i], cpb_cnt, sub_pic);
    }
}

/* scaling_list_data(): lists kept in the order of the bitstream (up-right diagonal scan), DC separately */
static void scaling_data(nvg_br *b, StdVideoH265ScalingLists *sl)
{
    memset(sl, 0, sizeof *sl);
    for (int size = 0; size < 4; size++) {
        for (int m = 0; m < 6; m += (size == 3) ? 3 : 1) {
            int coef = size == 0 ? 16 : 64;
            uint8_t *dst = size == 0 ? sl->ScalingList4x4[m] : size == 1 ? sl->ScalingList8x8[m] : size == 2 ? sl->ScalingList16x16[m] : sl->ScalingList32x32[m / 3];
            uint8_t *dc = size == 2 ? &sl->ScalingListDCCoef16x16[m] : size == 3 ? &sl->ScalingListDCCoef32x32[m / 3] : NULL;
            if (!nvg_u(b, nvg_nm(b, "scaling_list_pred_mode_flag[%d][%d]", size, m), 1)) {
                uint32_t delta = nvg_ue(b, nvg_nm(b, "scaling_list_pred_matrix_id_delta[%d][%d]", size, m));
                uint32_t step = size == 3 ? 3u : 1u;
                if (delta == 0) {
                    if (size == 0) memset(dst, 16, 16);
                    else memcpy(dst, m < 3 ? k_def8_intra : k_def8_inter, 64);
                    if (dc) *dc = 16;
                } else {
                    if (delta * step > (uint32_t)m) { b->err = 1; return; }
                    int r = m - (int)(delta * step);
                    const uint8_t *src = size == 0 ? sl->ScalingList4x4[r] : size == 1 ? sl->ScalingList8x8[r] : size == 2 ? sl->ScalingList16x16[r] : sl->ScalingList32x32[r / 3];
                    memcpy(dst, src, (size_t)coef);
                    if (dc) *dc = size == 2 ? sl->ScalingListDCCoef16x16[r] : sl->ScalingListDCCoef32x32[r / 3];
                }
            } else {
                int next = 8;
                if (size > 1) {
                    int d = nvg_se(b, nvg_nm(b, "scaling_list_dc_coef_minus8[%d][%d]", size - 2, m));
                    next = d + 8; *dc = (uint8_t)next;
                }
                for (int i = 0; i < coef && !b->err; i++) {
                    int d = nvg_se(b, nvg_nm(b, "scaling_list_delta_coef"));
                    next = (next + d + 256) & 255;
                    dst[i] = (uint8_t)next;
                }
            }
        }
    }
}

/* st_ref_pic_set(idx). sets[] holds the SPS's already parsed sets; for idx == num (slice header) the result goes to *outd. */
static void st_rps(nvg_br *b, int idx, int num_sets, StdVideoH265ShortTermRefPicSet *std, nvg_hevc_rps *d, const nvg_hevc_rps *sets, int *ref_ndelta)
{
    memset(std, 0, sizeof *std); memset(d, 0, sizeof *d);
    int inter = 0;
    if (idx != 0) inter = (int)nvg_u(b, "inter_ref_pic_set_prediction_flag", 1);
    std->flags.inter_ref_pic_set_prediction_flag = (uint32_t)inter;
    if (inter) {
        uint32_t delta_idx_minus1 = 0;
        if (idx == num_sets) delta_idx_minus1 = nvg_ue(b, "delta_idx_minus1");
        std->delta_idx_minus1 = delta_idx_minus1;
        int sign = (int)nvg_u(b, "delta_rps_sign", 1);
        uint32_t absd = nvg_ue(b, "abs_delta_rps_minus1");
        std->flags.delta_rps_sign = (uint32_t)sign; std->abs_delta_rps_minus1 = (uint16_t)absd;
        if (delta_idx_minus1 + 1 > (uint32_t)idx || absd > 32767) { b->err = 1; return; }
        const nvg_hevc_rps *r = &sets[idx - (int)delta_idx_minus1 - 1];
        int nd = r->num_neg + r->num_pos;
        if (ref_ndelta) *ref_ndelta = nd;
        int dr = (1 - 2 * sign) * (int)(absd + 1);
        uint8_t used[17] = {0}, use_delta[17];
        for (int j = 0; j <= nd && !b->err; j++) {
            used[j] = (uint8_t)nvg_u(b, nvg_nm(b, "used_by_curr_pic_flag[%d]", j), 1);
            use_delta[j] = 1;
            if (!used[j]) use_delta[j] = (uint8_t)nvg_u(b, nvg_nm(b, "use_delta_flag[%d]", j), 1);
            if (used[j]) std->used_by_curr_pic_flag |= (uint16_t)(1u << j);
            if (use_delta[j]) std->use_delta_flag |= (uint16_t)(1u << j);
        }
        if (b->err) return;
        int i = 0;
        for (int j = r->num_pos - 1; j >= 0; j--) {
            int dp = r->delta_poc_s1[j] + dr;
            if (dp < 0 && use_delta[r->num_neg + j] && i < 16) { d->delta_poc_s0[i] = dp; d->used_s0[i++] = used[r->num_neg + j]; }
        }
        if (dr < 0 && use_delta[nd] && i < 16) { d->delta_poc_s0[i] = dr; d->used_s0[i++] = used[nd]; }
        for (int j = 0; j < r->num_neg; j++) {
            int dp = r->delta_poc_s0[j] + dr;
            if (dp < 0 && use_delta[j] && i < 16) { d->delta_poc_s0[i] = dp; d->used_s0[i++] = used[j]; }
        }
        d->num_neg = i;
        i = 0;
        for (int j = r->num_neg - 1; j >= 0; j--) {
            int dp = r->delta_poc_s0[j] + dr;
            if (dp > 0 && use_delta[j] && i < 16) { d->delta_poc_s1[i] = dp; d->used_s1[i++] = used[j]; }
        }
        if (dr > 0 && use_delta[nd] && i < 16) { d->delta_poc_s1[i] = dr; d->used_s1[i++] = used[nd]; }
        for (int j = 0; j < r->num_pos; j++) {
            int dp = r->delta_poc_s1[j] + dr;
            if (dp > 0 && use_delta[r->num_neg + j] && i < 16) { d->delta_poc_s1[i] = dp; d->used_s1[i++] = used[r->num_neg + j]; }
        }
        d->num_pos = i;
        std->num_negative_pics = (uint8_t)d->num_neg; std->num_positive_pics = (uint8_t)d->num_pos;
        for (int k = 0; k < d->num_neg; k++) {
            std->delta_poc_s0_minus1[k] = (uint16_t)(k ? d->delta_poc_s0[k - 1] - d->delta_poc_s0[k] - 1 : -d->delta_poc_s0[0] - 1);
            if (d->used_s0[k]) std->used_by_curr_pic_s0_flag |= (uint16_t)(1u << k);
        }
        for (int k = 0; k < d->num_pos; k++) {
            std->delta_poc_s1_minus1[k] = (uint16_t)(k ? d->delta_poc_s1[k] - d->delta_poc_s1[k - 1] - 1 : d->delta_poc_s1[0] - 1);
            if (d->used_s1[k]) std->used_by_curr_pic_s1_flag |= (uint16_t)(1u << k);
        }
    } else {
        uint32_t nn = nvg_ue(b, "num_negative_pics"), np = nvg_ue(b, "num_positive_pics");
        if (nn > 16 || np > 16 || nn + np > 16) { b->err = 1; return; }
        d->num_neg = (int)nn; d->num_pos = (int)np;
        std->num_negative_pics = (uint8_t)nn; std->num_positive_pics = (uint8_t)np;
        int32_t prev = 0;
        for (uint32_t i = 0; i < nn && !b->err; i++) {
            uint32_t dm = nvg_ue(b, nvg_nm(b, "delta_poc_s0_minus1[%u]", i));
            d->used_s0[i] = (uint8_t)nvg_u(b, nvg_nm(b, "used_by_curr_pic_s0_flag[%u]", i), 1);
            prev -= (int32_t)(dm + 1); d->delta_poc_s0[i] = prev;
            std->delta_poc_s0_minus1[i] = (uint16_t)dm;
            if (d->used_s0[i]) std->used_by_curr_pic_s0_flag |= (uint16_t)(1u << i);
        }
        prev = 0;
        for (uint32_t i = 0; i < np && !b->err; i++) {
            uint32_t dm = nvg_ue(b, nvg_nm(b, "delta_poc_s1_minus1[%u]", i));
            d->used_s1[i] = (uint8_t)nvg_u(b, nvg_nm(b, "used_by_curr_pic_s1_flag[%u]", i), 1);
            prev += (int32_t)(dm + 1); d->delta_poc_s1[i] = prev;
            std->delta_poc_s1_minus1[i] = (uint16_t)dm;
            if (d->used_s1[i]) std->used_by_curr_pic_s1_flag |= (uint16_t)(1u << i);
        }
    }
}

static void fix_sps(nvg_hevc_sps *s)
{
    s->std.pProfileTierLevel = &s->ptl;
    s->std.pDecPicBufMgr = &s->dpb;
    s->std.pScalingLists = (s->std.flags.scaling_list_enabled_flag && s->std.flags.sps_scaling_list_data_present_flag) ? &s->sl : NULL;
    s->std.pShortTermRefPicSet = s->st_rps;
    s->std.pLongTermRefPicsSps = s->std.flags.long_term_ref_pics_present_flag ? &s->lt : NULL;
    s->std.pSequenceParameterSetVui = s->std.flags.vui_parameters_present_flag ? &s->vui : NULL;
    s->std.pPredictorPaletteEntries = NULL;
    s->vui.pHrdParameters = s->vui.flags.vui_hrd_parameters_present_flag ? &s->hrd : NULL;
    s->hrd.pSubLayerHrdParametersNal = s->hrd.flags.nal_hrd_parameters_present_flag ? s->hrd_nal : NULL;
    s->hrd.pSubLayerHrdParametersVcl = s->hrd.flags.vcl_hrd_parameters_present_flag ? s->hrd_vcl : NULL;
}
void nvg_hevc_sps_fix(nvg_hevc_sps *s);
void nvg_hevc_sps_fix(nvg_hevc_sps *s) { fix_sps(s); }
void nvg_hevc_vps_fix(nvg_hevc_vps *v);
void nvg_hevc_vps_fix(nvg_hevc_vps *v) { v->std.pDecPicBufMgr = &v->dpb; v->std.pProfileTierLevel = &v->ptl; v->std.pHrdParameters = NULL; }
void nvg_hevc_pps_fix(nvg_hevc_pps *p);
void nvg_hevc_pps_fix(nvg_hevc_pps *p) { p->std.pScalingLists = p->std.flags.pps_scaling_list_data_present_flag ? &p->sl : NULL; p->std.pPredictorPaletteEntries = NULL; }

static int parse_vps(nvg_hevc_ps *ps, nvg_br *b)
{
    nvg_hevc_vps *v = &ps->vps[0], tmp;
    memset(&tmp, 0, sizeof tmp);
    tmp.std.vps_video_parameter_set_id = (uint8_t)nvg_u(b, "vps_video_parameter_set_id", 4);
    nvg_u(b, "vps_base_layer_internal_flag", 1);
    nvg_u(b, "vps_base_layer_available_flag", 1);
    nvg_u(b, "vps_max_layers_minus1", 6);
    int msl = (int)nvg_u(b, "vps_max_sub_layers_minus1", 3);
    if (msl > 6) return -1;                             /* 0..6 (H.265 7.4.3.1); 7 would index past the sub-layer arrays (V8) */
    tmp.std.vps_max_sub_layers_minus1 = (uint8_t)msl;
    tmp.std.flags.vps_temporal_id_nesting_flag = nvg_u(b, "vps_temporal_id_nesting_flag", 1);
    nvg_u(b, "vps_reserved_0xffff_16bits", 16);
    ptl(b, &tmp.ptl, msl);
    tmp.std.flags.vps_sub_layer_ordering_info_present_flag = nvg_u(b, "vps_sub_layer_ordering_info_present_flag", 1);
    for (int i = tmp.std.flags.vps_sub_layer_ordering_info_present_flag ? 0 : msl; i <= msl && !b->err; i++) {
        tmp.dpb.max_dec_pic_buffering_minus1[i] = (uint8_t)nvg_ue(b, nvg_nm(b, "vps_max_dec_pic_buffering_minus1[%d]", i));
        tmp.dpb.max_num_reorder_pics[i] = (uint8_t)nvg_ue(b, nvg_nm(b, "vps_max_num_reorder_pics[%d]", i));
        tmp.dpb.max_latency_increase_plus1[i] = nvg_ue(b, nvg_nm(b, "vps_max_latency_increase_plus1[%d]", i));
    }
    uint32_t max_layer_id = nvg_u(b, "vps_max_layer_id", 6);
    uint32_t nsets = nvg_ue(b, "vps_num_layer_sets_minus1");
    if (nsets > 1023) return -1;
    for (uint32_t i = 1; i <= nsets && !b->err; i++)
        for (uint32_t j = 0; j <= max_layer_id; j++) nvg_u(b, nvg_nm(b, "layer_id_included_flag[%u][%u]", i, j), 1);
    tmp.std.flags.vps_timing_info_present_flag = nvg_u(b, "vps_timing_info_present_flag", 1);
    if (tmp.std.flags.vps_timing_info_present_flag) {
        tmp.std.vps_num_units_in_tick = nvg_u(b, "vps_num_units_in_tick", 32);
        tmp.std.vps_time_scale = nvg_u(b, "vps_time_scale", 32);
        tmp.std.flags.vps_poc_proportional_to_timing_flag = nvg_u(b, "vps_poc_proportional_to_timing_flag", 1);
        if (tmp.std.flags.vps_poc_proportional_to_timing_flag) tmp.std.vps_num_ticks_poc_diff_one_minus1 = nvg_ue(b, "vps_num_ticks_poc_diff_one_minus1");
        /* the VPS HRD is not used by the decoder: with hrd parameters present the rest of the VPS is not parsed */
        if (nvg_ue(b, "vps_num_hrd_parameters") != 0) goto done;
    }
    nvg_u(b, "vps_extension_flag", 1);
done:
    if (b->err) return -1;
    if (tmp.std.vps_video_parameter_set_id >= NVG_HEVC_MAX_VPS) return -1;
    tmp.valid = 1;
    nvg_hevc_vps_fix(&tmp);
    ps->vps[tmp.std.vps_video_parameter_set_id] = tmp; ps->last_type = 32; ps->last_id = tmp.std.vps_video_parameter_set_id;
    nvg_hevc_vps_fix(&ps->vps[tmp.std.vps_video_parameter_set_id]);
    (void)v;
    return 0;
}

static void vui(nvg_br *b, nvg_hevc_sps *s)
{
    StdVideoH265SequenceParameterSetVui *v = &s->vui;
    memset(v, 0, sizeof *v);
    v->flags.aspect_ratio_info_present_flag = nvg_u(b, "aspect_ratio_info_present_flag", 1);
    if (v->flags.aspect_ratio_info_present_flag) {
        v->aspect_ratio_idc = (StdVideoH265AspectRatioIdc)nvg_u(b, "aspect_ratio_idc", 8);
        if (v->aspect_ratio_idc == 255) { v->sar_width = (uint16_t)nvg_u(b, "sar_width", 16); v->sar_height = (uint16_t)nvg_u(b, "sar_height", 16); }
    }
    v->flags.overscan_info_present_flag = nvg_u(b, "overscan_info_present_flag", 1);
    if (v->flags.overscan_info_present_flag) v->flags.overscan_appropriate_flag = nvg_u(b, "overscan_appropriate_flag", 1);
    v->flags.video_signal_type_present_flag = nvg_u(b, "video_signal_type_present_flag", 1);
    if (v->flags.video_signal_type_present_flag) {
        v->video_format = (uint8_t)nvg_u(b, "video_format", 3);
        v->flags.video_full_range_flag = nvg_u(b, "video_full_range_flag", 1);
        v->flags.colour_description_present_flag = nvg_u(b, "colour_description_present_flag", 1);
        if (v->flags.colour_description_present_flag) {
            v->colour_primaries = (uint8_t)nvg_u(b, "colour_primaries", 8);
            v->transfer_characteristics = (uint8_t)nvg_u(b, "transfer_characteristics", 8);
            v->matrix_coeffs = (uint8_t)nvg_u(b, "matrix_coeffs", 8);
        }
    }
    v->flags.chroma_loc_info_present_flag = nvg_u(b, "chroma_loc_info_present_flag", 1);
    if (v->flags.chroma_loc_info_present_flag) {
        v->chroma_sample_loc_type_top_field = (uint8_t)nvg_ue(b, "chroma_sample_loc_type_top_field");
        v->chroma_sample_loc_type_bottom_field = (uint8_t)nvg_ue(b, "chroma_sample_loc_type_bottom_field");
    }
    v->flags.neutral_chroma_indication_flag = nvg_u(b, "neutral_chroma_indication_flag", 1);
    v->flags.field_seq_flag = nvg_u(b, "field_seq_flag", 1);
    v->flags.frame_field_info_present_flag = nvg_u(b, "frame_field_info_present_flag", 1);
    v->flags.default_display_window_flag = nvg_u(b, "default_display_window_flag", 1);
    if (v->flags.default_display_window_flag) {
        v->def_disp_win_left_offset = (uint16_t)nvg_ue(b, "def_disp_win_left_offset");
        v->def_disp_win_right_offset = (uint16_t)nvg_ue(b, "def_disp_win_right_offset");
        v->def_disp_win_top_offset = (uint16_t)nvg_ue(b, "def_disp_win_top_offset");
        v->def_disp_win_bottom_offset = (uint16_t)nvg_ue(b, "def_disp_win_bottom_offset");
    }
    v->flags.vui_timing_info_present_flag = nvg_u(b, "vui_timing_info_present_flag", 1);
    if (v->flags.vui_timing_info_present_flag) {
        v->vui_num_units_in_tick = nvg_u(b, "vui_num_units_in_tick", 32);
        v->vui_time_scale = nvg_u(b, "vui_time_scale", 32);
        v->flags.vui_poc_proportional_to_timing_flag = nvg_u(b, "vui_poc_proportional_to_timing_flag", 1);
        if (v->flags.vui_poc_proportional_to_timing_flag) v->vui_num_ticks_poc_diff_one_minus1 = nvg_ue(b, "vui_num_ticks_poc_diff_one_minus1");
        v->flags.vui_hrd_parameters_present_flag = nvg_u(b, "vui_hrd_parameters_present_flag", 1);
        if (v->flags.vui_hrd_parameters_present_flag) hrd(b, &s->hrd, s->hrd_nal, s->hrd_vcl, 1, s->std.sps_max_sub_layers_minus1);
    }
    v->flags.bitstream_restriction_flag = nvg_u(b, "bitstream_restriction_flag", 1);
    if (v->flags.bitstream_restriction_flag) {
        v->flags.tiles_fixed_structure_flag = nvg_u(b, "tiles_fixed_structure_flag", 1);
        v->flags.motion_vectors_over_pic_boundaries_flag = nvg_u(b, "motion_vectors_over_pic_boundaries_flag", 1);
        v->flags.restricted_ref_pic_lists_flag = nvg_u(b, "restricted_ref_pic_lists_flag", 1);
        v->min_spatial_segmentation_idc = (uint16_t)nvg_ue(b, "min_spatial_segmentation_idc");
        v->max_bytes_per_pic_denom = (uint8_t)nvg_ue(b, "max_bytes_per_pic_denom");
        v->max_bits_per_min_cu_denom = (uint8_t)nvg_ue(b, "max_bits_per_min_cu_denom");
        v->log2_max_mv_length_horizontal = (uint8_t)nvg_ue(b, "log2_max_mv_length_horizontal");
        v->log2_max_mv_length_vertical = (uint8_t)nvg_ue(b, "log2_max_mv_length_vertical");
    }
}

static int parse_sps(nvg_hevc_ps *ps, nvg_br *b, int is_prefix_tmp)
{
    static _Thread_local nvg_hevc_sps tmp;   /* large: not on the stack; one per thread, decoders run in parallel */
    (void)is_prefix_tmp;
    memset(&tmp, 0, sizeof tmp);
    StdVideoH265SequenceParameterSet *s = &tmp.std;
    s->sps_video_parameter_set_id = (uint8_t)nvg_u(b, "sps_video_parameter_set_id", 4);
    int msl = (int)nvg_u(b, "sps_max_sub_layers_minus1", 3);
    s->sps_max_sub_layers_minus1 = (uint8_t)msl;
    if (msl == 7) return -2;                            /* multilayer sps_ext_or_max_sub_layers: unsupported, and 7 would index past the sub-layer arrays (V8) */
    s->flags.sps_temporal_id_nesting_flag = nvg_u(b, "sps_temporal_id_nesting_flag", 1);
    ptl(b, &tmp.ptl, msl);
    uint32_t id = nvg_ue(b, "sps_seq_parameter_set_id");
    if (id >= NVG_HEVC_MAX_SPS) return -1;
    s->sps_seq_parameter_set_id = (uint8_t)id;
    s->chroma_format_idc = (StdVideoH265ChromaFormatIdc)nvg_ue(b, "chroma_format_idc");
    if (s->chroma_format_idc > 3) return -1;
    if (s->chroma_format_idc == 3) s->flags.separate_colour_plane_flag = nvg_u(b, "separate_colour_plane_flag", 1);
    s->pic_width_in_luma_samples = nvg_ue(b, "pic_width_in_luma_samples");
    s->pic_height_in_luma_samples = nvg_ue(b, "pic_height_in_luma_samples");
    if (s->pic_width_in_luma_samples == 0 || s->pic_height_in_luma_samples == 0 || s->pic_width_in_luma_samples > 16384 || s->pic_height_in_luma_samples > 16384) return -1;
    s->flags.conformance_window_flag = nvg_u(b, "conformance_window_flag", 1);
    if (s->flags.conformance_window_flag) {
        s->conf_win_left_offset = nvg_ue(b, "conf_win_left_offset");
        s->conf_win_right_offset = nvg_ue(b, "conf_win_right_offset");
        s->conf_win_top_offset = nvg_ue(b, "conf_win_top_offset");
        s->conf_win_bottom_offset = nvg_ue(b, "conf_win_bottom_offset");
    }
    s->bit_depth_luma_minus8 = (uint8_t)nvg_ue(b, "bit_depth_luma_minus8");
    s->bit_depth_chroma_minus8 = (uint8_t)nvg_ue(b, "bit_depth_chroma_minus8");
    if (s->bit_depth_luma_minus8 > 8 || s->bit_depth_chroma_minus8 > 8) return -1;
    s->log2_max_pic_order_cnt_lsb_minus4 = (uint8_t)nvg_ue(b, "log2_max_pic_order_cnt_lsb_minus4");
    if (s->log2_max_pic_order_cnt_lsb_minus4 > 12) return -1;
    tmp.log2_max_poc_lsb = s->log2_max_pic_order_cnt_lsb_minus4 + 4;
    s->flags.sps_sub_layer_ordering_info_present_flag = nvg_u(b, "sps_sub_layer_ordering_info_present_flag", 1);
    for (int i = s->flags.sps_sub_layer_ordering_info_present_flag ? 0 : msl; i <= msl && !b->err && msl < 7; i++) {
        tmp.dpb.max_dec_pic_buffering_minus1[i] = (uint8_t)nvg_ue(b, nvg_nm(b, "sps_max_dec_pic_buffering_minus1[%d]", i));
        tmp.dpb.max_num_reorder_pics[i] = (uint8_t)nvg_ue(b, nvg_nm(b, "sps_max_num_reorder_pics[%d]", i));
        tmp.dpb.max_latency_increase_plus1[i] = nvg_ue(b, nvg_nm(b, "sps_max_latency_increase_plus1[%d]", i));
    }
    if (!s->flags.sps_sub_layer_ordering_info_present_flag)
        for (int i = 0; i < msl; i++) {
            tmp.dpb.max_dec_pic_buffering_minus1[i] = tmp.dpb.max_dec_pic_buffering_minus1[msl];
            tmp.dpb.max_num_reorder_pics[i] = tmp.dpb.max_num_reorder_pics[msl];
            tmp.dpb.max_latency_increase_plus1[i] = tmp.dpb.max_latency_increase_plus1[msl];
        }
    s->log2_min_luma_coding_block_size_minus3 = (uint8_t)nvg_ue(b, "log2_min_luma_coding_block_size_minus3");
    s->log2_diff_max_min_luma_coding_block_size = (uint8_t)nvg_ue(b, "log2_diff_max_min_luma_coding_block_size");
    s->log2_min_luma_transform_block_size_minus2 = (uint8_t)nvg_ue(b, "log2_min_luma_transform_block_size_minus2");
    s->log2_diff_max_min_luma_transform_block_size = (uint8_t)nvg_ue(b, "log2_diff_max_min_luma_transform_block_size");
    s->max_transform_hierarchy_depth_inter = (uint8_t)nvg_ue(b, "max_transform_hierarchy_depth_inter");
    s->max_transform_hierarchy_depth_intra = (uint8_t)nvg_ue(b, "max_transform_hierarchy_depth_intra");
    s->flags.scaling_list_enabled_flag = nvg_u(b, "scaling_list_enabled_flag", 1);
    if (s->flags.scaling_list_enabled_flag) {
        s->flags.sps_scaling_list_data_present_flag = nvg_u(b, "sps_scaling_list_data_present_flag", 1);
        if (s->flags.sps_scaling_list_data_present_flag) scaling_data(b, &tmp.sl);
    }
    s->flags.amp_enabled_flag = nvg_u(b, "amp_enabled_flag", 1);
    s->flags.sample_adaptive_offset_enabled_flag = nvg_u(b, "sample_adaptive_offset_enabled_flag", 1);
    s->flags.pcm_enabled_flag = nvg_u(b, "pcm_enabled_flag", 1);
    if (s->flags.pcm_enabled_flag) {
        s->pcm_sample_bit_depth_luma_minus1 = (uint8_t)nvg_u(b, "pcm_sample_bit_depth_luma_minus1", 4);
        s->pcm_sample_bit_depth_chroma_minus1 = (uint8_t)nvg_u(b, "pcm_sample_bit_depth_chroma_minus1", 4);
        s->log2_min_pcm_luma_coding_block_size_minus3 = (uint8_t)nvg_ue(b, "log2_min_pcm_luma_coding_block_size_minus3");
        s->log2_diff_max_min_pcm_luma_coding_block_size = (uint8_t)nvg_ue(b, "log2_diff_max_min_pcm_luma_coding_block_size");
        s->flags.pcm_loop_filter_disabled_flag = nvg_u(b, "pcm_loop_filter_disabled_flag", 1);
    }
    uint32_t nrps = nvg_ue(b, "num_short_term_ref_pic_sets");
    if (nrps > 64) return -1;
    s->num_short_term_ref_pic_sets = (uint8_t)nrps;
    nvg_hevc_rps sets[NVG_HEVC_MAX_RPS];
    for (uint32_t i = 0; i < nrps && !b->err; i++) {
        st_rps(b, (int)i, (int)nrps, &tmp.st_rps[i], &tmp.rps[i], sets, NULL);
        sets[i] = tmp.rps[i];
    }
    s->flags.long_term_ref_pics_present_flag = nvg_u(b, "long_term_ref_pics_present_flag", 1);
    if (s->flags.long_term_ref_pics_present_flag) {
        uint32_t n = nvg_ue(b, "num_long_term_ref_pics_sps");
        if (n > 32) return -1;
        s->num_long_term_ref_pics_sps = (uint8_t)n;
        for (uint32_t i = 0; i < n && !b->err; i++) {
            tmp.lt.lt_ref_pic_poc_lsb_sps[i] = nvg_u(b, nvg_nm(b, "lt_ref_pic_poc_lsb_sps[%u]", i), tmp.log2_max_poc_lsb);
            if (nvg_u(b, nvg_nm(b, "used_by_curr_pic_lt_sps_flag[%u]", i), 1)) tmp.lt.used_by_curr_pic_lt_sps_flag |= 1u << i;
        }
    }
    s->flags.sps_temporal_mvp_enabled_flag = nvg_u(b, "sps_temporal_mvp_enabled_flag", 1);
    s->flags.strong_intra_smoothing_enabled_flag = nvg_u(b, "strong_intra_smoothing_enabled_flag", 1);
    s->flags.vui_parameters_present_flag = nvg_u(b, "vui_parameters_present_flag", 1);
    if (s->flags.vui_parameters_present_flag) vui(b, &tmp);
    s->flags.sps_extension_present_flag = nvg_u(b, "sps_extension_present_flag", 1);
    if (s->flags.sps_extension_present_flag) {
        s->flags.sps_range_extension_flag = nvg_u(b, "sps_range_extension_flag", 1);
        int multilayer = (int)nvg_u(b, "sps_multilayer_extension_flag", 1);
        int ext3d = (int)nvg_u(b, "sps_3d_extension_flag", 1);
        s->flags.sps_scc_extension_flag = nvg_u(b, "sps_scc_extension_flag", 1);
        nvg_u(b, "sps_extension_4bits", 4);
        if (multilayer || ext3d) tmp.unsupported = 1;
        if (s->flags.sps_scc_extension_flag) tmp.unsupported = 2;
        if (s->flags.sps_range_extension_flag) {
            s->flags.transform_skip_rotation_enabled_flag = nvg_u(b, "transform_skip_rotation_enabled_flag", 1);
            s->flags.transform_skip_context_enabled_flag = nvg_u(b, "transform_skip_context_enabled_flag", 1);
            s->flags.implicit_rdpcm_enabled_flag = nvg_u(b, "implicit_rdpcm_enabled_flag", 1);
            s->flags.explicit_rdpcm_enabled_flag = nvg_u(b, "explicit_rdpcm_enabled_flag", 1);
            s->flags.extended_precision_processing_flag = nvg_u(b, "extended_precision_processing_flag", 1);
            s->flags.intra_smoothing_disabled_flag = nvg_u(b, "intra_smoothing_disabled_flag", 1);
            s->flags.high_precision_offsets_enabled_flag = nvg_u(b, "high_precision_offsets_enabled_flag", 1);
            s->flags.persistent_rice_adaptation_enabled_flag = nvg_u(b, "persistent_rice_adaptation_enabled_flag", 1);
            s->flags.cabac_bypass_alignment_enabled_flag = nvg_u(b, "cabac_bypass_alignment_enabled_flag", 1);
        }
    }
    if (b->err) return -1;
    tmp.chroma_array_type = s->flags.separate_colour_plane_flag ? 0 : (int)s->chroma_format_idc;
    tmp.ctb_log2 = (uint32_t)(s->log2_min_luma_coding_block_size_minus3 + 3 + s->log2_diff_max_min_luma_coding_block_size);
    if (tmp.ctb_log2 < 3 || tmp.ctb_log2 > 6) return -1;
    tmp.width = s->pic_width_in_luma_samples; tmp.height = s->pic_height_in_luma_samples;
    uint32_t sw = (tmp.chroma_array_type == 1 || tmp.chroma_array_type == 2) ? 2u : 1u;
    uint32_t sh = (tmp.chroma_array_type == 1) ? 2u : 1u;
    uint32_t cl = s->conf_win_left_offset * sw, cr = s->conf_win_right_offset * sw, ct = s->conf_win_top_offset * sh, cb = s->conf_win_bottom_offset * sh;
    if (cl + cr >= tmp.width || ct + cb >= tmp.height) return -1;
    tmp.crop_x = cl; tmp.crop_y = ct; tmp.crop_w = tmp.width - cl - cr; tmp.crop_h = tmp.height - ct - cb;
    tmp.valid = 1;
    fix_sps(&tmp);
    ps->sps[id] = tmp; ps->last_type = 33; ps->last_id = (int)id;
    fix_sps(&ps->sps[id]);
    return tmp.unsupported ? -2 : 0;
}

static int parse_pps(nvg_hevc_ps *ps, nvg_br *b)
{
    nvg_hevc_pps tmp; memset(&tmp, 0, sizeof tmp);
    StdVideoH265PictureParameterSet *p = &tmp.std;
    uint32_t id = nvg_ue(b, "pps_pic_parameter_set_id"), sid = nvg_ue(b, "pps_seq_parameter_set_id");
    if (id >= NVG_HEVC_MAX_PPS || sid >= NVG_HEVC_MAX_SPS) return -1;
    p->pps_pic_parameter_set_id = (uint8_t)id; p->pps_seq_parameter_set_id = (uint8_t)sid;
    p->flags.dependent_slice_segments_enabled_flag = nvg_u(b, "dependent_slice_segments_enabled_flag", 1);
    p->flags.output_flag_present_flag = nvg_u(b, "output_flag_present_flag", 1);
    p->num_extra_slice_header_bits = (uint8_t)nvg_u(b, "num_extra_slice_header_bits", 3);
    p->flags.sign_data_hiding_enabled_flag = nvg_u(b, "sign_data_hiding_enabled_flag", 1);
    p->flags.cabac_init_present_flag = nvg_u(b, "cabac_init_present_flag", 1);
    p->num_ref_idx_l0_default_active_minus1 = (uint8_t)nvg_ue(b, "num_ref_idx_l0_default_active_minus1");
    p->num_ref_idx_l1_default_active_minus1 = (uint8_t)nvg_ue(b, "num_ref_idx_l1_default_active_minus1");
    p->init_qp_minus26 = (int8_t)nvg_se(b, "init_qp_minus26");
    p->flags.constrained_intra_pred_flag = nvg_u(b, "constrained_intra_pred_flag", 1);
    p->flags.transform_skip_enabled_flag = nvg_u(b, "transform_skip_enabled_flag", 1);
    p->flags.cu_qp_delta_enabled_flag = nvg_u(b, "cu_qp_delta_enabled_flag", 1);
    if (p->flags.cu_qp_delta_enabled_flag) p->diff_cu_qp_delta_depth = (uint8_t)nvg_ue(b, "diff_cu_qp_delta_depth");
    p->pps_cb_qp_offset = (int8_t)nvg_se(b, "pps_cb_qp_offset");
    p->pps_cr_qp_offset = (int8_t)nvg_se(b, "pps_cr_qp_offset");
    p->flags.pps_slice_chroma_qp_offsets_present_flag = nvg_u(b, "pps_slice_chroma_qp_offsets_present_flag", 1);
    p->flags.weighted_pred_flag = nvg_u(b, "weighted_pred_flag", 1);
    p->flags.weighted_bipred_flag = nvg_u(b, "weighted_bipred_flag", 1);
    p->flags.transquant_bypass_enabled_flag = nvg_u(b, "transquant_bypass_enabled_flag", 1);
    p->flags.tiles_enabled_flag = nvg_u(b, "tiles_enabled_flag", 1);
    p->flags.entropy_coding_sync_enabled_flag = nvg_u(b, "entropy_coding_sync_enabled_flag", 1);
    p->flags.uniform_spacing_flag = 1;
    p->flags.loop_filter_across_tiles_enabled_flag = 1;
    if (p->flags.tiles_enabled_flag) {
        uint32_t nc = nvg_ue(b, "num_tile_columns_minus1"), nr = nvg_ue(b, "num_tile_rows_minus1");
        if (nc >= STD_VIDEO_H265_CHROMA_QP_OFFSET_TILE_COLS_LIST_SIZE || nr >= STD_VIDEO_H265_CHROMA_QP_OFFSET_TILE_ROWS_LIST_SIZE) return -1;
        p->num_tile_columns_minus1 = (uint8_t)nc; p->num_tile_rows_minus1 = (uint8_t)nr;
        p->flags.uniform_spacing_flag = nvg_u(b, "uniform_spacing_flag", 1);
        if (!p->flags.uniform_spacing_flag) {
            for (uint32_t i = 0; i < nc && !b->err; i++) p->column_width_minus1[i] = (uint16_t)nvg_ue(b, nvg_nm(b, "column_width_minus1[%u]", i));
            for (uint32_t i = 0; i < nr && !b->err; i++) p->row_height_minus1[i] = (uint16_t)nvg_ue(b, nvg_nm(b, "row_height_minus1[%u]", i));
        }
        p->flags.loop_filter_across_tiles_enabled_flag = nvg_u(b, "loop_filter_across_tiles_enabled_flag", 1);
    }
    p->flags.pps_loop_filter_across_slices_enabled_flag = nvg_u(b, "pps_loop_filter_across_slices_enabled_flag", 1);
    p->flags.deblocking_filter_control_present_flag = nvg_u(b, "deblocking_filter_control_present_flag", 1);
    if (p->flags.deblocking_filter_control_present_flag) {
        p->flags.deblocking_filter_override_enabled_flag = nvg_u(b, "deblocking_filter_override_enabled_flag", 1);
        p->flags.pps_deblocking_filter_disabled_flag = nvg_u(b, "pps_deblocking_filter_disabled_flag", 1);
        if (!p->flags.pps_deblocking_filter_disabled_flag) {
            p->pps_beta_offset_div2 = (int8_t)nvg_se(b, "pps_beta_offset_div2");
            p->pps_tc_offset_div2 = (int8_t)nvg_se(b, "pps_tc_offset_div2");
        }
    }
    p->flags.pps_scaling_list_data_present_flag = nvg_u(b, "pps_scaling_list_data_present_flag", 1);
    if (p->flags.pps_scaling_list_data_present_flag) scaling_data(b, &tmp.sl);
    p->flags.lists_modification_present_flag = nvg_u(b, "lists_modification_present_flag", 1);
    p->log2_parallel_merge_level_minus2 = (uint8_t)nvg_ue(b, "log2_parallel_merge_level_minus2");
    p->flags.slice_segment_header_extension_present_flag = nvg_u(b, "slice_segment_header_extension_present_flag", 1);
    p->flags.pps_extension_present_flag = nvg_u(b, "pps_extension_present_flag", 1);
    if (p->flags.pps_extension_present_flag) {
        p->flags.pps_range_extension_flag = nvg_u(b, "pps_range_extension_flag", 1);
        int ml = (int)nvg_u(b, "pps_multilayer_extension_flag", 1), e3 = (int)nvg_u(b, "pps_3d_extension_flag", 1);
        int scc = (int)nvg_u(b, "pps_scc_extension_flag", 1);
        nvg_u(b, "pps_extension_4bits", 4);
        if (ml || e3) tmp.unsupported = 1;
        if (scc) tmp.unsupported = 2;
        if (p->flags.pps_range_extension_flag && !tmp.unsupported) {
            if (p->flags.transform_skip_enabled_flag) p->log2_max_transform_skip_block_size_minus2 = (uint8_t)nvg_ue(b, "log2_max_transform_skip_block_size_minus2");
            p->flags.cross_component_prediction_enabled_flag = nvg_u(b, "cross_component_prediction_enabled_flag", 1);
            p->flags.chroma_qp_offset_list_enabled_flag = nvg_u(b, "chroma_qp_offset_list_enabled_flag", 1);
            if (p->flags.chroma_qp_offset_list_enabled_flag) {
                p->diff_cu_chroma_qp_offset_depth = (uint8_t)nvg_ue(b, "diff_cu_chroma_qp_offset_depth");
                uint32_t len = nvg_ue(b, "chroma_qp_offset_list_len_minus1");
                if (len >= STD_VIDEO_H265_CHROMA_QP_OFFSET_LIST_SIZE) return -1;
                p->chroma_qp_offset_list_len_minus1 = (uint8_t)len;
                for (uint32_t i = 0; i <= len && !b->err; i++) {
                    p->cb_qp_offset_list[i] = (int8_t)nvg_se(b, nvg_nm(b, "cb_qp_offset_list[%u]", i));
                    p->cr_qp_offset_list[i] = (int8_t)nvg_se(b, nvg_nm(b, "cr_qp_offset_list[%u]", i));
                }
            }
            p->log2_sao_offset_scale_luma = (uint8_t)nvg_ue(b, "log2_sao_offset_scale_luma");
            p->log2_sao_offset_scale_chroma = (uint8_t)nvg_ue(b, "log2_sao_offset_scale_chroma");
        }
    }
    if (b->err) return -1;
    tmp.valid = 1;
    nvg_hevc_pps_fix(&tmp);
    ps->pps[id] = tmp; ps->last_type = 34; ps->last_id = (int)id;
    nvg_hevc_pps_fix(&ps->pps[id]);
    return tmp.unsupported ? -2 : 0;
}

int nvg_hevc_parse_param_nal(nvg_hevc_ps *ps, const uint8_t *nal, size_t n, nvg_trace_fn tr, void *tctx)
{
    static _Thread_local uint8_t sc[8192];
    nvg_br b; int type, layer, tid;
    if (n < 3) return -1;
    if (n > sizeof sc) n = sizeof sc;
    size_t rn = nvg_unescape(nal, n, sc);
    nvg_br_init(&b, sc, rn); b.trace = tr; b.tctx = tctx;
    if (nal_header(&b, &type, &layer, &tid)) return -1;
    if (layer != 0) return -2;
    int rc;
    if (type == 32) rc = parse_vps(ps, &b);
    else if (type == 33) rc = parse_sps(ps, &b, 0);
    else if (type == 34) rc = parse_pps(ps, &b);
    else return -1;
    return rc;
}

int nvg_hevc_parse_slice(const nvg_hevc_ps *ps, const uint8_t *nal, size_t n, nvg_hevc_slice *o, nvg_trace_fn tr, void *tctx)
{
    uint8_t sc[8192];
    nvg_br b; int truncated = 0;
    memset(o, 0, sizeof *o);
    if (n < 3) return -1;
    if (n > sizeof sc) { n = sizeof sc; truncated = 1; }
    size_t rn = nvg_unescape(nal, n, sc);
    nvg_br_init(&b, sc, rn); b.trace = tr; b.tctx = tctx;
    if (nal_header(&b, &o->nal_unit_type, &o->layer_id, &o->temporal_id)) return -1;
    if (o->nal_unit_type > 21 || o->layer_id != 0) return -1;
    o->irap = o->nal_unit_type >= 16 && o->nal_unit_type <= 23;
    o->idr = o->nal_unit_type == 19 || o->nal_unit_type == 20;
    o->first_slice_segment_in_pic = (int)nvg_u(&b, "first_slice_segment_in_pic_flag", 1);
    if (o->irap) o->no_output_of_prior_pics = (int)nvg_u(&b, "no_output_of_prior_pics_flag", 1);
    o->pps_id = nvg_ue(&b, "slice_pic_parameter_set_id");
    if (o->pps_id >= NVG_HEVC_MAX_PPS || !ps->pps[o->pps_id].valid) return -1;
    const nvg_hevc_pps *pp = &ps->pps[o->pps_id];
    if (pp->std.pps_seq_parameter_set_id >= NVG_HEVC_MAX_SPS || !ps->sps[pp->std.pps_seq_parameter_set_id].valid) return -1;
    const nvg_hevc_sps *s = &ps->sps[pp->std.pps_seq_parameter_set_id];
    if (!o->first_slice_segment_in_pic) {
        if (pp->std.flags.dependent_slice_segments_enabled_flag) o->dependent_slice_segment = (int)nvg_u(&b, "dependent_slice_segment_flag", 1);
        uint32_t ctbs = ((s->width + (1u << s->ctb_log2) - 1) >> s->ctb_log2) * ((s->height + (1u << s->ctb_log2) - 1) >> s->ctb_log2);
        o->segment_address = nvg_u(&b, "slice_segment_address", ceil_log2(ctbs));
    }
    o->pic_output_flag = 1;
    if (!o->dependent_slice_segment) {
        for (int i = 0; i < pp->std.num_extra_slice_header_bits; i++) nvg_u(&b, nvg_nm(&b, "slice_reserved_flag[%d]", i), 1);
        o->slice_type = nvg_ue(&b, "slice_type");
        if (o->slice_type > 2) return -1;
        if (pp->std.flags.output_flag_present_flag) o->pic_output_flag = (int)nvg_u(&b, "pic_output_flag", 1);
        if (s->std.flags.separate_colour_plane_flag) nvg_u(&b, "colour_plane_id", 2);
        if (!o->idr) {
            o->poc_lsb = nvg_u(&b, "slice_pic_order_cnt_lsb", s->log2_max_poc_lsb);
            o->short_term_ref_pic_set_sps_flag = (int)nvg_u(&b, "short_term_ref_pic_set_sps_flag", 1);
            int nrps = s->std.num_short_term_ref_pic_sets;
            if (!o->short_term_ref_pic_set_sps_flag) {
                StdVideoH265ShortTermRefPicSet tmp; size_t p0 = b.pos; int nd = 0;
                nvg_hevc_rps sets[NVG_HEVC_MAX_RPS];
                for (int i = 0; i < nrps; i++) sets[i] = s->rps[i];
                st_rps(&b, nrps, nrps, &tmp, &o->rps, sets, &nd);
                o->rps_bits = (int)(b.pos - p0);
                o->num_delta_pocs_of_ref_rps_idx = tmp.flags.inter_ref_pic_set_prediction_flag ? nd : 0;
            } else {
                if (nrps > 1) o->short_term_ref_pic_set_idx = nvg_u(&b, "short_term_ref_pic_set_idx", ceil_log2((unsigned)nrps));
                if ((int)o->short_term_ref_pic_set_idx >= nrps && nrps > 0) return -1;
                if (nrps == 0) return -1;
                o->rps = s->rps[o->short_term_ref_pic_set_idx];
            }
            if (s->std.flags.long_term_ref_pics_present_flag) {
                uint32_t nsps = 0;
                if (s->std.num_long_term_ref_pics_sps > 0) nsps = nvg_ue(&b, "num_long_term_sps");
                uint32_t npics = nvg_ue(&b, "num_long_term_pics");
                if (nsps > s->std.num_long_term_ref_pics_sps || nsps + npics > 32) return -1;
                o->num_lt = (int)(nsps + npics);
                uint32_t prev_msb = 0;
                for (uint32_t i = 0; i < nsps + npics && !b.err; i++) {
                    if (i < nsps) {
                        uint32_t idx = 0;
                        if (s->std.num_long_term_ref_pics_sps > 1) idx = nvg_u(&b, nvg_nm(&b, "lt_idx_sps[%u]", i), ceil_log2(s->std.num_long_term_ref_pics_sps));
                        if (idx >= s->std.num_long_term_ref_pics_sps) return -1;
                        o->lt_poc[i] = (int32_t)s->lt.lt_ref_pic_poc_lsb_sps[idx];
                        o->lt_used[i] = (uint8_t)((s->lt.used_by_curr_pic_lt_sps_flag >> idx) & 1u);
                    } else {
                        o->lt_poc[i] = (int32_t)nvg_u(&b, nvg_nm(&b, "poc_lsb_lt[%u]", i), s->log2_max_poc_lsb);
                        o->lt_used[i] = (uint8_t)nvg_u(&b, nvg_nm(&b, "used_by_curr_pic_lt_flag[%u]", i), 1);
                    }
                    o->lt_msb_present[i] = (uint8_t)nvg_u(&b, nvg_nm(&b, "delta_poc_msb_present_flag[%u]", i), 1);
                    uint32_t cyc = 0;
                    if (o->lt_msb_present[i]) cyc = nvg_ue(&b, nvg_nm(&b, "delta_poc_msb_cycle_lt[%u]", i));
                    /* DeltaPocMsbCycleLt accumulates, restarting at the start of the explicit entries (7-52) */
                    if (i == 0 || i == nsps) o->lt_msb_cycle[i] = cyc; else o->lt_msb_cycle[i] = cyc + prev_msb;
                    prev_msb = o->lt_msb_cycle[i];
                }
            }
            if (s->std.flags.sps_temporal_mvp_enabled_flag) o->temporal_mvp = (int)nvg_u(&b, "slice_temporal_mvp_enabled_flag", 1);
        }
        int sao_luma = 0, sao_chroma = 0;
        if (s->std.flags.sample_adaptive_offset_enabled_flag) {
            sao_luma = (int)nvg_u(&b, "slice_sao_luma_flag", 1);
            if (s->chroma_array_type) sao_chroma = (int)nvg_u(&b, "slice_sao_chroma_flag", 1);
        }
        int total = 0;
        for (int i = 0; i < o->rps.num_neg; i++) total += o->rps.used_s0[i];
        for (int i = 0; i < o->rps.num_pos; i++) total += o->rps.used_s1[i];
        for (int i = 0; i < o->num_lt; i++) total += o->lt_used[i];
        o->num_pic_total_curr = total;
        if (o->slice_type != 2) {
            int is_b = o->slice_type == 0;
            o->num_ref_idx_active[0] = pp->std.num_ref_idx_l0_default_active_minus1 + 1;
            o->num_ref_idx_active[1] = is_b ? pp->std.num_ref_idx_l1_default_active_minus1 + 1 : 0;
            if (nvg_u(&b, "num_ref_idx_active_override_flag", 1)) {
                o->num_ref_idx_active[0] = (int)nvg_ue(&b, "num_ref_idx_l0_active_minus1") + 1;
                if (is_b) o->num_ref_idx_active[1] = (int)nvg_ue(&b, "num_ref_idx_l1_active_minus1") + 1;
            }
            if (o->num_ref_idx_active[0] > 16 || o->num_ref_idx_active[1] > 16) return -1;
            if (pp->std.flags.lists_modification_present_flag && total > 1) {
                int bits = ceil_log2((unsigned)total);
                for (int lx = 0; lx <= (is_b ? 1 : 0); lx++) {
                    if (nvg_u(&b, nvg_nm(&b, "ref_pic_list_modification_flag_l%d", lx), 1))
                        for (int i = 0; i < o->num_ref_idx_active[lx] && !b.err; i++) nvg_u(&b, nvg_nm(&b, "list_entry_l%d[%d]", lx, i), bits);
                }
            }
            if (is_b) nvg_u(&b, "mvd_l1_zero_flag", 1);
            if (pp->std.flags.cabac_init_present_flag) nvg_u(&b, "cabac_init_flag", 1);
            int col_l0 = 1;
            if (o->temporal_mvp) {
                if (is_b) col_l0 = (int)nvg_u(&b, "collocated_from_l0_flag", 1);
                if ((col_l0 && o->num_ref_idx_active[0] > 1) || (!col_l0 && o->num_ref_idx_active[1] > 1)) nvg_ue(&b, "collocated_ref_idx");
            }
            if ((pp->std.flags.weighted_pred_flag && !is_b) || (pp->std.flags.weighted_bipred_flag && is_b)) {
                nvg_ue(&b, "luma_log2_weight_denom");
                if (s->chroma_array_type) nvg_se(&b, "delta_chroma_log2_weight_denom");
                for (int lx = 0; lx <= (is_b ? 1 : 0); lx++) {
                    int cnt = o->num_ref_idx_active[lx];
                    uint8_t lf[16] = {0}, cf[16] = {0};
                    for (int i = 0; i < cnt && !b.err; i++) lf[i] = (uint8_t)nvg_u(&b, nvg_nm(&b, "luma_weight_l%d_flag[%d]", lx, i), 1);
                    if (s->chroma_array_type) for (int i = 0; i < cnt && !b.err; i++) cf[i] = (uint8_t)nvg_u(&b, nvg_nm(&b, "chroma_weight_l%d_flag[%d]", lx, i), 1);
                    for (int i = 0; i < cnt && !b.err; i++) {
                        if (lf[i]) { nvg_se(&b, nvg_nm(&b, "delta_luma_weight_l%d[%d]", lx, i)); nvg_se(&b, nvg_nm(&b, "luma_offset_l%d[%d]", lx, i)); }
                        if (cf[i]) for (int j = 0; j < 2; j++) {
                            nvg_se(&b, nvg_nm(&b, "delta_chroma_weight_l%d[%d][%d]", lx, i, j));
                            nvg_se(&b, nvg_nm(&b, "delta_chroma_offset_l%d[%d][%d]", lx, i, j));
                        }
                    }
                }
            }
            nvg_ue(&b, "five_minus_max_num_merge_cand");
            if (s->std.motion_vector_resolution_control_idc == 2) nvg_u(&b, "use_integer_mv_flag", 1);
        }
        o->slice_qp_delta = nvg_se(&b, "slice_qp_delta");
        if (pp->std.flags.pps_slice_chroma_qp_offsets_present_flag) { nvg_se(&b, "slice_cb_qp_offset"); nvg_se(&b, "slice_cr_qp_offset"); }
        if (pp->std.flags.chroma_qp_offset_list_enabled_flag) nvg_u(&b, "cu_chroma_qp_offset_enabled_flag", 1);
        int override = 0, dis = pp->std.flags.pps_deblocking_filter_disabled_flag;
        if (pp->std.flags.deblocking_filter_override_enabled_flag) override = (int)nvg_u(&b, "deblocking_filter_override_flag", 1);
        if (override) {
            dis = (int)nvg_u(&b, "slice_deblocking_filter_disabled_flag", 1);
            if (!dis) { nvg_se(&b, "slice_beta_offset_div2"); nvg_se(&b, "slice_tc_offset_div2"); }
        }
        if (pp->std.flags.pps_loop_filter_across_slices_enabled_flag && (sao_luma || sao_chroma || !dis)) nvg_u(&b, "slice_loop_filter_across_slices_enabled_flag", 1);
    }
    if (pp->std.flags.tiles_enabled_flag || pp->std.flags.entropy_coding_sync_enabled_flag) {
        o->num_entry_points = nvg_ue(&b, "num_entry_point_offsets");
        if (o->num_entry_points > 0 && !b.err) {
            uint32_t len = nvg_ue(&b, "offset_len_minus1") + 1;
            if (len > 32) return -1;
            for (uint32_t i = 0; i < o->num_entry_points && !b.err; i++) nvg_u(&b, nvg_nm(&b, "entry_point_offset_minus1[%u]", i), (int)len);
        }
    }
    if (pp->std.flags.slice_segment_header_extension_present_flag && !b.err) {
        uint32_t len = nvg_ue(&b, "slice_segment_header_extension_length");
        for (uint32_t i = 0; i < len && !b.err; i++) nvg_u(&b, nvg_nm(&b, "slice_segment_header_extension_data_byte[%u]", i), 8);
    }
    if (b.err) return truncated ? 0 : -1;
    return 0;
}
