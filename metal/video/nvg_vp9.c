/* NVGVideo: VP9 uncompressed header parser. See nvg_vp9.h. GPL-3.0-only. Written from the VP9 bitstream specification. */
#include <string.h>
#include "nvg_vp9.h"

static int32_t su(nvg_br *b, const char *nm, int n)
{
    uint32_t v = nvg_bits_raw(b, n); uint32_t sg = nvg_bits_raw(b, 1);
    int32_t r = sg ? -(int32_t)v : (int32_t)v;
    if (b->trace && !b->err) b->trace(b->tctx, nm, r, n + 1);
    return r;
}

void nvg_vp9_reset(nvg_vp9_state *s) { memset(s, 0, sizeof *s); }

static void setup_past_independence(nvg_vp9_state *s)
{
    memset(s->seg_enabled_bits, 0, sizeof s->seg_enabled_bits); memset(s->seg_data, 0, sizeof s->seg_data); s->seg_abs = 0;
    s->lf_ref_deltas[0] = 1; s->lf_ref_deltas[1] = 0; s->lf_ref_deltas[2] = -1; s->lf_ref_deltas[3] = -1;
    s->lf_mode_deltas[0] = s->lf_mode_deltas[1] = 0;
}

static int color_config(nvg_br *b, nvg_vp9_state *s)
{
    s->bit_depth = 8;
    if (s->profile >= 2) s->bit_depth = nvg_u(b, "ten_or_twelve_bit", 1) ? 12 : 10;
    s->color_space = (int)nvg_u(b, "color_space", 3);
    if (s->color_space != 7) {
        s->color_range = (int)nvg_u(b, "color_range", 1);
        if (s->profile == 1 || s->profile == 3) { s->subx = (int)nvg_u(b, "subsampling_x", 1); s->suby = (int)nvg_u(b, "subsampling_y", 1); nvg_u(b, "reserved_zero", 1); }
        else s->subx = s->suby = 1;
    } else {
        s->color_range = 1;
        if (s->profile == 1 || s->profile == 3) { s->subx = s->suby = 0; nvg_u(b, "reserved_zero", 1); }
        else return NVG_VP9_BAD;                   /* RGB is not allowed in profiles 0 and 2 */
    }
    return 0;
}

static void frame_size(nvg_br *b, nvg_vp9_hdr *h)
{
    h->width = nvg_u(b, "frame_width_minus_1", 16) + 1; h->height = nvg_u(b, "frame_height_minus_1", 16) + 1;
}
static void render_size(nvg_br *b, nvg_vp9_hdr *h)
{
    if (nvg_u(b, "render_and_frame_size_different", 1)) { h->render_w = nvg_u(b, "render_width_minus_1", 16) + 1; h->render_h = nvg_u(b, "render_height_minus_1", 16) + 1; }
    else { h->render_w = h->width; h->render_h = h->height; }
}

