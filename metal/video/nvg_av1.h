/* NVGVideo: AV1 OBU layer, sequence header and frame header parser (AV1 bitstream specification, sections 5.3-5.11 and 7.20/7.21) straight into
 * the Khronos StdVideoAV1 / StdVideoDecodeAV1 structures, with the reference state the headers depend on. A temporal unit goes in; one record per
 * frame comes out (pictures to decode, and show_existing_frame outputs), with the byte range of the frame's OBUs and the offset and size of every
 * tile inside it. Pure C11, no Vulkan calls. GPL-3.0-only. */
#ifndef NVG_AV1_H
#define NVG_AV1_H
#include <stddef.h>
#include <stdint.h>
#include <vk_video/vulkan_video_codec_av1std.h>
#include <vk_video/vulkan_video_codec_av1std_decode.h>
#include "nvg_bits.h"

#define NVG_AV1_MAX_TILES 256
#define NVG_AV1_MAX_PICS 16

typedef struct nvg_av1_seq {
    int valid;
    StdVideoAV1SequenceHeader std; StdVideoAV1ColorConfig cc; StdVideoAV1TimingInfo ti;
    int profile, bit_depth, mono, subx, suby, num_planes, order_hint_bits, still, reduced, level, tier;
    int n_ops, op_idc; uint16_t op_idcs[32]; uint8_t model_present[32];
    int decoder_model_info_present, equal_picture_interval, frame_presentation_time_len, buffer_removal_time_len;
    int frame_id_numbers_present, id_len, use_128, enable_order_hint, enable_ref_frame_mvs, enable_superres, enable_cdef, enable_restoration;
    int enable_warped_motion, film_grain_present, force_sct, force_imv;
    uint32_t max_w, max_h;
    uint8_t raw[256]; size_t raw_len;
} nvg_av1_seq;

typedef struct nvg_av1_ref {
    int valid, showable, frame_type, bit_depth, subx, suby, seg_enabled, disable_end_cdf, fg_valid;
    uint32_t frame_id, up_w, w, h, render_w, render_h, mi_cols, mi_rows;
    uint8_t order_hint, saved_order_hints[8], sign_bias;     /* sign_bias: bit i is RefFrameSignBias[i] of that frame */
    int32_t gm[8][6]; int8_t lf_ref[8], lf_mode[2]; uint8_t seg_en[8]; int16_t seg_data[8][8];
    StdVideoAV1FilmGrain fg;
} nvg_av1_ref;

typedef struct nvg_av1_dec {
    nvg_av1_seq seq;
    nvg_av1_ref ref[8];
    int seen_frame_header, open_pic;       /* a frame header was parsed and its tile groups are still coming */
    int cur_tile, ntiles, tile_cols_log2, tile_rows_log2, tile_size_bytes;
    uint32_t cur_frame_id;
    int temporal_id, spatial_id;
} nvg_av1_dec;

typedef struct nvg_av1_pic {
    int show_existing, frame_to_show;      /* show_existing_frame: no decode, output the picture of that reference name */
    int show_frame, showable_frame, frame_type, key, intra_only, error_res;
    int refresh_flags, ref_idx[7];         /* ref_frame_idx[]: the reference name (0..7) behind LAST..ALTREF */
    uint32_t up_w, w, h, render_w, render_h; /* output size is up_w x h; w is the coded width before super-resolution */
    uint8_t order_hint;
    int apply_grain;
    size_t range_off, range_len;           /* the frame's OBUs inside the sample; the frame header OBU starts at range_off */
    uint32_t ntiles, tile_off[NVG_AV1_MAX_TILES], tile_size[NVG_AV1_MAX_TILES];   /* relative to range_off */
    StdVideoDecodeAV1PictureInfo std;
    StdVideoAV1TileInfo ti; uint16_t mi_col_starts[65], mi_row_starts[65], w_sbs_m1[64], h_sbs_m1[64];
    StdVideoAV1Quantization q; StdVideoAV1Segmentation seg; StdVideoAV1LoopFilter lf; StdVideoAV1CDEF cdef;
    StdVideoAV1LoopRestoration lr; StdVideoAV1GlobalMotion gm; StdVideoAV1FilmGrain fg;
    StdVideoDecodeAV1ReferenceInfo ref_info[8];   /* as the reference names looked when this frame was parsed, indexed by reference name 0..7 */
    int ref_valid[8];
    StdVideoDecodeAV1ReferenceInfo setup_info;    /* this frame as a reference */
    int complete;
} nvg_av1_pic;

typedef struct nvg_av1_tu {
    int seq_new;                           /* a sequence header that differs from the previous one arrived */
    int npics; nvg_av1_pic pic[NVG_AV1_MAX_PICS];
} nvg_av1_tu;

enum { NVG_AV1_OK = 0, NVG_AV1_BAD = -1, NVG_AV1_UNSUPPORTED = -2, NVG_AV1_NO_REF = -3 };

void nvg_av1_init(nvg_av1_dec *d);
/* Repoints the Std structures' inner pointers after a copy. */
void nvg_av1_seq_fix(nvg_av1_seq *s);
void nvg_av1_pic_fix(nvg_av1_pic *p);
/* Parses one temporal unit (a container sample: OBUs with size fields). */
int nvg_av1_parse_tu(nvg_av1_dec *d, const uint8_t *data, size_t n, nvg_av1_tu *tu, nvg_trace_fn tr, void *tctx);
/* Builds a sequence header from av1C configOBUs (ISO BMFF) or a raw OBU stream. Returns 0 when one was found. */
int nvg_av1_parse_seq_obus(nvg_av1_dec *d, const uint8_t *obus, size_t n, nvg_trace_fn tr, void *tctx);
#endif
