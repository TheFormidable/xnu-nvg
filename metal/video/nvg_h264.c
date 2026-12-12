#include "nvg_h264.h"
#include <string.h>

#define MAXRBSP (1u << 20)

static const uint8_t k_zz4[16] = {0,1,4,8,5,2,3,6,9,12,13,10,7,11,14,15};  /* not needed by the parser: lists are kept as parsed */
static const uint8_t k_def4_intra[16] = {6,13,13,20,20,20,28,28,28,28,32,32,32,37,37,42};
static const uint8_t k_def4_inter[16] = {10,14,14,20,20,20,24,24,24,24,27,27,27,30,30,34};
static const uint8_t k_def8_intra[64] = {6,10,10,13,11,13,16,16,16,16,18,18,18,18,18,23,23,23,23,23,23,25,25,25,25,25,25,25,27,27,27,27,
    27,27,27,27,29,29,29,29,29,29,29,31,31,31,31,31,31,33,33,33,33,33,36,36,36,36,38,38,38,40,40,42};
static const uint8_t k_def8_inter[64] = {9,13,13,15,13,15,17,17,17,17,19,19,19,19,19,21,21,21,21,21,21,22,22,22,22,22,22,22,24,24,24,24,
    24,24,24,24,25,25,25,25,25,25,25,27,27,27,27,27,27,28,28,28,28,28,30,30,30,30,32,32,32,33,33,35};

/* the unescaped RBSP of a NAL (header bytes included) in a heap-free scratch of this size is too big for the stack:
 * parameter sets and slice headers are small, so only the first 4 KiB of the NAL is unescaped for slices */
static int begin(const uint8_t *nal, size_t n, size_t cap, uint8_t *scratch, nvg_br *b, nvg_trace_fn tr, void *tctx, size_t *rn)
{
    if (n < 2) return -1;
    if (n > cap) n = cap;
    *rn = nvg_unescape(nal, n, scratch);
    nvg_br_init(b, scratch, *rn);
    b->trace = tr; b->tctx = tctx;
    return 0;
}

static int nal_header(nvg_br *b, int *ref_idc, int *type)
{
    nvg_u(b, "forbidden_zero_bit", 1);
    *ref_idc = (int)nvg_u(b, "nal_ref_idc", 2);
    *type = (int)nvg_u(b, "nal_unit_type", 5);
    return b->err ? -1 : 0;
}

static void scaling_list(nvg_br *b, int idx, uint8_t *list, int size, uint16_t *use_default)
{
    int last = 8, next = 8;
    for (int j = 0; j < size; j++) {
        if (next != 0) {
            int delta = nvg_se(b, nvg_nm(b, "delta_scale[%d][%d]", idx, j));
            next = (last + delta + 256) % 256;
            if (j == 0 && next == 0) *use_default |= (uint16_t)(1u << idx);
        }
        list[j] = (uint8_t)(next == 0 ? last : next);
        last = list[j];
    }
}

/* Reads present flags and lists. nlists = 8 or 12 (SPS) / 6+2*t8 or 6+6*t8 (PPS). fall = the fall-back list set
 * (SPS: the defaults, PPS: the SPS's lists or defaults), applied for lists that are absent (rule A / rule B). */
static void read_scaling(nvg_br *b, StdVideoH264ScalingLists *sl, int nlists, const StdVideoH264ScalingLists *fall, int is_sps)
{
    memset(sl, 0, sizeof *sl);
    for (int i = 0; i < nlists; i++) {
        int present = (int)nvg_u(b, nvg_nm(b, "%s_scaling_list_present_flag[%d]", is_sps ? "seq" : "pic", i), 1);
        int is8 = i >= 6;
        uint8_t *dst = is8 ? sl->ScalingList8x8[i - 6] : sl->ScalingList4x4[i];
        int size = is8 ? 64 : 16;
        if (present) {
            sl->scaling_list_present_mask |= (uint16_t)(1u << i);
            scaling_list(b, i, dst, size, &sl->use_default_scaling_matrix_mask);
            if (sl->use_default_scaling_matrix_mask & (1u << i)) {
                const uint8_t *d = is8 ? ((i - 6) & 1 ? k_def8_inter : k_def8_intra) : (i < 3 ? k_def4_intra : k_def4_inter);
                memcpy(dst, d, (size_t)size);
            }
        } else {
            /* fall-back: lists 0,3,6,7 (and 8x8 first of each kind) take the fall-back set (defaults for the SPS; for the PPS
             * the SPS's); the others copy the previous list of their kind */
            int first = (i == 0 || i == 3 || i == 6 || i == 7);
            if (first) {
                const uint8_t *src = fall ? (is8 ? fall->ScalingList8x8[i - 6] : fall->ScalingList4x4[i]) : NULL;
                if (src) memcpy(dst, src, (size_t)size);
                else memcpy(dst, is8 ? ((i - 6) & 1 ? k_def8_inter : k_def8_intra) : (i < 3 ? k_def4_intra : k_def4_inter), (size_t)size);
            } else {
                int prev = is8 ? i - 2 : i - 1;
                const uint8_t *src = is8 ? sl->ScalingList8x8[prev - 6] : sl->ScalingList4x4[prev];
                memcpy(dst, src, (size_t)size);
            }
        }
    }
    (void)k_zz4;
}

