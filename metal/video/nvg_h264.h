/* NVGVideo: H.264 parameter sets and slice headers, parsed straight into the Khronos Std structures that
 * VK_KHR_video_decode_h264 consumes (vk_video/vulkan_video_codec_h264std*.h), plus the fields the DPB needs.
 * Field pictures (PAFF) are parsed but the picture layer refuses them with a reason (see nvg_video.h). GPL-3.0-only. */
#ifndef NVG_H264_H
#define NVG_H264_H
#include <vk_video/vulkan_video_codec_h264std.h>
#include <vk_video/vulkan_video_codec_h264std_decode.h>
#include "nvg_bits.h"

#define NVG_H264_MAX_SPS 32
#define NVG_H264_MAX_PPS 256
#define NVG_H264_MAX_MMCO 66

typedef struct nvg_h264_sps {
    int valid;
    StdVideoH264SequenceParameterSet std;
    StdVideoH264ScalingLists sl;
    StdVideoH264SequenceParameterSetVui vui;
    StdVideoH264HrdParameters hrd;
    int32_t offset_for_ref_frame[255];
    int chroma_array_type;
    uint32_t width, height;            /* coded size in luma samples (frame) */
    uint32_t crop_x, crop_y, crop_w, crop_h; /* visible rectangle in luma samples */
    int max_dpb_frames;                /* DPB capacity from the level, or max_dec_frame_buffering when signalled */
    int num_reorder_frames;            /* VUI value, or max_dpb_frames when absent */
    int unsupported;                   /* nonzero: 0 none, 1 lossless/separate planes: not a hardware profile */
} nvg_h264_sps;

typedef struct nvg_h264_pps {
    int valid;
    StdVideoH264PictureParameterSet std;
    StdVideoH264ScalingLists sl;
    int num_slice_groups_minus1;       /* FMO/ASO: the hardware does not decode them */
    int weighted_bipred_idc;
} nvg_h264_pps;

typedef struct nvg_h264_mmco { uint8_t op; uint32_t a, b; } nvg_h264_mmco;

typedef struct nvg_h264_slice {
    int nal_ref_idc, nal_unit_type, idr;
    uint32_t first_mb, slice_type /* 0 P 1 B 2 I 3 SP 4 SI (modulo 5) */, pps_id, frame_num;
    int field_pic, bottom_field;
    uint32_t idr_pic_id, poc_lsb;
    int32_t delta_poc_bottom, delta_poc[2];
    uint32_t redundant_pic_cnt;
    int num_ref_idx_active[2];
    int no_output_of_prior_pics, long_term_reference, adaptive_marking;
    nvg_h264_mmco mmco[NVG_H264_MAX_MMCO]; int num_mmco;
    int disable_deblocking_filter_idc, slice_qp_delta;
    uint32_t cabac_init_idc;
    /* ref_pic_list_modification of list 0: bit positions in the RBSP (flag, first bit after it) and its commands */
    size_t l0_mod_pos, l0_mod_end, header_end;
    struct { uint8_t idc; uint32_t v; } l0_mod[66]; int num_l0_mod;
} nvg_h264_slice;

/* nal: first byte is the NAL header. Returns 0, or a negative code (-1 malformed/truncated, -2 not supported). */
int nvg_h264_parse_sps(const uint8_t *nal, size_t n, nvg_h264_sps *out, nvg_trace_fn tr, void *tctx);
int nvg_h264_parse_pps(const uint8_t *nal, size_t n, const nvg_h264_sps sps[NVG_H264_MAX_SPS], nvg_h264_pps *out, nvg_trace_fn tr, void *tctx);
int nvg_h264_parse_slice(const uint8_t *nal, size_t n, const nvg_h264_sps sps[NVG_H264_MAX_SPS], const nvg_h264_pps pps[NVG_H264_MAX_PPS],
                         nvg_h264_slice *out, nvg_trace_fn tr, void *tctx);

/* Re-points the Std structure's internal pointers at the entry's own storage: call after copying an entry. */
void nvg_h264_sps_fix(nvg_h264_sps *s);
void nvg_h264_pps_fix(nvg_h264_pps *p);

#endif
