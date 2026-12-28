/* NVGVideo: HEVC (H.265) VPS/SPS/PPS and slice segment headers, parsed straight into the Khronos Std structures that
 * VK_KHR_video_decode_h265 consumes, plus the derived data the DPB needs (short-term RPS lists, long-term entries).
 * Multilayer, 3D and screen-content extensions are refused with a reason (unsupported). GPL-3.0-only. */
#ifndef NVG_HEVC_H
#define NVG_HEVC_H
#include <vk_video/vulkan_video_codec_h265std.h>
#include <vk_video/vulkan_video_codec_h265std_decode.h>
#include "nvg_bits.h"

#define NVG_HEVC_MAX_VPS 16
#define NVG_HEVC_MAX_SPS 16
#define NVG_HEVC_MAX_PPS 64
#define NVG_HEVC_MAX_RPS 65

typedef struct nvg_hevc_rps {
    int num_neg, num_pos;
    int32_t delta_poc_s0[16], delta_poc_s1[16];
    uint8_t used_s0[16], used_s1[16];
} nvg_hevc_rps;

typedef struct nvg_hevc_vps {
    int valid;
    StdVideoH265VideoParameterSet std;
    StdVideoH265DecPicBufMgr dpb;
    StdVideoH265ProfileTierLevel ptl;
} nvg_hevc_vps;

typedef struct nvg_hevc_sps {
    int valid;
    StdVideoH265SequenceParameterSet std;
    StdVideoH265ProfileTierLevel ptl;
    StdVideoH265DecPicBufMgr dpb;
    StdVideoH265ScalingLists sl;
    StdVideoH265ShortTermRefPicSet st_rps[NVG_HEVC_MAX_RPS];
    nvg_hevc_rps rps[NVG_HEVC_MAX_RPS];
    StdVideoH265LongTermRefPicsSps lt;
    StdVideoH265SequenceParameterSetVui vui;
    StdVideoH265HrdParameters hrd;
    StdVideoH265SubLayerHrdParameters hrd_nal[8], hrd_vcl[8];
    int chroma_array_type;
    uint32_t ctb_log2, width, height, crop_x, crop_y, crop_w, crop_h;
    int log2_max_poc_lsb;
    int unsupported;                  /* 1 multilayer/3D, 2 screen content */
} nvg_hevc_sps;

typedef struct nvg_hevc_pps {
    int valid;
    StdVideoH265PictureParameterSet std;
    StdVideoH265ScalingLists sl;
    int unsupported;
} nvg_hevc_pps;

typedef struct nvg_hevc_ps {
    nvg_hevc_vps vps[NVG_HEVC_MAX_VPS];
    nvg_hevc_sps sps[NVG_HEVC_MAX_SPS];
    nvg_hevc_pps pps[NVG_HEVC_MAX_PPS];
    int last_type, last_id;            /* the parameter set the last successful parse stored (32/33/34 and its id) */
} nvg_hevc_ps;

typedef struct nvg_hevc_slice {
    int nal_unit_type, temporal_id, layer_id;
    int irap, idr;
    int first_slice_segment_in_pic, no_output_of_prior_pics, dependent_slice_segment;
    uint32_t pps_id, segment_address, slice_type /* 0 B 1 P 2 I */;
    int pic_output_flag;
    uint32_t poc_lsb;
    int short_term_ref_pic_set_sps_flag;
    uint32_t short_term_ref_pic_set_idx;
    nvg_hevc_rps rps;                  /* the RPS in force (from the SPS or this header) */
    int rps_bits;                      /* bits of st_ref_pic_set() in this header (NumBitsForSTRefPicSetInSlice) */
    int num_delta_pocs_of_ref_rps_idx; /* NumDeltaPocs[RefRpsIdx] when the header's RPS is inter predicted, else 0 */
    int num_lt;                        /* long-term entries */
    int32_t lt_poc[33]; uint8_t lt_used[33], lt_msb_present[33]; uint32_t lt_msb_cycle[33];
    int temporal_mvp;
    int num_pic_total_curr;
    int num_ref_idx_active[2];
    int slice_qp_delta;
    uint32_t num_entry_points;
} nvg_hevc_slice;

/* VPS (32), SPS (33), PPS (34). Returns 0, -1 malformed, -2 valid syntax but not supported (the entry is stored with unsupported set). */
int nvg_hevc_parse_param_nal(nvg_hevc_ps *ps, const uint8_t *nal, size_t n, nvg_trace_fn tr, void *tctx);
int nvg_hevc_parse_slice(const nvg_hevc_ps *ps, const uint8_t *nal, size_t n, nvg_hevc_slice *out, nvg_trace_fn tr, void *tctx);

#endif