static void hrd(nvg_br *b, StdVideoH264HrdParameters *h)
{
    memset(h, 0, sizeof *h);
    uint32_t cnt = nvg_ue(b, "cpb_cnt_minus1");
    h->cpb_cnt_minus1 = (uint8_t)cnt;
    h->bit_rate_scale = (uint8_t)nvg_u(b, "bit_rate_scale", 4);
    h->cpb_size_scale = (uint8_t)nvg_u(b, "cpb_size_scale", 4);
    for (uint32_t i = 0; i <= cnt && i < STD_VIDEO_H264_CPB_CNT_LIST_SIZE && !b->err; i++) {
        h->bit_rate_value_minus1[i] = nvg_ue(b, nvg_nm(b, "bit_rate_value_minus1[%u]", i));
        h->cpb_size_value_minus1[i] = nvg_ue(b, nvg_nm(b, "cpb_size_value_minus1[%u]", i));
        h->cbr_flag[i] = (uint8_t)nvg_u(b, nvg_nm(b, "cbr_flag[%u]", i), 1);
    }
    if (cnt >= STD_VIDEO_H264_CPB_CNT_LIST_SIZE) b->err = 1;
    h->initial_cpb_removal_delay_length_minus1 = nvg_u(b, "initial_cpb_removal_delay_length_minus1", 5);
    h->cpb_removal_delay_length_minus1 = nvg_u(b, "cpb_removal_delay_length_minus1", 5);
    h->dpb_output_delay_length_minus1 = nvg_u(b, "dpb_output_delay_length_minus1", 5);
    h->time_offset_length = nvg_u(b, "time_offset_length", 5);
}

