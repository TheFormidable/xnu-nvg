/* NVGVideo: VP9 uncompressed header parser (VP9 bitstream specification, section 6.2) straight into the Khronos StdVideoDecodeVP9 structures,
 * the superframe index and the state that persists between frames (reference sizes, loop filter deltas, segmentation). Pure C11. GPL-3.0-only. */
#ifndef NVG_VP9_H
#define NVG_VP9_H
#include <stddef.h>
#include <stdint.h>
#include <vk_video/vulkan_video_codec_vp9std.h>
#include <vk_video/vulkan_video_codec_vp9std_decode.h>
#include "nvg_bits.h"

typedef struct nvg_vp9_state {
    int have_key;
    int profile, bit_depth, subx, suby, color_space, color_range;
    uint32_t ref_w[8], ref_h[8]; int ref_sx[8], ref_sy[8], ref_bd[8], ref_valid[8];
    int8_t lf_ref_deltas[4], lf_mode_deltas[2];
    uint8_t seg_tree[7], seg_pred[3], seg_abs;
    uint8_t seg_enabled_bits[8]; int16_t seg_data[8][4];      /* FeatureEnabled as a bit mask per segment */
    uint32_t last_w, last_h; int last_show, last_intra_only, have_last;
} nvg_vp9_state;

typedef struct nvg_vp9_hdr {
    int show_existing, frame_to_show;
    int show_frame, key, intra_only, error_res, lossless;
    int refresh_flags, ref_idx[3];
    uint32_t width, height, render_w, render_h;
    int bit_depth, subx, suby;
    uint32_t uncompressed_size, compressed_size, tiles_offset;   /* bytes: the tiles start at uncompressed + compressed header */
    StdVideoDecodeVP9PictureInfo pic;
    StdVideoVP9ColorConfig cc;
    StdVideoVP9LoopFilter lf;
    StdVideoVP9Segmentation seg;
} nvg_vp9_hdr;

enum { NVG_VP9_OK = 0, NVG_VP9_BAD = -1, NVG_VP9_UNSUPPORTED = -2, NVG_VP9_NO_REF = -3 };

void nvg_vp9_reset(nvg_vp9_state *s);
/* Parses (and commits to the state) one frame's uncompressed header. */
int nvg_vp9_parse(nvg_vp9_state *s, const uint8_t *d, size_t n, nvg_vp9_hdr *h, nvg_trace_fn tr, void *tctx);
/* Splits a packet into frames per the superframe index (a packet without one is one frame). Returns the frame count (max 8). */
int nvg_vp9_superframe(const uint8_t *d, size_t n, size_t off[8], size_t len[8]);
#endif