int nvg_vp9_parse(nvg_vp9_state *s, const uint8_t *d, size_t n, nvg_vp9_hdr *h, nvg_trace_fn tr, void *tctx)
{
    nvg_br bs, *b = &bs;
    nvg_br_init(b, d, n); b->trace = tr; b->tctx = tctx;
    memset(h, 0, sizeof *h);
    if (nvg_u(b, "frame_marker", 2) != 2) return NVG_VP9_BAD;
    int lo = (int)nvg_u(b, "profile_low_bit", 1), hi = (int)nvg_u(b, "profile_high_bit", 1);
    int profile = (hi << 1) + lo;
    if (profile == 3 && nvg_u(b, "reserved_zero", 1)) return NVG_VP9_UNSUPPORTED;
    if (nvg_u(b, "show_existing_frame", 1)) {
        h->show_existing = 1; h->frame_to_show = (int)nvg_u(b, "frame_to_show_map_idx", 3);
        if (b->err) return NVG_VP9_BAD;
        if (!s->ref_valid[h->frame_to_show]) return NVG_VP9_NO_REF;
        h->show_frame = 1;
        s->last_show = 1;                           /* the next frame sees a shown predecessor; sizes and intra_only stay as they were */
        h->width = s->ref_w[h->frame_to_show]; h->height = s->ref_h[h->frame_to_show];
        h->bit_depth = s->ref_bd[h->frame_to_show]; h->subx = s->ref_sx[h->frame_to_show]; h->suby = s->ref_sy[h->frame_to_show];
        return 0;
    }
    int frame_type = (int)nvg_u(b, "frame_type", 1);
    h->show_frame = (int)nvg_u(b, "show_frame", 1);
    h->error_res = (int)nvg_u(b, "error_resilient_mode", 1);
    h->key = frame_type == 0;
    int reset_ctx = 0, sign_bias[4] = { 0, 0, 0, 0 }, hp_mv = 0, interp = 0;
    s->profile = profile;
    if (h->key) {
        if (nvg_u(b, "frame_sync_byte_0", 8) != 0x49 || nvg_u(b, "frame_sync_byte_1", 8) != 0x83 || nvg_u(b, "frame_sync_byte_2", 8) != 0x42) return NVG_VP9_BAD;
        if (color_config(b, s)) return NVG_VP9_BAD;
        frame_size(b, h); render_size(b, h);
        h->refresh_flags = 0xff;
        s->have_key = 1;
    } else {
        h->intra_only = h->show_frame ? 0 : (int)nvg_u(b, "intra_only", 1);
        reset_ctx = h->error_res ? 0 : (int)nvg_u(b, "reset_frame_context", 2);
        if (h->intra_only) {
            if (nvg_u(b, "frame_sync_byte_0", 8) != 0x49 || nvg_u(b, "frame_sync_byte_1", 8) != 0x83 || nvg_u(b, "frame_sync_byte_2", 8) != 0x42) return NVG_VP9_BAD;
            if (profile > 0) { if (color_config(b, s)) return NVG_VP9_BAD; }
            else { s->color_space = 1; s->subx = s->suby = 1; s->bit_depth = 8; s->color_range = 0; }
            h->refresh_flags = (int)nvg_u(b, "refresh_frame_flags", 8);
            frame_size(b, h); render_size(b, h);
            s->have_key = 1;
        } else {
            if (!s->have_key) return NVG_VP9_NO_REF;
            h->refresh_flags = (int)nvg_u(b, "refresh_frame_flags", 8);
            for (int i = 0; i < 3; i++) {
                h->ref_idx[i] = (int)nvg_u(b, nvg_nm(b, "ref_frame_idx[%d]", i), 3);
                sign_bias[1 + i] = (int)nvg_u(b, nvg_nm(b, "ref_frame_sign_bias[%d]", 1 + i), 1);
            }
            int found = 0;
            for (int i = 0; i < 3 && !found; i++) {
                found = (int)nvg_u(b, nvg_nm(b, "found_ref[%d]", i), 1);
                if (found) {
                    int r = h->ref_idx[i];
                    if (!s->ref_valid[r]) return NVG_VP9_NO_REF;
                    h->width = s->ref_w[r]; h->height = s->ref_h[r];
                }
            }
            if (!found) frame_size(b, h);
            render_size(b, h);
            hp_mv = (int)nvg_u(b, "allow_high_precision_mv", 1);
            if (nvg_u(b, "is_filter_switchable", 1)) interp = STD_VIDEO_VP9_INTERPOLATION_FILTER_SWITCHABLE;
            else {
                static const int lit[4] = { STD_VIDEO_VP9_INTERPOLATION_FILTER_EIGHTTAP_SMOOTH, STD_VIDEO_VP9_INTERPOLATION_FILTER_EIGHTTAP,
                                            STD_VIDEO_VP9_INTERPOLATION_FILTER_EIGHTTAP_SHARP, STD_VIDEO_VP9_INTERPOLATION_FILTER_BILINEAR };
                interp = lit[nvg_u(b, "raw_interpolation_filter_type", 2)];
            }
        }
    }
    if (b->err) return NVG_VP9_BAD;
    if (s->bit_depth > 10 || s->subx != 1 || s->suby != 1) { /* the Vulkan profiles probed here are 4:2:0 at 8 and 10 bits */ }
    int refresh_ctx = 0, parallel = 1;
    if (!h->error_res) { refresh_ctx = (int)nvg_u(b, "refresh_frame_context", 1); parallel = (int)nvg_u(b, "frame_parallel_decoding_mode", 1); }
    int ctx_idx = (int)nvg_u(b, "frame_context_idx", 2);
    int intra = h->key || h->intra_only;
    if (intra || h->error_res) setup_past_independence(s);
    /* loop filter */
    StdVideoVP9LoopFilter *lf = &h->lf;
    lf->loop_filter_level = (uint8_t)nvg_u(b, "loop_filter_level", 6);
    lf->loop_filter_sharpness = (uint8_t)nvg_u(b, "loop_filter_sharpness", 3);
    lf->flags.loop_filter_delta_enabled = nvg_u(b, "loop_filter_delta_enabled", 1);
    if (lf->flags.loop_filter_delta_enabled) {
        lf->flags.loop_filter_delta_update = nvg_u(b, "loop_filter_delta_update", 1);
        if (lf->flags.loop_filter_delta_update) {
            for (int i = 0; i < 4; i++) if (nvg_u(b, nvg_nm(b, "update_ref_delta[%d]", i), 1)) { lf->update_ref_delta |= (uint8_t)(1u << i); s->lf_ref_deltas[i] = (int8_t)su(b, nvg_nm(b, "loop_filter_ref_deltas[%d]", i), 6); }
            for (int i = 0; i < 2; i++) if (nvg_u(b, nvg_nm(b, "update_mode_delta[%d]", i), 1)) { lf->update_mode_delta |= (uint8_t)(1u << i); s->lf_mode_deltas[i] = (int8_t)su(b, nvg_nm(b, "loop_filter_mode_deltas[%d]", i), 6); }
        }
    }
    memcpy(lf->loop_filter_ref_deltas, s->lf_ref_deltas, 4); memcpy(lf->loop_filter_mode_deltas, s->lf_mode_deltas, 2);
    /* quantization */
    int base_q = (int)nvg_u(b, "base_q_idx", 8), dq[3];
    static const char *dqn[3] = { "delta_q_y_dc", "delta_q_uv_dc", "delta_q_uv_ac" };
    for (int i = 0; i < 3; i++) {
        dq[i] = 0;
        if (nvg_u(b, nvg_nm(b, "%s.delta_coded", dqn[i]), 1)) dq[i] = su(b, dqn[i], 4);
    }
    h->lossless = base_q == 0 && !dq[0] && !dq[1] && !dq[2];
    /* segmentation */
    StdVideoVP9Segmentation *sg = &h->seg;
    int seg_enabled = (int)nvg_u(b, "segmentation_enabled", 1);
    if (seg_enabled) {
        sg->flags.segmentation_update_map = nvg_u(b, "segmentation_update_map", 1);
        if (sg->flags.segmentation_update_map) {
            for (int i = 0; i < 7; i++) s->seg_tree[i] = nvg_u(b, nvg_nm(b, "segmentation_tree_probs[%d].prob_coded", i), 1) ? (uint8_t)nvg_u(b, nvg_nm(b, "segmentation_tree_probs[%d].prob", i), 8) : 255;
            sg->flags.segmentation_temporal_update = nvg_u(b, "segmentation_temporal_update", 1);
            for (int i = 0; i < 3; i++)
                s->seg_pred[i] = sg->flags.segmentation_temporal_update ? (nvg_u(b, nvg_nm(b, "segmentation_pred_prob[%d].prob_coded", i), 1) ? (uint8_t)nvg_u(b, nvg_nm(b, "segmentation_pred_prob[%d].prob", i), 8) : 255) : 255;
        }
        sg->flags.segmentation_update_data = nvg_u(b, "segmentation_update_data", 1);
        if (sg->flags.segmentation_update_data) {
            static const int bits[4] = { 8, 6, 2, 0 }, sgnd[4] = { 1, 1, 0, 0 };
            s->seg_abs = (uint8_t)nvg_u(b, "segmentation_abs_or_delta_update", 1);
            memset(s->seg_enabled_bits, 0, sizeof s->seg_enabled_bits); memset(s->seg_data, 0, sizeof s->seg_data);
            for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) {
                int fv = 0;
                if (nvg_u(b, nvg_nm(b, "feature_enabled[%d][%d]", i, j), 1)) {
                    s->seg_enabled_bits[i] |= (uint8_t)(1u << j);
                    fv = bits[j] ? (int)nvg_u(b, nvg_nm(b, "feature_value[%d][%d]", i, j), bits[j]) : 0;
                    if (sgnd[j] && nvg_u(b, nvg_nm(b, "feature_sign[%d][%d]", i, j), 1)) fv = -fv;
                }
                s->seg_data[i][j] = (int16_t)fv;
            }
        }
    }
    sg->flags.segmentation_abs_or_delta_update = s->seg_abs;
    memcpy(sg->segmentation_tree_probs, s->seg_tree, 7); memcpy(sg->segmentation_pred_prob, s->seg_pred, 3);
    memcpy(sg->FeatureEnabled, s->seg_enabled_bits, 8);
    for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) sg->FeatureData[i][j] = s->seg_data[i][j];
    /* tile info */
    uint32_t miw = (h->width + 7) >> 3, sb64 = (miw + 7) >> 3;
    int minlog2 = 0, maxlog2 = 1;
    while ((64u << minlog2) < sb64) minlog2++;
    while ((sb64 >> maxlog2) >= 4) maxlog2++;
    maxlog2--;
    int tcl = minlog2;
    int tbits = 0;
    while (tcl < maxlog2) { tbits++; if (nvg_bits_raw(b, 1)) tcl++; else break; }
    if (b->trace && !b->err && tbits) b->trace(b->tctx, "tile_cols_log2", tcl - minlog2, tbits);
    int trl = (int)nvg_u(b, "tile_rows_log2", 1);
    if (trl) trl += (int)nvg_u(b, "increment_tile_rows_log2", 1);
    uint32_t hsz = nvg_u(b, "header_size_in_bytes", 16);
    if (b->err) return NVG_VP9_BAD;
    if (hsz == 0) return NVG_VP9_BAD;
    while (b->pos & 7) nvg_u(b, "zero_bit", 1);
    h->uncompressed_size = (uint32_t)(b->pos >> 3); h->compressed_size = hsz; h->tiles_offset = h->uncompressed_size + hsz;
    if (h->tiles_offset > n) return NVG_VP9_BAD;
    /* colour config of this frame */
    h->bit_depth = s->bit_depth; h->subx = s->subx; h->suby = s->suby;
    h->cc.flags.color_range = (uint32_t)s->color_range; h->cc.BitDepth = (uint8_t)s->bit_depth; h->cc.subsampling_x = (uint8_t)s->subx; h->cc.subsampling_y = (uint8_t)s->suby;
    h->cc.color_space = (StdVideoVP9ColorSpace)s->color_space;
    /* picture info */
    StdVideoDecodeVP9PictureInfo *p = &h->pic;
    p->flags.error_resilient_mode = (uint32_t)h->error_res; p->flags.intra_only = (uint32_t)h->intra_only; p->flags.allow_high_precision_mv = (uint32_t)hp_mv;
    p->flags.refresh_frame_context = (uint32_t)refresh_ctx; p->flags.frame_parallel_decoding_mode = (uint32_t)parallel;
    p->flags.segmentation_enabled = (uint32_t)seg_enabled; p->flags.show_frame = (uint32_t)h->show_frame;
    p->flags.UsePrevFrameMvs = s->have_last && !h->error_res && s->last_w == h->width && s->last_h == h->height && s->last_show && !s->last_intra_only;
    p->profile = (StdVideoVP9Profile)profile; p->frame_type = h->key ? STD_VIDEO_VP9_FRAME_TYPE_KEY : STD_VIDEO_VP9_FRAME_TYPE_NON_KEY;
    p->frame_context_idx = (uint8_t)ctx_idx; p->reset_frame_context = (uint8_t)reset_ctx; p->refresh_frame_flags = (uint8_t)h->refresh_flags;
    p->ref_frame_sign_bias_mask = (uint8_t)((sign_bias[1] << 1) | (sign_bias[2] << 2) | (sign_bias[3] << 3));
    p->interpolation_filter = (StdVideoVP9InterpolationFilter)interp;
    p->base_q_idx = (uint8_t)base_q; p->delta_q_y_dc = (int8_t)dq[0]; p->delta_q_uv_dc = (int8_t)dq[1]; p->delta_q_uv_ac = (int8_t)dq[2];
    p->tile_cols_log2 = (uint8_t)tcl; p->tile_rows_log2 = (uint8_t)trl;
    p->pColorConfig = &h->cc; p->pLoopFilter = &h->lf; p->pSegmentation = &h->seg;
    /* commit: the reference refresh process and what the next frame needs */
    for (int i = 0; i < 8; i++) if (h->refresh_flags & (1 << i)) {
        s->ref_w[i] = h->width; s->ref_h[i] = h->height; s->ref_sx[i] = s->subx; s->ref_sy[i] = s->suby; s->ref_bd[i] = s->bit_depth; s->ref_valid[i] = 1;
    }
    s->last_w = h->width; s->last_h = h->height; s->last_show = h->show_frame; s->last_intra_only = h->intra_only; s->have_last = 1;
    return 0;
}

int nvg_vp9_superframe(const uint8_t *d, size_t n, size_t off[8], size_t len[8])
{
    if (n == 0) return 0;
    uint8_t last = d[n - 1];
    if ((last & 0xe0) == 0xc0) {
        int frames = (last & 7) + 1, mag = ((last >> 3) & 3) + 1;
        size_t idx = 2 + (size_t)mag * (size_t)frames;
        if (n >= idx && d[n - idx] == last) {
            const uint8_t *x = d + n - idx + 1; size_t o = 0;
            for (int i = 0; i < frames; i++) {
                size_t sz = 0;
                for (int k = 0; k < mag; k++) sz |= (size_t)*x++ << (8 * k);
                if (o + sz > n - idx) return -1;
                off[i] = o; len[i] = sz; o += sz;
            }
            return frames;
        }
    }
    off[0] = 0; len[0] = n;
    return 1;
}