static void vui(nvg_br *b, nvg_h264_sps *s)
{
    StdVideoH264SequenceParameterSetVui *v = &s->vui;
    memset(v, 0, sizeof *v);
    v->flags.aspect_ratio_info_present_flag = nvg_u(b, "aspect_ratio_info_present_flag", 1);
    if (v->flags.aspect_ratio_info_present_flag) {
        v->aspect_ratio_idc = (StdVideoH264AspectRatioIdc)nvg_u(b, "aspect_ratio_idc", 8);
        if (v->aspect_ratio_idc == 255) {
            v->sar_width = (uint16_t)nvg_u(b, "sar_width", 16);
            v->sar_height = (uint16_t)nvg_u(b, "sar_height", 16);
        }
    }
    v->flags.overscan_info_present_flag = nvg_u(b, "overscan_info_present_flag", 1);
    if (v->flags.overscan_info_present_flag) v->flags.overscan_appropriate_flag = nvg_u(b, "overscan_appropriate_flag", 1);
    v->flags.video_signal_type_present_flag = nvg_u(b, "video_signal_type_present_flag", 1);
    if (v->flags.video_signal_type_present_flag) {
        v->video_format = (uint8_t)nvg_u(b, "video_format", 3);
        v->flags.video_full_range_flag = nvg_u(b, "video_full_range_flag", 1);
        v->flags.color_description_present_flag = nvg_u(b, "colour_description_present_flag", 1);
        if (v->flags.color_description_present_flag) {
            v->colour_primaries = (uint8_t)nvg_u(b, "colour_primaries", 8);
            v->transfer_characteristics = (uint8_t)nvg_u(b, "transfer_characteristics", 8);
            v->matrix_coefficients = (uint8_t)nvg_u(b, "matrix_coefficients", 8);
        }
    }
    v->flags.chroma_loc_info_present_flag = nvg_u(b, "chroma_loc_info_present_flag", 1);
    if (v->flags.chroma_loc_info_present_flag) {
        v->chroma_sample_loc_type_top_field = (uint8_t)nvg_ue(b, "chroma_sample_loc_type_top_field");
        v->chroma_sample_loc_type_bottom_field = (uint8_t)nvg_ue(b, "chroma_sample_loc_type_bottom_field");
    }
    v->flags.timing_info_present_flag = nvg_u(b, "timing_info_present_flag", 1);
    if (v->flags.timing_info_present_flag) {
        v->num_units_in_tick = nvg_u(b, "num_units_in_tick", 32);
        v->time_scale = nvg_u(b, "time_scale", 32);
        v->flags.fixed_frame_rate_flag = nvg_u(b, "fixed_frame_rate_flag", 1);
    }
    int have_hrd = 0;
    v->flags.nal_hrd_parameters_present_flag = nvg_u(b, "nal_hrd_parameters_present_flag", 1);
    if (v->flags.nal_hrd_parameters_present_flag) { hrd(b, &s->hrd); have_hrd = 1; }
    v->flags.vcl_hrd_parameters_present_flag = nvg_u(b, "vcl_hrd_parameters_present_flag", 1);
    if (v->flags.vcl_hrd_parameters_present_flag) {
        StdVideoH264HrdParameters tmp; hrd(b, have_hrd ? &tmp : &s->hrd); have_hrd = 1;
    }
    if (have_hrd) { nvg_u(b, "low_delay_hrd_flag", 1); v->pHrdParameters = &s->hrd; }
    nvg_u(b, "pic_struct_present_flag", 1);
    v->flags.bitstream_restriction_flag = nvg_u(b, "bitstream_restriction_flag", 1);
    if (v->flags.bitstream_restriction_flag) {
        nvg_u(b, "motion_vectors_over_pic_boundaries_flag", 1);
        nvg_ue(b, "max_bytes_per_pic_denom");
        nvg_ue(b, "max_bits_per_mb_denom");
        nvg_ue(b, "log2_max_mv_length_horizontal");
        nvg_ue(b, "log2_max_mv_length_vertical");
        v->max_num_reorder_frames = (uint8_t)nvg_ue(b, "max_num_reorder_frames");
        v->max_dec_frame_buffering = (uint8_t)nvg_ue(b, "max_dec_frame_buffering");
    }
}

static int level_max_dpb_mbs(int level_idc, int cs3)
{
    switch (level_idc) {
    case 9: return 396;
    case 10: return 396;
    case 11: return cs3 ? 396 : 900;
    case 12: case 13: case 20: return 2376;
    case 21: return 4752;
    case 22: case 30: return 8100;
    case 31: return 18000;
    case 32: return 20480;
    case 40: case 41: return 32768;
    case 42: return 34816;
    case 50: return 110400;
    case 51: case 52: return 184320;
    case 60: case 61: case 62: return 696320;
    default: return 696320;
    }
}

void nvg_h264_sps_fix(nvg_h264_sps *o)
{
    StdVideoH264SequenceParameterSet *s = &o->std;
    s->pScalingLists = s->flags.seq_scaling_matrix_present_flag ? &o->sl : NULL;
    s->pOffsetForRefFrame = s->pic_order_cnt_type == 1 ? o->offset_for_ref_frame : NULL;
    s->pSequenceParameterSetVui = s->flags.vui_parameters_present_flag ? &o->vui : NULL;
    o->vui.pHrdParameters = (o->vui.flags.nal_hrd_parameters_present_flag || o->vui.flags.vcl_hrd_parameters_present_flag) ? &o->hrd : NULL;
}

void nvg_h264_pps_fix(nvg_h264_pps *o)
{
    o->std.pScalingLists = o->std.flags.pic_scaling_matrix_present_flag ? &o->sl : NULL;
}

int nvg_h264_parse_sps(const uint8_t *nal, size_t n, nvg_h264_sps *o, nvg_trace_fn tr, void *tctx)
{
    uint8_t sc[4096]; nvg_br b; size_t rn;
    memset(o, 0, sizeof *o);
    if (begin(nal, n, sizeof sc, sc, &b, tr, tctx, &rn)) return -1;
    int ref, type;
    if (nal_header(&b, &ref, &type) || type != 7) return -1;
    StdVideoH264SequenceParameterSet *s = &o->std;
    s->profile_idc = (StdVideoH264ProfileIdc)nvg_u(&b, "profile_idc", 8);
    s->flags.constraint_set0_flag = nvg_u(&b, "constraint_set0_flag", 1);
    s->flags.constraint_set1_flag = nvg_u(&b, "constraint_set1_flag", 1);
    s->flags.constraint_set2_flag = nvg_u(&b, "constraint_set2_flag", 1);
    s->flags.constraint_set3_flag = nvg_u(&b, "constraint_set3_flag", 1);
    s->flags.constraint_set4_flag = nvg_u(&b, "constraint_set4_flag", 1);
    s->flags.constraint_set5_flag = nvg_u(&b, "constraint_set5_flag", 1);
    nvg_u(&b, "reserved_zero_2bits", 2);
    s->level_idc = (StdVideoH264LevelIdc)nvg_u(&b, "level_idc", 8);
    s->seq_parameter_set_id = (uint8_t)nvg_ue(&b, "seq_parameter_set_id");
    if (s->seq_parameter_set_id >= NVG_H264_MAX_SPS) return -1;
    s->chroma_format_idc = STD_VIDEO_H264_CHROMA_FORMAT_IDC_420;
    int p = (int)s->profile_idc;
    if (p == 100 || p == 110 || p == 122 || p == 244 || p == 44 || p == 83 || p == 86 || p == 118 || p == 128 || p == 138 || p == 139 || p == 134 || p == 135) {
        s->chroma_format_idc = (StdVideoH264ChromaFormatIdc)nvg_ue(&b, "chroma_format_idc");
        if (s->chroma_format_idc == 3) s->flags.separate_colour_plane_flag = nvg_u(&b, "separate_colour_plane_flag", 1);
        s->bit_depth_luma_minus8 = (uint8_t)nvg_ue(&b, "bit_depth_luma_minus8");
        s->bit_depth_chroma_minus8 = (uint8_t)nvg_ue(&b, "bit_depth_chroma_minus8");
        s->flags.qpprime_y_zero_transform_bypass_flag = nvg_u(&b, "qpprime_y_zero_transform_bypass_flag", 1);
        s->flags.seq_scaling_matrix_present_flag = nvg_u(&b, "seq_scaling_matrix_present_flag", 1);
        if (s->flags.seq_scaling_matrix_present_flag) {
            read_scaling(&b, &o->sl, s->chroma_format_idc != 3 ? 8 : 12, NULL, 1);
            s->pScalingLists = &o->sl;
        }
    }
    if (s->chroma_format_idc > 3 || s->bit_depth_luma_minus8 > 6 || s->bit_depth_chroma_minus8 > 6) return -1;
    s->log2_max_frame_num_minus4 = (uint8_t)nvg_ue(&b, "log2_max_frame_num_minus4");
    if (s->log2_max_frame_num_minus4 > 12) return -1;
    s->pic_order_cnt_type = (StdVideoH264PocType)nvg_ue(&b, "pic_order_cnt_type");
    if (s->pic_order_cnt_type == 0) {
        s->log2_max_pic_order_cnt_lsb_minus4 = (uint8_t)nvg_ue(&b, "log2_max_pic_order_cnt_lsb_minus4");
        if (s->log2_max_pic_order_cnt_lsb_minus4 > 12) return -1;
    } else if (s->pic_order_cnt_type == 1) {
        s->flags.delta_pic_order_always_zero_flag = nvg_u(&b, "delta_pic_order_always_zero_flag", 1);
        s->offset_for_non_ref_pic = nvg_se(&b, "offset_for_non_ref_pic");
        s->offset_for_top_to_bottom_field = nvg_se(&b, "offset_for_top_to_bottom_field");
        uint32_t cyc = nvg_ue(&b, "num_ref_frames_in_pic_order_cnt_cycle");
        if (cyc > 255) return -1;
        s->num_ref_frames_in_pic_order_cnt_cycle = (uint8_t)cyc;
        for (uint32_t i = 0; i < cyc && !b.err; i++) o->offset_for_ref_frame[i] = nvg_se(&b, nvg_nm(&b, "offset_for_ref_frame[%u]", i));
        s->pOffsetForRefFrame = o->offset_for_ref_frame;
    } else if (s->pic_order_cnt_type != 2) return -1;
    s->max_num_ref_frames = (uint8_t)nvg_ue(&b, "max_num_ref_frames");
    s->flags.gaps_in_frame_num_value_allowed_flag = nvg_u(&b, "gaps_in_frame_num_allowed_flag", 1);
    s->pic_width_in_mbs_minus1 = nvg_ue(&b, "pic_width_in_mbs_minus1");
    s->pic_height_in_map_units_minus1 = nvg_ue(&b, "pic_height_in_map_units_minus1");
    s->flags.frame_mbs_only_flag = nvg_u(&b, "frame_mbs_only_flag", 1);
    if (!s->flags.frame_mbs_only_flag) s->flags.mb_adaptive_frame_field_flag = nvg_u(&b, "mb_adaptive_frame_field_flag", 1);
    s->flags.direct_8x8_inference_flag = nvg_u(&b, "direct_8x8_inference_flag", 1);
    s->flags.frame_cropping_flag = nvg_u(&b, "frame_cropping_flag", 1);
    if (s->flags.frame_cropping_flag) {
        s->frame_crop_left_offset = nvg_ue(&b, "frame_crop_left_offset");
        s->frame_crop_right_offset = nvg_ue(&b, "frame_crop_right_offset");
        s->frame_crop_top_offset = nvg_ue(&b, "frame_crop_top_offset");
        s->frame_crop_bottom_offset = nvg_ue(&b, "frame_crop_bottom_offset");
    }
    s->flags.vui_parameters_present_flag = nvg_u(&b, "vui_parameters_present_flag", 1);
    if (s->flags.vui_parameters_present_flag) { vui(&b, o); s->pSequenceParameterSetVui = &o->vui; }
    if (b.err) return -1;
    if (s->pic_width_in_mbs_minus1 > 1023 || s->pic_height_in_map_units_minus1 > 1023) return -1;
    o->chroma_array_type = s->flags.separate_colour_plane_flag ? 0 : (int)s->chroma_format_idc;
    uint32_t mbh = (s->pic_height_in_map_units_minus1 + 1) * (s->flags.frame_mbs_only_flag ? 1u : 2u);
    o->width = (s->pic_width_in_mbs_minus1 + 1) * 16u;
    o->height = mbh * 16u;
    uint32_t cux = 1, cuy = 1;
    if (o->chroma_array_type == 1) { cux = 2; cuy = 2; } else if (o->chroma_array_type == 2) cux = 2;
    if (!s->flags.frame_mbs_only_flag) cuy *= 2;
    o->crop_x = s->frame_crop_left_offset * cux;
    o->crop_y = s->frame_crop_top_offset * cuy;
    uint32_t cw = (s->frame_crop_left_offset + s->frame_crop_right_offset) * cux;
    uint32_t ch = (s->frame_crop_top_offset + s->frame_crop_bottom_offset) * cuy;
    if (cw >= o->width || ch >= o->height) return -1;
    o->crop_w = o->width - cw; o->crop_h = o->height - ch;
    int lv = (int)s->level_idc;
    int cs3 = s->flags.constraint_set3_flag && (p == 66 || p == 77 || p == 88);
    int maxdpb = level_max_dpb_mbs(lv == 11 && cs3 ? 9 : lv, 0) / (int)((s->pic_width_in_mbs_minus1 + 1) * mbh);
    if (maxdpb > 16) maxdpb = 16;
    if (maxdpb < 1) maxdpb = 1;
    if (s->max_num_ref_frames > maxdpb) maxdpb = s->max_num_ref_frames;
    if (o->vui.flags.bitstream_restriction_flag) {
        int mdfb = o->vui.max_dec_frame_buffering;
        if (mdfb < 1) mdfb = 1;
        if (mdfb < s->max_num_ref_frames) mdfb = s->max_num_ref_frames;
        if (mdfb <= 16) maxdpb = mdfb;
        o->num_reorder_frames = o->vui.max_num_reorder_frames;
    } else o->num_reorder_frames = maxdpb;
    if (o->num_reorder_frames > maxdpb) o->num_reorder_frames = maxdpb;
    o->max_dpb_frames = maxdpb;
    o->unsupported = s->flags.separate_colour_plane_flag || s->flags.qpprime_y_zero_transform_bypass_flag;
    o->valid = 1;
    nvg_h264_sps_fix(o);
    return 0;
}

int nvg_h264_parse_pps(const uint8_t *nal, size_t n, const nvg_h264_sps sps[NVG_H264_MAX_SPS], nvg_h264_pps *o, nvg_trace_fn tr, void *tctx)
{
    uint8_t sc[1024]; nvg_br b; size_t rn;
    memset(o, 0, sizeof *o);
    if (begin(nal, n, sizeof sc, sc, &b, tr, tctx, &rn)) return -1;
    int ref, type;
    if (nal_header(&b, &ref, &type) || type != 8) return -1;
    StdVideoH264PictureParameterSet *p = &o->std;
    uint32_t id = nvg_ue(&b, "pic_parameter_set_id");
    uint32_t sid = nvg_ue(&b, "seq_parameter_set_id");
    if (id >= NVG_H264_MAX_PPS || sid >= NVG_H264_MAX_SPS || b.err) return -1;
    p->pic_parameter_set_id = (uint8_t)id; p->seq_parameter_set_id = (uint8_t)sid;
    p->flags.entropy_coding_mode_flag = nvg_u(&b, "entropy_coding_mode_flag", 1);
    p->flags.bottom_field_pic_order_in_frame_present_flag = nvg_u(&b, "bottom_field_pic_order_in_frame_present_flag", 1);
    o->num_slice_groups_minus1 = (int)nvg_ue(&b, "num_slice_groups_minus1");
    if (o->num_slice_groups_minus1 > 0) { o->valid = 1; return -2; }   /* FMO: no NVDEC support; the slice-group syntax is not parsed */
    p->num_ref_idx_l0_default_active_minus1 = (uint8_t)nvg_ue(&b, "num_ref_idx_l0_default_active_minus1");
    p->num_ref_idx_l1_default_active_minus1 = (uint8_t)nvg_ue(&b, "num_ref_idx_l1_default_active_minus1");
    p->flags.weighted_pred_flag = nvg_u(&b, "weighted_pred_flag", 1);
    p->weighted_bipred_idc = (StdVideoH264WeightedBipredIdc)nvg_u(&b, "weighted_bipred_idc", 2);
    o->weighted_bipred_idc = (int)p->weighted_bipred_idc;
    p->pic_init_qp_minus26 = (int8_t)nvg_se(&b, "pic_init_qp_minus26");
    p->pic_init_qs_minus26 = (int8_t)nvg_se(&b, "pic_init_qs_minus26");
    p->chroma_qp_index_offset = (int8_t)nvg_se(&b, "chroma_qp_index_offset");
    p->flags.deblocking_filter_control_present_flag = nvg_u(&b, "deblocking_filter_control_present_flag", 1);
    p->flags.constrained_intra_pred_flag = nvg_u(&b, "constrained_intra_pred_flag", 1);
    p->flags.redundant_pic_cnt_present_flag = nvg_u(&b, "redundant_pic_cnt_present_flag", 1);
    p->second_chroma_qp_index_offset = p->chroma_qp_index_offset;
    if (nvg_more_rbsp(&b)) {
        p->flags.transform_8x8_mode_flag = nvg_u(&b, "transform_8x8_mode_flag", 1);
        p->flags.pic_scaling_matrix_present_flag = nvg_u(&b, "pic_scaling_matrix_present_flag", 1);
        if (p->flags.pic_scaling_matrix_present_flag) {
            const nvg_h264_sps *s = &sps[sid];
            int cf = s->valid ? (int)s->std.chroma_format_idc : 1;
            int nl = 6 + ((cf != 3) ? 2 : 6) * (int)p->flags.transform_8x8_mode_flag;
            read_scaling(&b, &o->sl, nl, (s->valid && s->std.pScalingLists) ? s->std.pScalingLists : NULL, 0);
            p->pScalingLists = &o->sl;
        }
        p->second_chroma_qp_index_offset = (int8_t)nvg_se(&b, "second_chroma_qp_index_offset");
    }
    if (b.err) return -1;
    o->valid = 1;
    nvg_h264_pps_fix(o);
    return 0;
}

static int ref_list_mod(nvg_br *b, int lx, nvg_h264_slice *o)   /* o: where list 0 is recorded */
{
    if (o) o->l0_mod_pos = b->pos;
    int flag = (int)nvg_u(b, nvg_nm(b, "ref_pic_list_modification_flag_l%d", lx), 1);
    if (o) o->l0_mod_end = b->pos;
    if (!flag) return 0;
    for (int guard = 0; guard < 66 && !b->err; guard++) {
        uint32_t idc = nvg_ue(b, "modification_of_pic_nums_idc");
        if (idc == 3) { if (o) o->l0_mod_end = b->pos; return 0; }
        if (idc > 5) { b->err = 1; return -1; }
        uint32_t v = nvg_ue(b, idc < 2 ? "abs_diff_pic_num_minus1" : idc == 2 ? "long_term_pic_num" : "abs_diff_view_idx_minus1");
        if (o) { o->l0_mod[o->num_l0_mod].idc = (uint8_t)idc; o->l0_mod[o->num_l0_mod++].v = v; }
    }
    b->err = 1;
    return -1;
}

static void pred_weights(nvg_br *b, int chroma_array_type, int n0, int n1, int is_b)
{
    nvg_ue(b, "luma_log2_weight_denom");
    if (chroma_array_type) nvg_ue(b, "chroma_log2_weight_denom");
    for (int lx = 0; lx <= (is_b ? 1 : 0); lx++) {
        int cnt = lx ? n1 : n0;
        for (int i = 0; i < cnt && !b->err; i++) {
            if (nvg_u(b, nvg_nm(b, "luma_weight_l%d_flag[%d]", lx, i), 1)) {
                nvg_se(b, nvg_nm(b, "luma_weight_l%d[%d]", lx, i));
                nvg_se(b, nvg_nm(b, "luma_offset_l%d[%d]", lx, i));
            }
            if (chroma_array_type && nvg_u(b, nvg_nm(b, "chroma_weight_l%d_flag[%d]", lx, i), 1)) {
                for (int j = 0; j < 2; j++) {
                    nvg_se(b, nvg_nm(b, "chroma_weight_l%d[%d][%d]", lx, i, j));
                    nvg_se(b, nvg_nm(b, "chroma_offset_l%d[%d][%d]", lx, i, j));
                }
            }
        }
    }
}

int nvg_h264_parse_slice(const uint8_t *nal, size_t n, const nvg_h264_sps sps[NVG_H264_MAX_SPS], const nvg_h264_pps pps[NVG_H264_MAX_PPS],
                         nvg_h264_slice *o, nvg_trace_fn tr, void *tctx)
{
    uint8_t sc[2048]; nvg_br b; size_t rn;
    memset(o, 0, sizeof *o);
    if (begin(nal, n, sizeof sc, sc, &b, tr, tctx, &rn)) return -1;
    if (nal_header(&b, &o->nal_ref_idc, &o->nal_unit_type)) return -1;
    if (o->nal_unit_type != 1 && o->nal_unit_type != 5) return -1;
    o->idr = o->nal_unit_type == 5;
    o->first_mb = nvg_ue(&b, "first_mb_in_slice");
    uint32_t st = nvg_ue(&b, "slice_type");
    if (st > 9) return -1;
    o->slice_type = st % 5;
    o->pps_id = nvg_ue(&b, "pic_parameter_set_id");
    if (o->pps_id >= NVG_H264_MAX_PPS || !pps[o->pps_id].valid) return -1;
    const nvg_h264_pps *pp = &pps[o->pps_id];
    if (pp->std.seq_parameter_set_id >= NVG_H264_MAX_SPS || !sps[pp->std.seq_parameter_set_id].valid) return -1;
    const nvg_h264_sps *s = &sps[pp->std.seq_parameter_set_id];
    if (s->std.flags.separate_colour_plane_flag) nvg_u(&b, "colour_plane_id", 2);
    o->frame_num = nvg_u(&b, "frame_num", s->std.log2_max_frame_num_minus4 + 4);
    if (!s->std.flags.frame_mbs_only_flag) {
        o->field_pic = (int)nvg_u(&b, "field_pic_flag", 1);
        if (o->field_pic) o->bottom_field = (int)nvg_u(&b, "bottom_field_flag", 1);
    }
    if (o->idr) o->idr_pic_id = nvg_ue(&b, "idr_pic_id");
    if (s->std.pic_order_cnt_type == 0) {
        o->poc_lsb = nvg_u(&b, "pic_order_cnt_lsb", s->std.log2_max_pic_order_cnt_lsb_minus4 + 4);
        if (pp->std.flags.bottom_field_pic_order_in_frame_present_flag && !o->field_pic) o->delta_poc_bottom = nvg_se(&b, "delta_pic_order_cnt_bottom");
    }
    if (s->std.pic_order_cnt_type == 1 && !s->std.flags.delta_pic_order_always_zero_flag) {
        o->delta_poc[0] = nvg_se(&b, "delta_pic_order_cnt[0]");
        if (pp->std.flags.bottom_field_pic_order_in_frame_present_flag && !o->field_pic) o->delta_poc[1] = nvg_se(&b, "delta_pic_order_cnt[1]");
    }
    if (pp->std.flags.redundant_pic_cnt_present_flag) o->redundant_pic_cnt = nvg_ue(&b, "redundant_pic_cnt");
    int is_b = o->slice_type == 1, is_p = o->slice_type == 0 || o->slice_type == 3;
    if (is_b) nvg_u(&b, "direct_spatial_mv_pred_flag", 1);
    o->num_ref_idx_active[0] = pp->std.num_ref_idx_l0_default_active_minus1 + 1;
    o->num_ref_idx_active[1] = pp->std.num_ref_idx_l1_default_active_minus1 + 1;
    if (is_p || is_b) {
        if (nvg_u(&b, "num_ref_idx_active_override_flag", 1)) {
            o->num_ref_idx_active[0] = (int)nvg_ue(&b, "num_ref_idx_l0_active_minus1") + 1;
            if (is_b) o->num_ref_idx_active[1] = (int)nvg_ue(&b, "num_ref_idx_l1_active_minus1") + 1;
        }
    }
    if (!is_b) o->num_ref_idx_active[1] = 0;
    if (!(is_p || is_b)) o->num_ref_idx_active[0] = 0;
    if (o->num_ref_idx_active[0] > 32 || o->num_ref_idx_active[1] > 32) return -1;
    if (o->slice_type != 2 && o->slice_type != 4) {
        ref_list_mod(&b, 0, o);
        if (is_b) ref_list_mod(&b, 1, NULL);
    }
    if ((pp->std.flags.weighted_pred_flag && is_p) || (pp->weighted_bipred_idc == 1 && is_b))
        pred_weights(&b, s->chroma_array_type, o->num_ref_idx_active[0], o->num_ref_idx_active[1], is_b);
    if (o->nal_ref_idc) {
        if (o->idr) {
            o->no_output_of_prior_pics = (int)nvg_u(&b, "no_output_of_prior_pics_flag", 1);
            o->long_term_reference = (int)nvg_u(&b, "long_term_reference_flag", 1);
        } else {
            o->adaptive_marking = (int)nvg_u(&b, "adaptive_ref_pic_marking_mode_flag", 1);
            if (o->adaptive_marking) {
                for (;;) {
                    uint32_t op = nvg_ue(&b, "memory_management_control_operation");
                    if (b.err || op > 6) return -1;
                    if (op == 0) break;
                    if (o->num_mmco >= NVG_H264_MAX_MMCO) return -1;
                    nvg_h264_mmco *m = &o->mmco[o->num_mmco++];
                    m->op = (uint8_t)op;
                    if (op == 1 || op == 3) m->a = nvg_ue(&b, "difference_of_pic_nums_minus1");
                    if (op == 2) m->a = nvg_ue(&b, "long_term_pic_num");
                    if (op == 3 || op == 6) m->b = nvg_ue(&b, "long_term_frame_idx");
                    if (op == 4) m->a = nvg_ue(&b, "max_long_term_frame_idx_plus1");
                }
            }
        }
    }
    if (pp->std.flags.entropy_coding_mode_flag && o->slice_type != 2 && o->slice_type != 4) o->cabac_init_idc = nvg_ue(&b, "cabac_init_idc");
    o->slice_qp_delta = nvg_se(&b, "slice_qp_delta");
    if (o->slice_type == 3 || o->slice_type == 4) {
        if (o->slice_type == 3) nvg_u(&b, "sp_for_switch_flag", 1);
        nvg_se(&b, "slice_qs_delta");
    }
    if (pp->std.flags.deblocking_filter_control_present_flag) {
        o->disable_deblocking_filter_idc = (int)nvg_ue(&b, "disable_deblocking_filter_idc");
        if (o->disable_deblocking_filter_idc != 1) {
            nvg_se(&b, "slice_alpha_c0_offset_div2");
            nvg_se(&b, "slice_beta_offset_div2");
        }
    }
    o->header_end = b.pos;
    return b.err ? -1 : 0;
}
