/* NVGVideo: AV1 sequence/frame header parser. See nvg_av1.h. GPL-3.0-only. Written from the AV1 bitstream specification. */
#include <stdlib.h>
#include <string.h>
#include "nvg_av1.h"

enum { OBU_SEQ = 1, OBU_TD = 2, OBU_FRAME_HDR = 3, OBU_TILE_GROUP = 4, OBU_METADATA = 5, OBU_FRAME = 6, OBU_REDUNDANT_HDR = 7, OBU_TILE_LIST = 8, OBU_PADDING = 15 };
enum { KEY_FRAME = 0, INTER_FRAME = 1, INTRA_ONLY_FRAME = 2, SWITCH_FRAME = 3 };
#define PRIMARY_REF_NONE 7
#define WARPEDMODEL_PREC_BITS 16

static uint32_t su(nvg_br *b, const char *nm, int n)    /* returns the sign-extended value as int32 bits */
{
    uint32_t v = nvg_bits_raw(b, n), m = 1u << (n - 1);
    int32_t r = (int32_t)v;
    if (v & m) r = (int32_t)v - (int32_t)(2u * m);
    if (b->trace && !b->err) b->trace(b->tctx, nm, r, n);
    return (uint32_t)r;
}
static int32_t sgn(nvg_br *b, const char *nm, int n) { return (int32_t)su(b, nm, n); }

static uint32_t ns(nvg_br *b, const char *nm, uint32_t n)
{
    int w = 0; uint32_t x = n;
    while (x) { w++; x >>= 1; }
    uint32_t m = (1u << w) - n, v = nvg_bits_raw(b, w - 1), bits = (uint32_t)(w - 1), r;
    if (v < m) r = v;
    else { uint32_t e = nvg_bits_raw(b, 1); bits++; r = (v << 1) - m + e; }
    if (b->trace && !b->err) b->trace(b->tctx, nm, r, (int)bits);
    return r;
}

static uint32_t uvlc(nvg_br *b, const char *nm)
{
    int lz = 0;
    while (!b->err && !nvg_bits_raw(b, 1)) { if (++lz >= 32) { b->err = 1; return 0; } }
    uint32_t v = lz ? nvg_bits_raw(b, lz) : 0;
    uint32_t r = (uint32_t)(((uint64_t)1 << lz) - 1 + v);
    if (b->trace && !b->err) b->trace(b->tctx, nm, r, 2 * lz + 1);
    return r;
}

void nvg_av1_init(nvg_av1_dec *d) { memset(d, 0, sizeof *d); }

void nvg_av1_seq_fix(nvg_av1_seq *s) { s->std.pColorConfig = &s->cc; s->std.pTimingInfo = s->std.flags.timing_info_present_flag ? &s->ti : NULL; }

void nvg_av1_pic_fix(nvg_av1_pic *p)
{
    p->ti.pMiColStarts = p->mi_col_starts; p->ti.pMiRowStarts = p->mi_row_starts; p->ti.pWidthInSbsMinus1 = p->w_sbs_m1; p->ti.pHeightInSbsMinus1 = p->h_sbs_m1;
    StdVideoDecodeAV1PictureInfo *s = &p->std;
    s->pTileInfo = &p->ti; s->pQuantization = &p->q; s->pSegmentation = &p->seg; s->pLoopFilter = &p->lf; s->pCDEF = &p->cdef;
    s->pLoopRestoration = &p->lr; s->pGlobalMotion = &p->gm; s->pFilmGrain = &p->fg;
}

/* ------------------------------------------------------------------ sequence header */

static int parse_seq(nvg_br *b, nvg_av1_seq *s)
{
    memset(s, 0, sizeof *s);
    StdVideoAV1SequenceHeader *h = &s->std; StdVideoAV1ColorConfig *c = &s->cc;
    s->profile = (int)nvg_u(b, "seq_profile", 3); h->seq_profile = (StdVideoAV1Profile)s->profile;
    s->still = h->flags.still_picture = nvg_u(b, "still_picture", 1);
    s->reduced = h->flags.reduced_still_picture_header = nvg_u(b, "reduced_still_picture_header", 1);
    if (s->profile > 2) return NVG_AV1_UNSUPPORTED;
    if (s->reduced) {
        s->n_ops = 1; s->op_idcs[0] = 0;
        s->level = (int)nvg_u(b, "seq_level_idx[0]", 5); s->tier = 0;
    } else {
        h->flags.timing_info_present_flag = nvg_u(b, "timing_info_present_flag", 1);
        if (h->flags.timing_info_present_flag) {
            s->ti.num_units_in_display_tick = nvg_u(b, "num_units_in_display_tick", 32); s->ti.time_scale = nvg_u(b, "time_scale", 32);
            s->ti.flags.equal_picture_interval = s->equal_picture_interval = nvg_u(b, "equal_picture_interval", 1);
            if (s->equal_picture_interval) s->ti.num_ticks_per_picture_minus_1 = uvlc(b, "num_ticks_per_picture_minus_1");
            s->decoder_model_info_present = (int)nvg_u(b, "decoder_model_info_present_flag", 1);
            if (s->decoder_model_info_present) {
                s->ti.flags.reserved = 0;
                int bdl = (int)nvg_u(b, "buffer_delay_length_minus_1", 5) + 1; nvg_u(b, "num_units_in_decoding_tick", 32);
                s->buffer_removal_time_len = (int)nvg_u(b, "buffer_removal_time_length_minus_1", 5) + 1;
                s->frame_presentation_time_len = (int)nvg_u(b, "frame_presentation_time_length_minus_1", 5) + 1;
                s->model_present[31] = (uint8_t)bdl;           /* parked here until the operating points are read */
            }
        }
        h->flags.initial_display_delay_present_flag = nvg_u(b, "initial_display_delay_present_flag", 1);
        s->n_ops = (int)nvg_u(b, "operating_points_cnt_minus_1", 5) + 1;
        int bdl = s->model_present[31]; s->model_present[31] = 0;
        for (int i = 0; i < s->n_ops; i++) {
            s->op_idcs[i] = (uint16_t)nvg_u(b, nvg_nm(b, "operating_point_idc[%d]", i), 12);
            int lvl = (int)nvg_u(b, nvg_nm(b, "seq_level_idx[%d]", i), 5);
            if (i == 0) s->level = lvl;
            int tier = lvl > 7 ? (int)nvg_u(b, nvg_nm(b, "seq_tier[%d]", i), 1) : 0;
            if (i == 0) s->tier = tier;
            if (s->decoder_model_info_present) {
                s->model_present[i] = (uint8_t)nvg_u(b, nvg_nm(b, "decoder_model_present_for_this_op[%d]", i), 1);
                if (s->model_present[i]) { nvg_u(b, nvg_nm(b, "decoder_buffer_delay[%d]", i), bdl); nvg_u(b, nvg_nm(b, "encoder_buffer_delay[%d]", i), bdl); nvg_u(b, nvg_nm(b, "low_delay_mode_flag[%d]", i), 1); }
            }
            if (h->flags.initial_display_delay_present_flag) { if (nvg_u(b, nvg_nm(b, "initial_display_delay_present_for_this_op[%d]", i), 1)) nvg_u(b, nvg_nm(b, "initial_display_delay_minus_1[%d]", i), 4); }
        }
    }
    s->op_idc = s->op_idcs[0];
    h->frame_width_bits_minus_1 = (uint8_t)nvg_u(b, "frame_width_bits_minus_1", 4); h->frame_height_bits_minus_1 = (uint8_t)nvg_u(b, "frame_height_bits_minus_1", 4);
    h->max_frame_width_minus_1 = (uint16_t)nvg_u(b, "max_frame_width_minus_1", h->frame_width_bits_minus_1 + 1);
    h->max_frame_height_minus_1 = (uint16_t)nvg_u(b, "max_frame_height_minus_1", h->frame_height_bits_minus_1 + 1);
    s->max_w = (uint32_t)h->max_frame_width_minus_1 + 1; s->max_h = (uint32_t)h->max_frame_height_minus_1 + 1;
    if (!s->reduced) s->frame_id_numbers_present = h->flags.frame_id_numbers_present_flag = nvg_u(b, "frame_id_numbers_present_flag", 1);
    if (s->frame_id_numbers_present) {
        h->delta_frame_id_length_minus_2 = (uint8_t)nvg_u(b, "delta_frame_id_length_minus_2", 4); h->additional_frame_id_length_minus_1 = (uint8_t)nvg_u(b, "additional_frame_id_length_minus_1", 3);
        s->id_len = h->additional_frame_id_length_minus_1 + h->delta_frame_id_length_minus_2 + 3;
    }
    s->use_128 = h->flags.use_128x128_superblock = nvg_u(b, "use_128x128_superblock", 1);
    h->flags.enable_filter_intra = nvg_u(b, "enable_filter_intra", 1);
    h->flags.enable_intra_edge_filter = nvg_u(b, "enable_intra_edge_filter", 1);
    h->seq_force_screen_content_tools = STD_VIDEO_AV1_SELECT_SCREEN_CONTENT_TOOLS; h->seq_force_integer_mv = STD_VIDEO_AV1_SELECT_INTEGER_MV;
    if (!s->reduced) {
        h->flags.enable_interintra_compound = nvg_u(b, "enable_interintra_compound", 1);
        h->flags.enable_masked_compound = nvg_u(b, "enable_masked_compound", 1);
        s->enable_warped_motion = h->flags.enable_warped_motion = nvg_u(b, "enable_warped_motion", 1);
        h->flags.enable_dual_filter = nvg_u(b, "enable_dual_filter", 1);
        s->enable_order_hint = h->flags.enable_order_hint = nvg_u(b, "enable_order_hint", 1);
        if (s->enable_order_hint) {
            h->flags.enable_jnt_comp = nvg_u(b, "enable_jnt_comp", 1);
            s->enable_ref_frame_mvs = h->flags.enable_ref_frame_mvs = nvg_u(b, "enable_ref_frame_mvs", 1);
        }
        if (nvg_u(b, "seq_choose_screen_content_tools", 1)) h->seq_force_screen_content_tools = STD_VIDEO_AV1_SELECT_SCREEN_CONTENT_TOOLS;
        else h->seq_force_screen_content_tools = (uint8_t)nvg_u(b, "seq_force_screen_content_tools", 1);
        if (h->seq_force_screen_content_tools > 0) {
            if (nvg_u(b, "seq_choose_integer_mv", 1)) h->seq_force_integer_mv = STD_VIDEO_AV1_SELECT_INTEGER_MV;
            else h->seq_force_integer_mv = (uint8_t)nvg_u(b, "seq_force_integer_mv", 1);
        } else h->seq_force_integer_mv = STD_VIDEO_AV1_SELECT_INTEGER_MV;
        if (s->enable_order_hint) { h->order_hint_bits_minus_1 = (uint8_t)nvg_u(b, "order_hint_bits_minus_1", 3); s->order_hint_bits = h->order_hint_bits_minus_1 + 1; }
    }
    s->force_sct = h->seq_force_screen_content_tools; s->force_imv = h->seq_force_integer_mv;
    s->enable_superres = h->flags.enable_superres = nvg_u(b, "enable_superres", 1);
    s->enable_cdef = h->flags.enable_cdef = nvg_u(b, "enable_cdef", 1);
    s->enable_restoration = h->flags.enable_restoration = nvg_u(b, "enable_restoration", 1);
    /* color_config */
    int hbd = (int)nvg_u(b, "high_bitdepth", 1);
    if (s->profile == 2 && hbd) s->bit_depth = nvg_u(b, "twelve_bit", 1) ? 12 : 10; else s->bit_depth = hbd ? 10 : 8;
    s->mono = s->profile == 1 ? 0 : (int)nvg_u(b, "mono_chrome", 1);
    s->num_planes = s->mono ? 1 : 3;
    c->flags.mono_chrome = (uint32_t)s->mono; c->BitDepth = (uint8_t)s->bit_depth;
    c->flags.color_description_present_flag = nvg_u(b, "color_description_present_flag", 1);
    c->color_primaries = STD_VIDEO_AV1_COLOR_PRIMARIES_UNSPECIFIED; c->transfer_characteristics = STD_VIDEO_AV1_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
    c->matrix_coefficients = STD_VIDEO_AV1_MATRIX_COEFFICIENTS_UNSPECIFIED;
    if (c->flags.color_description_present_flag) {
        c->color_primaries = (StdVideoAV1ColorPrimaries)nvg_u(b, "color_primaries", 8);
        c->transfer_characteristics = (StdVideoAV1TransferCharacteristics)nvg_u(b, "transfer_characteristics", 8);
        c->matrix_coefficients = (StdVideoAV1MatrixCoefficients)nvg_u(b, "matrix_coefficients", 8);
    }
    if (s->mono) {
        c->flags.color_range = nvg_u(b, "color_range", 1); s->subx = s->suby = 1; c->chroma_sample_position = STD_VIDEO_AV1_CHROMA_SAMPLE_POSITION_UNKNOWN;
    } else if (c->color_primaries == STD_VIDEO_AV1_COLOR_PRIMARIES_BT_709 && c->transfer_characteristics == STD_VIDEO_AV1_TRANSFER_CHARACTERISTICS_SRGB &&
               c->matrix_coefficients == STD_VIDEO_AV1_MATRIX_COEFFICIENTS_IDENTITY) {
        c->flags.color_range = 1; s->subx = s->suby = 0;
        c->flags.separate_uv_delta_q = nvg_u(b, "separate_uv_delta_q", 1);
    } else {
        c->flags.color_range = nvg_u(b, "color_range", 1);
        if (s->profile == 0) s->subx = s->suby = 1;
        else if (s->profile == 1) s->subx = s->suby = 0;
        else if (s->bit_depth == 12) { s->subx = (int)nvg_u(b, "subsampling_x", 1); s->suby = s->subx ? (int)nvg_u(b, "subsampling_y", 1) : 0; }
        else { s->subx = 1; s->suby = 0; }
        if (s->subx && s->suby) c->chroma_sample_position = (StdVideoAV1ChromaSamplePosition)nvg_u(b, "chroma_sample_position", 2);
        c->flags.separate_uv_delta_q = nvg_u(b, "separate_uv_delta_q", 1);
    }
    c->subsampling_x = (uint8_t)s->subx; c->subsampling_y = (uint8_t)s->suby;
    s->film_grain_present = h->flags.film_grain_params_present = nvg_u(b, "film_grain_params_present", 1);
    if (b->err) return NVG_AV1_BAD;
    s->valid = 1;
    nvg_av1_seq_fix(s);
    return 0;
}

/* ------------------------------------------------------------------ helpers of the frame header */

static int rel_dist(const nvg_av1_seq *s, int a, int b)
{
    if (!s->enable_order_hint) return 0;
    int diff = a - b, m = 1 << (s->order_hint_bits - 1);
    return (diff & (m - 1)) - (diff & m);
}
static int tile_log2(int blk, int target) { int k = 0; while ((blk << k) < target) k++; return k; }
static int clip3(int lo, int hi, int x) { return x < lo ? lo : x > hi ? hi : x; }

static int inverse_recenter(int r, int v) { return v > 2 * r ? v : (v & 1) ? r - ((v + 1) >> 1) : r + (v >> 1); }
static int decode_subexp(nvg_br *b, int num_syms)
{
    /* the run of subexp_more_bits is one traced element (value = ones, bits = bits read), as the reference parser's trace shows it */
    int i = 0, mk = 0, k = 3, ones = 0, nread = 0;
    for (;;) {
        int b2 = i ? k + i - 1 : k, a = 1 << b2;
        if (num_syms <= mk + 3 * a) {
            if (b->trace && !b->err && nread) b->trace(b->tctx, "subexp_more_bits", ones, nread);
            return (int)ns(b, "subexp_final_bits", (uint32_t)(num_syms - mk)) + mk;
        }
        nread++;
        if (nvg_bits_raw(b, 1)) { i++; ones++; mk += a; }
        else {
            if (b->trace && !b->err) b->trace(b->tctx, "subexp_more_bits", ones, nread);
            return (int)nvg_u(b, "subexp_bits", b2) + mk;
        }
        if (b->err) return 0;
    }
}
static const int8_t default_lf_ref[8] = { 1, 0, 0, 0, -1, 0, -1, -1 };

typedef struct fh {
    nvg_av1_dec *d; const nvg_av1_seq *s; nvg_br *b; nvg_av1_pic *p;
    int frame_type, intra, show_frame, showable, error_res, disable_cdf_update, allow_sct, force_imv, size_override, primary_ref, allow_hp_mv, use_ref_mvs, allow_intrabc;
    int ref_idx[7], order_hint, order_hints[8], sign_bias[8];
    uint32_t up_w, w, h, render_w, render_h, mi_cols, mi_rows;
    int use_superres, denom;
    int coded_lossless, all_lossless;
    int32_t prev_gm[8][6];
    int8_t lf_ref[8], lf_mode[2]; uint8_t seg_en[8]; int16_t seg_data[8][8]; int seg_enabled;
    int disable_end_cdf;
    int tile_cols, tile_rows, tile_cols_log2, tile_rows_log2;
} fh;

static void superres_params(fh *f)
{
    f->use_superres = f->s->enable_superres ? (int)nvg_u(f->b, "use_superres", 1) : 0;
    if (f->use_superres) { f->p->std.coded_denom = (uint8_t)nvg_u(f->b, "coded_denom", 3); f->denom = f->p->std.coded_denom + 9; }
    else f->denom = 8;
    f->up_w = f->w;
    f->w = (f->up_w * 8 + (uint32_t)(f->denom / 2)) / (uint32_t)f->denom;
}
static void compute_image_size(fh *f) { f->mi_cols = 2 * ((f->w + 7) >> 3); f->mi_rows = 2 * ((f->h + 7) >> 3); }
static void frame_size(fh *f)
{
    const nvg_av1_seq *s = f->s;
    if (f->size_override) {
        f->w = nvg_u(f->b, "frame_width_minus_1", s->std.frame_width_bits_minus_1 + 1) + 1; f->h = nvg_u(f->b, "frame_height_minus_1", s->std.frame_height_bits_minus_1 + 1) + 1;
    } else { f->w = s->max_w; f->h = s->max_h; }
    superres_params(f); compute_image_size(f);
}
static void render_size(fh *f)
{
    if (nvg_u(f->b, "render_and_frame_size_different", 1)) { f->render_w = nvg_u(f->b, "render_width_minus_1", 16) + 1; f->render_h = nvg_u(f->b, "render_height_minus_1", 16) + 1; f->p->std.flags.render_and_frame_size_different = 1; }
    else { f->render_w = f->up_w; f->render_h = f->h; }
}

static void set_frame_refs(fh *f, int last_idx, int gold_idx)
{
    const nvg_av1_seq *s = f->s; const nvg_av1_dec *d = f->d;
    int used[8] = { 0 }, shifted[8], cur_hint = 1 << (s->order_hint_bits - 1);
    for (int i = 0; i < 7; i++) f->ref_idx[i] = -1;
    f->ref_idx[0] = last_idx; f->ref_idx[3] = gold_idx; used[last_idx] = used[gold_idx] = 1;
    for (int i = 0; i < 8; i++) shifted[i] = cur_hint + rel_dist(s, d->ref[i].order_hint, f->order_hint);
    for (int pass = 0; pass < 3; pass++) {              /* ALTREF (latest backward), BWDREF, ALTREF2 (earliest backward) */
        int ref = -1, best = 0;
        for (int i = 0; i < 8; i++) {
            int hint = shifted[i];
            if (used[i] || hint < cur_hint) continue;
            if (pass == 0 ? (ref < 0 || hint >= best) : (ref < 0 || hint < best)) { ref = i; best = hint; }
        }
        if (ref >= 0) { f->ref_idx[pass == 0 ? 6 : pass == 1 ? 4 : 5] = ref; used[ref] = 1; }
    }
    static const int order[5] = { 1, 2, 4, 5, 6 };      /* LAST2, LAST3, BWDREF, ALTREF2, ALTREF as 0-based names */
    for (int k = 0; k < 5; k++) {
        if (f->ref_idx[order[k]] >= 0) continue;
        int ref = -1, best = 0;
        for (int i = 0; i < 8; i++) { int hint = shifted[i]; if (!used[i] && hint < cur_hint && (ref < 0 || hint >= best)) { ref = i; best = hint; } }
        if (ref >= 0) { f->ref_idx[order[k]] = ref; used[ref] = 1; }
    }
    int ref = -1, best = 0;
    for (int i = 0; i < 8; i++) { int hint = shifted[i]; if (ref < 0 || hint < best) { ref = i; best = hint; } }
    for (int i = 0; i < 7; i++) if (f->ref_idx[i] < 0) f->ref_idx[i] = ref;
}

static void frame_size_with_refs(fh *f)
{
    int found = 0;
    for (int i = 0; i < 7 && !found; i++) {
        found = (int)nvg_u(f->b, nvg_nm(f->b, "found_ref[%d]", i), 1);
        if (found) {
            const nvg_av1_ref *r = &f->d->ref[f->ref_idx[i]];
            f->up_w = r->up_w; f->w = f->up_w; f->h = r->h; f->render_w = r->render_w; f->render_h = r->render_h;
        }
    }
    if (!found) { frame_size(f); render_size(f); }
    else { superres_params(f); compute_image_size(f); }
}

static void tile_info(fh *f)
{
    nvg_br *b = f->b; const nvg_av1_seq *s = f->s; nvg_av1_pic *p = f->p;
    int sb_cols = s->use_128 ? (int)((f->mi_cols + 31) >> 5) : (int)((f->mi_cols + 15) >> 4);
    int sb_rows = s->use_128 ? (int)((f->mi_rows + 31) >> 5) : (int)((f->mi_rows + 15) >> 4);
    int sb_shift = s->use_128 ? 5 : 4, sb_size = sb_shift + 2;
    int max_tile_w_sb = 4096 >> sb_size, max_tile_area_sb = (4096 * 2304) >> (2 * sb_size);
    int min_l2c = tile_log2(max_tile_w_sb, sb_cols), max_l2c = tile_log2(1, sb_cols < 64 ? sb_cols : 64), max_l2r = tile_log2(1, sb_rows < 64 ? sb_rows : 64);
    int a = tile_log2(max_tile_area_sb, sb_rows * sb_cols), min_l2t = min_l2c > a ? min_l2c : a;
    StdVideoAV1TileInfo *t = &p->ti;
    t->flags.uniform_tile_spacing_flag = nvg_u(b, "uniform_tile_spacing_flag", 1);
    int i;
    if (t->flags.uniform_tile_spacing_flag) {
        f->tile_cols_log2 = min_l2c;
        { int nb = 0, base = f->tile_cols_log2;
          while (f->tile_cols_log2 < max_l2c) { nb++; if (nvg_bits_raw(b, 1)) f->tile_cols_log2++; else break; }
          if (b->trace && !b->err && nb) b->trace(b->tctx, "tile_cols_log2", f->tile_cols_log2 - base, nb); }
        int tw = (sb_cols + (1 << f->tile_cols_log2) - 1) >> f->tile_cols_log2;
        for (i = 0; i * tw < sb_cols && i < 64; i++) p->mi_col_starts[i] = (uint16_t)((i * tw) << sb_shift);
        p->mi_col_starts[i] = (uint16_t)f->mi_cols; f->tile_cols = i;
        int min_l2r = min_l2t - f->tile_cols_log2 > 0 ? min_l2t - f->tile_cols_log2 : 0;
        f->tile_rows_log2 = min_l2r;
        { int nb = 0, base = f->tile_rows_log2;
          while (f->tile_rows_log2 < max_l2r) { nb++; if (nvg_bits_raw(b, 1)) f->tile_rows_log2++; else break; }
          if (b->trace && !b->err && nb) b->trace(b->tctx, "tile_rows_log2", f->tile_rows_log2 - base, nb); }
        int th = (sb_rows + (1 << f->tile_rows_log2) - 1) >> f->tile_rows_log2;
        for (i = 0; i * th < sb_rows && i < 64; i++) p->mi_row_starts[i] = (uint16_t)((i * th) << sb_shift);
        p->mi_row_starts[i] = (uint16_t)f->mi_rows; f->tile_rows = i;
    } else {
        int widest = 0, start = 0;
        for (i = 0; start < sb_cols && i < 64; i++) {
            p->mi_col_starts[i] = (uint16_t)(start << sb_shift);
            int maxw = sb_cols - start < max_tile_w_sb ? sb_cols - start : max_tile_w_sb;
            int size = (int)ns(b, nvg_nm(b, "width_in_sbs_minus_1[%d]", i), (uint32_t)maxw) + 1;
            if (size > widest) widest = size;
            start += size;
        }
        p->mi_col_starts[i] = (uint16_t)f->mi_cols; f->tile_cols = i; f->tile_cols_log2 = tile_log2(1, f->tile_cols);
        int area = min_l2t > 0 ? (sb_rows * sb_cols) >> (min_l2t + 1) : sb_rows * sb_cols;
        int max_th = area / (widest ? widest : 1); if (max_th < 1) max_th = 1;
        start = 0;
        for (i = 0; start < sb_rows && i < 64; i++) {
            p->mi_row_starts[i] = (uint16_t)(start << sb_shift);
            int maxh = sb_rows - start < max_th ? sb_rows - start : max_th;
            int size = (int)ns(b, nvg_nm(b, "height_in_sbs_minus_1[%d]", i), (uint32_t)maxh) + 1;
            start += size;
        }
        p->mi_row_starts[i] = (uint16_t)f->mi_rows; f->tile_rows = i; f->tile_rows_log2 = tile_log2(1, f->tile_rows);
    }
    for (i = 0; i < f->tile_cols; i++) { int e = i + 1 < f->tile_cols ? p->mi_col_starts[i + 1] >> sb_shift : sb_cols; p->w_sbs_m1[i] = (uint16_t)(e - (p->mi_col_starts[i] >> sb_shift) - 1); }
    for (i = 0; i < f->tile_rows; i++) { int e = i + 1 < f->tile_rows ? p->mi_row_starts[i + 1] >> sb_shift : sb_rows; p->h_sbs_m1[i] = (uint16_t)(e - (p->mi_row_starts[i] >> sb_shift) - 1); }
    t->TileCols = (uint8_t)f->tile_cols; t->TileRows = (uint8_t)f->tile_rows;
    f->d->tile_size_bytes = 4;
    if (f->tile_cols_log2 > 0 || f->tile_rows_log2 > 0) {
        t->context_update_tile_id = (uint16_t)nvg_u(b, "context_update_tile_id", f->tile_rows_log2 + f->tile_cols_log2);
        t->tile_size_bytes_minus_1 = (uint8_t)nvg_u(b, "tile_size_bytes_minus1", 2);
        f->d->tile_size_bytes = t->tile_size_bytes_minus_1 + 1;
    }
}

static int read_delta_q(nvg_br *b, const char *nm)
{
    if (!nvg_u(b, nvg_nm(b, "%s.delta_coded", nm), 1)) return 0;
    return sgn(b, nvg_nm(b, "%s.delta_q", nm), 7);
}

static void quantization_params(fh *f)
{
    nvg_br *b = f->b; StdVideoAV1Quantization *q = &f->p->q; const nvg_av1_seq *s = f->s;
    q->base_q_idx = (uint8_t)nvg_u(b, "base_q_idx", 8);
    q->DeltaQYDc = (int8_t)read_delta_q(b, "delta_q_y_dc");
    if (s->num_planes > 1) {
        q->flags.diff_uv_delta = s->cc.flags.separate_uv_delta_q ? nvg_u(b, "diff_uv_delta", 1) : 0;
        q->DeltaQUDc = (int8_t)read_delta_q(b, "delta_q_u_dc"); q->DeltaQUAc = (int8_t)read_delta_q(b, "delta_q_u_ac");
        if (q->flags.diff_uv_delta) { q->DeltaQVDc = (int8_t)read_delta_q(b, "delta_q_v_dc"); q->DeltaQVAc = (int8_t)read_delta_q(b, "delta_q_v_ac"); }
        else { q->DeltaQVDc = q->DeltaQUDc; q->DeltaQVAc = q->DeltaQUAc; }
    }
    q->flags.using_qmatrix = nvg_u(b, "using_qmatrix", 1);
    if (q->flags.using_qmatrix) {
        q->qm_y = (uint8_t)nvg_u(b, "qm_y", 4); q->qm_u = (uint8_t)nvg_u(b, "qm_u", 4);
        q->qm_v = s->cc.flags.separate_uv_delta_q ? (uint8_t)nvg_u(b, "qm_v", 4) : q->qm_u;
    }
}

static void segmentation_params(fh *f)
{
    static const int bits[8] = { 8, 6, 6, 6, 6, 3, 0, 0 }, sgnd[8] = { 1, 1, 1, 1, 1, 0, 0, 0 }, mx[8] = { 255, 63, 63, 63, 63, 7, 0, 0 };
    nvg_br *b = f->b; StdVideoDecodeAV1PictureInfoFlags *fl = &f->p->std.flags;
    f->seg_enabled = fl->segmentation_enabled = nvg_u(b, "segmentation_enabled", 1);
    if (f->seg_enabled) {
        if (f->primary_ref == PRIMARY_REF_NONE) { fl->segmentation_update_map = 1; fl->segmentation_temporal_update = 0; fl->segmentation_update_data = 1; }
        else {
            fl->segmentation_update_map = nvg_u(b, "segmentation_update_map", 1);
            if (fl->segmentation_update_map) fl->segmentation_temporal_update = nvg_u(b, "segmentation_temporal_update", 1);
            fl->segmentation_update_data = nvg_u(b, "segmentation_update_data", 1);
        }
        if (fl->segmentation_update_data) {
            for (int i = 0; i < 8; i++) for (int j = 0; j < 8; j++) {
                int en = (int)nvg_u(b, nvg_nm(b, "feature_enabled[%d][%d]", i, j), 1), v = 0;
                if (en) {
                    f->seg_en[i] |= (uint8_t)(1u << j); 
                    if (sgnd[j]) v = clip3(-mx[j], mx[j], sgn(b, nvg_nm(b, "feature_value[%d][%d]", i, j), 1 + bits[j]));
                    else v = clip3(0, mx[j], (int)nvg_u(b, nvg_nm(b, "feature_value[%d][%d]", i, j), bits[j]));
                } else f->seg_en[i] &= (uint8_t)~(1u << j);
                f->seg_data[i][j] = (int16_t)v;
            }
        }
    } else { memset(f->seg_en, 0, sizeof f->seg_en); memset(f->seg_data, 0, sizeof f->seg_data); }
}

static int seg_qidx(const fh *f, int ignore_delta, int seg_id, int cur_q)
{
    int base = f->p->q.base_q_idx;
    if (f->seg_enabled && (f->seg_en[seg_id] & 1)) {
        int q = base + f->seg_data[seg_id][0];
        if (!ignore_delta && f->p->std.flags.delta_q_present) q = cur_q + f->seg_data[seg_id][0];
        return clip3(0, 255, q);
    }
    if (!ignore_delta && f->p->std.flags.delta_q_present) return cur_q;
    return base;
}

static void loop_filter_params(fh *f)
{
    nvg_br *b = f->b; StdVideoAV1LoopFilter *lf = &f->p->lf; const nvg_av1_seq *s = f->s;
    if (f->coded_lossless || f->allow_intrabc) {
        memcpy(f->lf_ref, default_lf_ref, 8); memset(f->lf_mode, 0, 2);
        memcpy(lf->loop_filter_ref_deltas, f->lf_ref, 8); memcpy(lf->loop_filter_mode_deltas, f->lf_mode, 2);
        return;
    }
    lf->loop_filter_level[0] = (uint8_t)nvg_u(b, "loop_filter_level[0]", 6); lf->loop_filter_level[1] = (uint8_t)nvg_u(b, "loop_filter_level[1]", 6);
    if (s->num_planes > 1 && (lf->loop_filter_level[0] || lf->loop_filter_level[1])) {
        lf->loop_filter_level[2] = (uint8_t)nvg_u(b, "loop_filter_level[2]", 6); lf->loop_filter_level[3] = (uint8_t)nvg_u(b, "loop_filter_level[3]", 6);
    }
    lf->loop_filter_sharpness = (uint8_t)nvg_u(b, "loop_filter_sharpness", 3);
    lf->flags.loop_filter_delta_enabled = nvg_u(b, "loop_filter_delta_enabled", 1);
    if (lf->flags.loop_filter_delta_enabled) {
        lf->flags.loop_filter_delta_update = nvg_u(b, "loop_filter_delta_update", 1);
        if (lf->flags.loop_filter_delta_update) {
            for (int i = 0; i < 8; i++) if (nvg_u(b, nvg_nm(b, "update_ref_delta[%d]", i), 1)) { lf->update_ref_delta |= (uint8_t)(1u << i); f->lf_ref[i] = (int8_t)sgn(b, nvg_nm(b, "loop_filter_ref_deltas[%d]", i), 7); }
            for (int i = 0; i < 2; i++) if (nvg_u(b, nvg_nm(b, "update_mode_delta[%d]", i), 1)) { lf->update_mode_delta |= (uint8_t)(1u << i); f->lf_mode[i] = (int8_t)sgn(b, nvg_nm(b, "loop_filter_mode_deltas[%d]", i), 7); }
        }
    }
    memcpy(lf->loop_filter_ref_deltas, f->lf_ref, 8); memcpy(lf->loop_filter_mode_deltas, f->lf_mode, 2);
}

static void cdef_params(fh *f)
{
    nvg_br *b = f->b; StdVideoAV1CDEF *c = &f->p->cdef; const nvg_av1_seq *s = f->s;
    /* the secondary strengths go as coded (0..3): the decoder itself reads 3 as 4 (5.9.19) */
    if (f->coded_lossless || f->allow_intrabc || !s->enable_cdef) { c->cdef_bits = 0; c->cdef_damping_minus_3 = 0; return; }
    c->cdef_damping_minus_3 = (uint8_t)nvg_u(b, "cdef_damping_minus_3", 2); c->cdef_bits = (uint8_t)nvg_u(b, "cdef_bits", 2);
    for (int i = 0; i < (1 << c->cdef_bits); i++) {
        c->cdef_y_pri_strength[i] = (uint8_t)nvg_u(b, nvg_nm(b, "cdef_y_pri_strength[%d]", i), 4);
        c->cdef_y_sec_strength[i] = (uint8_t)nvg_u(b, nvg_nm(b, "cdef_y_sec_strength[%d]", i), 2);
        if (s->num_planes > 1) {
            c->cdef_uv_pri_strength[i] = (uint8_t)nvg_u(b, nvg_nm(b, "cdef_uv_pri_strength[%d]", i), 4);
            c->cdef_uv_sec_strength[i] = (uint8_t)nvg_u(b, nvg_nm(b, "cdef_uv_sec_strength[%d]", i), 2);
        }
    }
}

static void lr_params(fh *f)
{
    static const int remap[4] = { STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_NONE, STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_SWITCHABLE,
                                  STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_WIENER, STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_SGRPROJ };
    nvg_br *b = f->b; StdVideoAV1LoopRestoration *l = &f->p->lr; const nvg_av1_seq *s = f->s; StdVideoDecodeAV1PictureInfoFlags *fl = &f->p->std.flags;
    for (int i = 0; i < 3; i++) l->LoopRestorationSize[i] = 3;
    if (f->all_lossless || f->allow_intrabc || !s->enable_restoration) return;
    for (int i = 0; i < s->num_planes; i++) {
        l->FrameRestorationType[i] = (StdVideoAV1FrameRestorationType)remap[nvg_u(b, nvg_nm(b, "lr_type[%d]", i), 2)];
        if (l->FrameRestorationType[i] != STD_VIDEO_AV1_FRAME_RESTORATION_TYPE_NONE) { fl->UsesLr = 1; if (i > 0) fl->usesChromaLr = 1; }
    }
    if (fl->UsesLr) {
        int shift;
        if (s->use_128) shift = (int)nvg_u(b, "lr_unit_shift", 1) + 1;
        else {
            shift = (int)nvg_bits_raw(b, 1); int nb = 1;
            if (shift) { shift += (int)nvg_bits_raw(b, 1); nb = 2; }
            if (b->trace && !b->err) b->trace(b->tctx, "lr_unit_shift", shift, nb);        /* FFmpeg traces the two bits as one element */
        }
        /* Vulkan takes log2 of the unit size minus 5: 1, 2, 3 for units of 64, 128, 256 samples */
        l->LoopRestorationSize[0] = (uint16_t)(1 + shift);
        int uv = (s->subx && s->suby && fl->usesChromaLr) ? (int)nvg_u(b, "lr_uv_shift", 1) : 0;
        l->LoopRestorationSize[1] = l->LoopRestorationSize[2] = (uint16_t)(1 + shift - uv);
    }
}

static void skip_mode_params(fh *f)
{
    nvg_br *b = f->b; const nvg_av1_seq *s = f->s; const nvg_av1_dec *d = f->d; StdVideoDecodeAV1PictureInfo *p = &f->p->std;
    int allowed = 0;
    if (!(f->intra || !p->flags.reference_select || !s->enable_order_hint)) {
        int fwd = -1, bwd = -1, fh_ = 0, bh = 0;
        for (int i = 0; i < 7; i++) {
            int hint = d->ref[f->ref_idx[i]].order_hint;
            if (rel_dist(s, hint, f->order_hint) < 0) { if (fwd < 0 || rel_dist(s, hint, fh_) > 0) { fwd = i; fh_ = hint; } }
            else if (rel_dist(s, hint, f->order_hint) > 0) { if (bwd < 0 || rel_dist(s, hint, bh) < 0) { bwd = i; bh = hint; } }
        }
        if (fwd >= 0) {
            if (bwd >= 0) { allowed = 1; p->SkipModeFrame[0] = (uint8_t)(1 + (fwd < bwd ? fwd : bwd)); p->SkipModeFrame[1] = (uint8_t)(1 + (fwd > bwd ? fwd : bwd)); }
            else {
                int sf = -1, sh = 0;
                for (int i = 0; i < 7; i++) {
                    int hint = d->ref[f->ref_idx[i]].order_hint;
                    if (rel_dist(s, hint, fh_) < 0) { if (sf < 0 || rel_dist(s, hint, sh) > 0) { sf = i; sh = hint; } }
                }
                if (sf >= 0) { allowed = 1; p->SkipModeFrame[0] = (uint8_t)(1 + (fwd < sf ? fwd : sf)); p->SkipModeFrame[1] = (uint8_t)(1 + (fwd > sf ? fwd : sf)); }
            }
        }
    }
    p->flags.skip_mode_present = allowed ? nvg_u(b, "skip_mode_present", 1) : 0;
}

static void read_global_param(fh *f, StdVideoAV1GlobalMotion *g, int type, int ref, int idx)
{
    int abs_bits = 12, prec_bits = 15;
    if (idx < 2) {
        if (type == 1) { abs_bits = 9 - !f->allow_hp_mv; prec_bits = 3 - !f->allow_hp_mv; }
        else { abs_bits = 12; prec_bits = 6; }
    }
    int prec_diff = WARPEDMODEL_PREC_BITS - prec_bits, round = (idx % 3) == 2 ? (1 << WARPEDMODEL_PREC_BITS) : 0, sub = (idx % 3) == 2 ? (1 << prec_bits) : 0;
    int mx = 1 << abs_bits, r = (f->prev_gm[ref][idx] >> prec_diff) - sub;
    /* decode_signed_subexp_with_ref(-mx, mx + 1, r), open-coded: the reference trace shows the raw subexp value as gm_params[ref][idx] */
    int mxs = 2 * mx + 1, rr = r + mx, v = decode_subexp(f->b, mxs);
    if (f->b->trace && !f->b->err) f->b->trace(f->b->tctx, nvg_nm(f->b, "gm_params[%d][%d]", ref, idx), v, 0);
    int dv = ((rr << 1) <= mxs ? inverse_recenter(rr, v) : mxs - 1 - inverse_recenter(mxs - 1 - rr, v)) - mx;
    g->gm_params[ref][idx] = (dv * (1 << prec_diff)) + round;
}

static void global_motion_params(fh *f)
{
    nvg_br *b = f->b; StdVideoAV1GlobalMotion *g = &f->p->gm;
    for (int r = 1; r < 8; r++) { g->GmType[r] = 0; for (int i = 0; i < 6; i++) g->gm_params[r][i] = (i % 3 == 2) ? 1 << WARPEDMODEL_PREC_BITS : 0; }
    if (f->intra) return;
    for (int r = 1; r < 8; r++) {
        int type = 0;
        if (nvg_u(b, nvg_nm(b, "is_global[%d]", r), 1)) {
            if (nvg_u(b, nvg_nm(b, "is_rot_zoom[%d]", r), 1)) type = 2;
            else type = nvg_u(b, nvg_nm(b, "is_translation[%d]", r), 1) ? 1 : 3;
        }
        g->GmType[r] = (uint8_t)type;
        if (type >= 2) {
            read_global_param(f, g, type, r, 2); read_global_param(f, g, type, r, 3);
            if (type == 3) { read_global_param(f, g, type, r, 4); read_global_param(f, g, type, r, 5); }
            else { g->gm_params[r][4] = -g->gm_params[r][3]; g->gm_params[r][5] = g->gm_params[r][2]; }
        }
        if (type >= 1) { read_global_param(f, g, type, r, 0); read_global_param(f, g, type, r, 1); }
        if (b->err) return;
    }
}

static void film_grain_params(fh *f)
{
    nvg_br *b = f->b; StdVideoAV1FilmGrain *g = &f->p->fg; const nvg_av1_seq *s = f->s; nvg_av1_pic *p = f->p;
    memset(g, 0, sizeof *g);
    if (!s->film_grain_present || (!f->show_frame && !f->showable)) return;
    p->apply_grain = p->std.flags.apply_grain = (int)nvg_u(b, "apply_grain", 1);
    if (!p->apply_grain) return;
    g->grain_seed = (uint16_t)nvg_u(b, "grain_seed", 16);
    g->flags.update_grain = f->frame_type == INTER_FRAME ? nvg_u(b, "update_grain", 1) : 1;
    if (!g->flags.update_grain) {
        g->film_grain_params_ref_idx = (uint8_t)nvg_u(b, "film_grain_params_ref_idx", 3);
        uint16_t seed = g->grain_seed;
        const nvg_av1_ref *r = &f->d->ref[g->film_grain_params_ref_idx];
        if (!r->valid || !r->fg_valid) { b->err = 1; return; }
        uint8_t idx = g->film_grain_params_ref_idx;
        *g = r->fg; g->grain_seed = seed; g->film_grain_params_ref_idx = idx; g->flags.update_grain = 0;
        return;
    }
    g->num_y_points = (uint8_t)nvg_u(b, "num_y_points", 4);
    if (g->num_y_points > 14) { b->err = 1; return; }
    for (int i = 0; i < g->num_y_points; i++) { g->point_y_value[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_y_value[%d]", i), 8); g->point_y_scaling[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_y_scaling[%d]", i), 8); }
    g->flags.chroma_scaling_from_luma = s->mono ? 0 : nvg_u(b, "chroma_scaling_from_luma", 1);
    if (s->mono || g->flags.chroma_scaling_from_luma || (s->subx == 1 && s->suby == 1 && g->num_y_points == 0)) { g->num_cb_points = g->num_cr_points = 0; }
    else {
        g->num_cb_points = (uint8_t)nvg_u(b, "num_cb_points", 4);
        if (g->num_cb_points > 10) { b->err = 1; return; }
        for (int i = 0; i < g->num_cb_points; i++) { g->point_cb_value[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_cb_value[%d]", i), 8); g->point_cb_scaling[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_cb_scaling[%d]", i), 8); }
        g->num_cr_points = (uint8_t)nvg_u(b, "num_cr_points", 4);
        if (g->num_cr_points > 10) { b->err = 1; return; }
        for (int i = 0; i < g->num_cr_points; i++) { g->point_cr_value[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_cr_value[%d]", i), 8); g->point_cr_scaling[i] = (uint8_t)nvg_u(b, nvg_nm(b, "point_cr_scaling[%d]", i), 8); }
    }
    g->grain_scaling_minus_8 = (uint8_t)nvg_u(b, "grain_scaling_minus_8", 2); g->ar_coeff_lag = (uint8_t)nvg_u(b, "ar_coeff_lag", 2);
    int npl = 2 * g->ar_coeff_lag * (g->ar_coeff_lag + 1), npc = npl;
    if (g->num_y_points) { npc = npl + 1; for (int i = 0; i < npl; i++) g->ar_coeffs_y_plus_128[i] = (int8_t)nvg_u(b, nvg_nm(b, "ar_coeffs_y_plus_128[%d]", i), 8); }
    if (g->flags.chroma_scaling_from_luma || g->num_cb_points) for (int i = 0; i < npc; i++) g->ar_coeffs_cb_plus_128[i] = (int8_t)nvg_u(b, nvg_nm(b, "ar_coeffs_cb_plus_128[%d]", i), 8);
    if (g->flags.chroma_scaling_from_luma || g->num_cr_points) for (int i = 0; i < npc; i++) g->ar_coeffs_cr_plus_128[i] = (int8_t)nvg_u(b, nvg_nm(b, "ar_coeffs_cr_plus_128[%d]", i), 8);
    g->ar_coeff_shift_minus_6 = (uint8_t)nvg_u(b, "ar_coeff_shift_minus_6", 2); g->grain_scale_shift = (uint8_t)nvg_u(b, "grain_scale_shift", 2);
    if (g->num_cb_points) { g->cb_mult = (uint8_t)nvg_u(b, "cb_mult", 8); g->cb_luma_mult = (uint8_t)nvg_u(b, "cb_luma_mult", 8); g->cb_offset = (uint16_t)nvg_u(b, "cb_offset", 9); }
    if (g->num_cr_points) { g->cr_mult = (uint8_t)nvg_u(b, "cr_mult", 8); g->cr_luma_mult = (uint8_t)nvg_u(b, "cr_luma_mult", 8); g->cr_offset = (uint16_t)nvg_u(b, "cr_offset", 9); }
    g->flags.overlap_flag = nvg_u(b, "overlap_flag", 1); g->flags.clip_to_restricted_range = nvg_u(b, "clip_to_restricted_range", 1);
}

/* ------------------------------------------------------------------ frame header */

static void ref_info_for(const nvg_av1_ref *r, StdVideoDecodeAV1ReferenceInfo *o)
{
    memset(o, 0, sizeof *o);
    o->flags.disable_frame_end_update_cdf = (uint32_t)r->disable_end_cdf; o->flags.segmentation_enabled = (uint32_t)r->seg_enabled;
    o->frame_type = (uint8_t)r->frame_type; o->OrderHint = r->order_hint; memcpy(o->SavedOrderHints, r->saved_order_hints, 8);
    o->RefFrameSignBias = r->sign_bias;
}

/* Parses uncompressed_header. Returns 0, or an NVG_AV1_* error. The reference state is updated at the end (7.20, 7.21). */
static int frame_header(nvg_av1_dec *d, nvg_br *b, nvg_av1_pic *p)
{
    const nvg_av1_seq *s = &d->seq;
    fh F; fh *f = &F;
    memset(f, 0, sizeof *f); f->d = d; f->s = s; f->b = b; f->p = p;
    memset(p, 0, sizeof *p);
    nvg_av1_pic_fix(p);
    StdVideoDecodeAV1PictureInfo *si = &p->std;
    int all = 0xff;
    if (!s->valid) return NVG_AV1_NO_REF;
    if (s->reduced) { f->frame_type = KEY_FRAME; f->intra = 1; f->show_frame = 1; f->showable = 0; }
    else {
        if (nvg_u(b, "show_existing_frame", 1)) {
            p->show_existing = 1; p->frame_to_show = (int)nvg_u(b, "frame_to_show_map_idx", 3);
            if (s->decoder_model_info_present && !s->equal_picture_interval) nvg_u(b, "frame_presentation_time", s->frame_presentation_time_len);
            if (s->frame_id_numbers_present) nvg_u(b, "display_frame_id", s->id_len);
            if (b->err) return NVG_AV1_BAD;
            const nvg_av1_ref *r = &d->ref[p->frame_to_show];
            if (!r->valid) return NVG_AV1_NO_REF;
            p->show_frame = 1; p->frame_type = r->frame_type; p->key = r->frame_type == KEY_FRAME;
            p->up_w = r->up_w; p->w = r->w; p->h = r->h; p->render_w = r->render_w; p->render_h = r->render_h; p->order_hint = r->order_hint;
            p->refresh_flags = p->key ? all : 0;
            if (s->film_grain_present && r->fg_valid) { p->fg = r->fg; p->apply_grain = 1; }
            if (p->key) { nvg_av1_ref copy = *r; for (int i = 0; i < 8; i++) d->ref[i] = copy; }   /* load + refresh of every reference name */
            p->complete = 1;
            return 0;
        }
        f->frame_type = (int)nvg_u(b, "frame_type", 2);
        f->intra = f->frame_type == INTRA_ONLY_FRAME || f->frame_type == KEY_FRAME;
        f->show_frame = (int)nvg_u(b, "show_frame", 1);
        if (f->show_frame && s->decoder_model_info_present && !s->equal_picture_interval) nvg_u(b, "frame_presentation_time", s->frame_presentation_time_len);
        f->showable = f->show_frame ? f->frame_type != KEY_FRAME : (int)nvg_u(b, "showable_frame", 1);
        f->error_res = (f->frame_type == SWITCH_FRAME || (f->frame_type == KEY_FRAME && f->show_frame)) ? 1 : (int)nvg_u(b, "error_resilient_mode", 1);
    }
    if (f->frame_type == KEY_FRAME && f->show_frame) for (int i = 0; i < 8; i++) { d->ref[i].valid = 0; d->ref[i].order_hint = 0; }
    f->disable_cdf_update = (int)nvg_u(b, "disable_cdf_update", 1);
    f->allow_sct = s->force_sct == STD_VIDEO_AV1_SELECT_SCREEN_CONTENT_TOOLS ? (int)nvg_u(b, "allow_screen_content_tools", 1) : s->force_sct;
    if (f->allow_sct) f->force_imv = s->force_imv == STD_VIDEO_AV1_SELECT_INTEGER_MV ? (int)nvg_u(b, "force_integer_mv", 1) : s->force_imv;
    if (f->intra) f->force_imv = 1 * (f->allow_sct ? f->force_imv : 0);
    if (s->frame_id_numbers_present) {
        f->d->cur_frame_id = nvg_u(b, "current_frame_id", s->id_len);
        /* mark_ref_frames: references too old to be addressed become invalid */
        uint32_t idlen = 1u << s->id_len, half = 1u << (s->id_len - 1);
        for (int i = 0; i < 8; i++) {
            if (f->frame_type == KEY_FRAME && f->show_frame) continue;
            if (d->cur_frame_id > half) { if (d->ref[i].frame_id > d->cur_frame_id || d->ref[i].frame_id < d->cur_frame_id - half) d->ref[i].valid = 0; }
            else if (d->ref[i].frame_id > d->cur_frame_id && d->ref[i].frame_id < d->cur_frame_id + idlen - half) d->ref[i].valid = 0;
        }
    } else d->cur_frame_id = 0;
    f->size_override = f->frame_type == SWITCH_FRAME ? 1 : s->reduced ? 0 : (int)nvg_u(b, "frame_size_override_flag", 1);
    f->order_hint = s->order_hint_bits ? (int)nvg_u(b, "order_hint", s->order_hint_bits) : 0;
    f->primary_ref = (f->intra || f->error_res) ? PRIMARY_REF_NONE : (int)nvg_u(b, "primary_ref_frame", 3);
    int buffer_removal_present = 0;
    if (s->decoder_model_info_present) {
        buffer_removal_present = (int)nvg_u(b, "buffer_removal_time_present_flag", 1);
        if (buffer_removal_present)
            for (int op = 0; op < s->n_ops; op++) if (s->model_present[op]) {
                int idc = s->op_idcs[op], in_t = (idc >> d->temporal_id) & 1, in_s = (idc >> (d->spatial_id + 8)) & 1;
                if (idc == 0 || (in_t && in_s)) nvg_u(b, nvg_nm(b, "buffer_removal_time[%d]", op), s->buffer_removal_time_len);
            }
    }
    int refresh = (f->frame_type == SWITCH_FRAME || (f->frame_type == KEY_FRAME && f->show_frame)) ? all : (int)nvg_u(b, "refresh_frame_flags", 8);
    if ((!f->intra || refresh != all) && f->error_res && s->enable_order_hint)
        for (int i = 0; i < 8; i++) {
            int h = (int)nvg_u(b, nvg_nm(b, "ref_order_hint[%d]", i), s->order_hint_bits);
            if (h != d->ref[i].order_hint || !d->ref[i].valid) { d->ref[i].order_hint = (uint8_t)h; d->ref[i].valid = 0; }
        }
    int frame_refs_short = 0;
    if (f->intra) {
        frame_size(f); render_size(f);
        if (f->allow_sct && f->up_w == f->w) f->allow_intrabc = (int)nvg_u(b, "allow_intrabc", 1);
    } else {
        int last_idx = 0, gold_idx = 0;
        if (s->enable_order_hint) {
            frame_refs_short = (int)nvg_u(b, "frame_refs_short_signaling", 1);
            if (frame_refs_short) { last_idx = (int)nvg_u(b, "last_frame_idx", 3); gold_idx = (int)nvg_u(b, "gold_frame_idx", 3); set_frame_refs(f, last_idx, gold_idx); }
        }
        for (int i = 0; i < 7; i++) {
            if (!frame_refs_short) f->ref_idx[i] = (int)nvg_u(b, nvg_nm(b, "ref_frame_idx[%d]", i), 3);
            if (s->frame_id_numbers_present) {
                int delta = (int)nvg_u(b, nvg_nm(b, "delta_frame_id_minus_1[%d]", i), s->std.delta_frame_id_length_minus_2 + 2) + 1;
                si->expectedFrameId[i + 1] = (d->cur_frame_id + (1u << s->id_len) - (uint32_t)delta) % (1u << s->id_len);
            }
        }
        for (int i = 0; i < 7; i++) if (!d->ref[f->ref_idx[i]].valid) return NVG_AV1_NO_REF;
        if (f->size_override && !f->error_res) frame_size_with_refs(f);
        else { frame_size(f); render_size(f); }
        f->allow_hp_mv = f->force_imv ? 0 : (int)nvg_u(b, "allow_high_precision_mv", 1);
        if (nvg_u(b, "is_filter_switchable", 1)) { si->flags.is_filter_switchable = 1; si->interpolation_filter = STD_VIDEO_AV1_INTERPOLATION_FILTER_SWITCHABLE; }
        else si->interpolation_filter = (StdVideoAV1InterpolationFilter)nvg_u(b, "interpolation_filter", 2);
        si->flags.is_motion_mode_switchable = nvg_u(b, "is_motion_mode_switchable", 1);
        f->use_ref_mvs = (f->error_res || !s->enable_ref_frame_mvs) ? 0 : (int)nvg_u(b, "use_ref_frame_mvs", 1);
        for (int i = 0; i < 7; i++) {
            int hint = d->ref[f->ref_idx[i]].order_hint;
            f->order_hints[1 + i] = hint;
            f->sign_bias[1 + i] = s->enable_order_hint ? rel_dist(s, hint, f->order_hint) > 0 : 0;
        }
    }
    f->disable_end_cdf = (s->reduced || f->disable_cdf_update) ? 1 : (int)nvg_u(b, "disable_frame_end_update_cdf", 1);
    /* init_non_coeff_cdfs / setup_past_independence or load_previous */
    if (f->primary_ref == PRIMARY_REF_NONE) {
        for (int r = 0; r < 8; r++) for (int i = 0; i < 6; i++) f->prev_gm[r][i] = (i % 3 == 2) ? 1 << WARPEDMODEL_PREC_BITS : 0;
        memcpy(f->lf_ref, default_lf_ref, 8); memset(f->lf_mode, 0, 2);
        memset(f->seg_en, 0, 8); memset(f->seg_data, 0, sizeof f->seg_data);
    } else {
        const nvg_av1_ref *r = &d->ref[f->ref_idx[f->primary_ref]];
        memcpy(f->prev_gm, r->gm, sizeof f->prev_gm); memcpy(f->lf_ref, r->lf_ref, 8); memcpy(f->lf_mode, r->lf_mode, 2);
        memcpy(f->seg_en, r->seg_en, 8); memcpy(f->seg_data, r->seg_data, sizeof f->seg_data);
    }
    tile_info(f);
    quantization_params(f);
    segmentation_params(f);
    /* delta_q_params, delta_lf_params */
    if (p->q.base_q_idx > 0) si->flags.delta_q_present = nvg_u(b, "delta_q_present", 1);
    if (si->flags.delta_q_present) si->delta_q_res = (uint8_t)nvg_u(b, "delta_q_res", 2);
    if (si->flags.delta_q_present) {
        if (!f->allow_intrabc) si->flags.delta_lf_present = nvg_u(b, "delta_lf_present", 1);
        if (si->flags.delta_lf_present) { si->delta_lf_res = (uint8_t)nvg_u(b, "delta_lf_res", 2); si->flags.delta_lf_multi = nvg_u(b, "delta_lf_multi", 1); }
    }
    f->coded_lossless = 1;
    for (int sid = 0; sid < 8; sid++) {
        int q = seg_qidx(f, 1, sid, 0);
        if (!(q == 0 && p->q.DeltaQYDc == 0 && p->q.DeltaQUAc == 0 && p->q.DeltaQUDc == 0 && p->q.DeltaQVAc == 0 && p->q.DeltaQVDc == 0)) f->coded_lossless = 0;
    }
    f->all_lossless = f->coded_lossless && f->w == f->up_w;
    loop_filter_params(f);
    cdef_params(f);
    lr_params(f);
    if (f->coded_lossless) si->TxMode = STD_VIDEO_AV1_TX_MODE_ONLY_4X4;
    else {
        si->TxMode = nvg_bits_raw(b, 1) ? STD_VIDEO_AV1_TX_MODE_SELECT : STD_VIDEO_AV1_TX_MODE_LARGEST;
        if (b->trace && !b->err) b->trace(b->tctx, "tx_mode", (int64_t)si->TxMode, 1);     /* FFmpeg names the derived mode */
    }
    si->flags.reference_select = f->intra ? 0 : nvg_u(b, "reference_select", 1);
    skip_mode_params(f);
    si->flags.allow_warped_motion = (f->intra || f->error_res || !s->enable_warped_motion) ? 0 : nvg_u(b, "allow_warped_motion", 1);
    si->flags.reduced_tx_set = nvg_u(b, "reduced_tx_set", 1);
    global_motion_params(f);
    film_grain_params(f);
    if (b->err) return NVG_AV1_BAD;
    /* what the picture info carries */
    si->flags.error_resilient_mode = (uint32_t)f->error_res; si->flags.disable_cdf_update = (uint32_t)f->disable_cdf_update;
    si->flags.use_superres = (uint32_t)f->use_superres; si->flags.allow_screen_content_tools = (uint32_t)f->allow_sct; si->flags.force_integer_mv = (uint32_t)f->force_imv;
    si->flags.frame_size_override_flag = (uint32_t)f->size_override; si->flags.buffer_removal_time_present_flag = (uint32_t)buffer_removal_present;
    si->flags.allow_intrabc = (uint32_t)f->allow_intrabc; si->flags.frame_refs_short_signaling = (uint32_t)frame_refs_short;
    si->flags.allow_high_precision_mv = (uint32_t)f->allow_hp_mv; si->flags.use_ref_frame_mvs = (uint32_t)f->use_ref_mvs;
    si->flags.disable_frame_end_update_cdf = (uint32_t)f->disable_end_cdf;
    si->frame_type = (StdVideoAV1FrameType)f->frame_type; si->current_frame_id = d->cur_frame_id; si->OrderHint = (uint8_t)f->order_hint;
    si->primary_ref_frame = (uint8_t)f->primary_ref; si->refresh_frame_flags = (uint8_t)refresh;
    for (int i = 1; i < 8; i++) si->OrderHints[i] = (uint8_t)f->order_hints[i];
    memcpy(p->seg.FeatureEnabled, f->seg_en, 8); memcpy(p->seg.FeatureData, f->seg_data, sizeof f->seg_data);
    p->show_frame = f->show_frame; si->flags.reserved = 0;
    p->showable_frame = f->showable; p->frame_type = f->frame_type; p->key = f->frame_type == KEY_FRAME; p->intra_only = f->frame_type == INTRA_ONLY_FRAME; p->error_res = f->error_res;
    p->refresh_flags = refresh; for (int i = 0; i < 7; i++) p->ref_idx[i] = f->intra ? -1 : f->ref_idx[i];
    p->up_w = f->up_w; p->w = f->w; p->h = f->h; p->render_w = f->render_w; p->render_h = f->render_h; p->order_hint = (uint8_t)f->order_hint;
    p->ti.TileCols = (uint8_t)f->tile_cols; p->ti.TileRows = (uint8_t)f->tile_rows;
    d->tile_cols_log2 = f->tile_cols_log2; d->tile_rows_log2 = f->tile_rows_log2; d->ntiles = f->tile_cols * f->tile_rows;
    /* references as this frame sees them (indexed by reference name), and this frame as a reference */
    for (int i = 0; i < 7; i++) if (!f->intra) {
        const nvg_av1_ref *r = &d->ref[f->ref_idx[i]];
        ref_info_for(r, &p->ref_info[1 + i]); p->ref_valid[1 + i] = 1;
    }
    nvg_av1_ref self; memset(&self, 0, sizeof self);
    self.frame_type = f->frame_type; self.order_hint = (uint8_t)f->order_hint; self.disable_end_cdf = f->disable_end_cdf; self.seg_enabled = f->seg_enabled;
    memcpy(self.saved_order_hints, si->OrderHints, 8);
    for (int i = 1; i < 8; i++) if (f->sign_bias[i]) self.sign_bias |= (uint8_t)(1u << i);
    ref_info_for(&self, &p->setup_info);
    /* reference frame update process: the headers of the following frames depend on it */
    self.valid = 1; self.showable = f->showable; self.frame_id = d->cur_frame_id; self.up_w = f->up_w; self.w = f->w; self.h = f->h;
    self.render_w = f->render_w; self.render_h = f->render_h; self.mi_cols = f->mi_cols; self.mi_rows = f->mi_rows;
    self.bit_depth = s->bit_depth; self.subx = s->subx; self.suby = s->suby;
    memcpy(self.gm, p->gm.gm_params, sizeof self.gm); memcpy(self.lf_ref, p->lf.loop_filter_ref_deltas, 8); memcpy(self.lf_mode, p->lf.loop_filter_mode_deltas, 2);
    memcpy(self.seg_en, f->seg_en, 8); memcpy(self.seg_data, f->seg_data, sizeof f->seg_data);
    self.fg = p->fg; self.fg_valid = s->film_grain_present && (f->show_frame || f->showable) && p->apply_grain;
    if (!self.fg_valid) memset(&self.fg, 0, sizeof self.fg);
    for (int i = 0; i < 8; i++) if (refresh & (1 << i)) d->ref[i] = self;
    return 0;
}

/* ------------------------------------------------------------------ OBU layer */

static int leb128(const uint8_t *d, size_t n, size_t *len, uint64_t *v)
{
    *v = 0;
    for (size_t i = 0; i < 8 && i < n; i++) { *v |= (uint64_t)(d[i] & 0x7f) << (7 * i); if (!(d[i] & 0x80)) { *len = i + 1; return 0; } }
    return -1;
}


/* tile_group_obu: the tiles of one OBU (or of the tail of an OBU_FRAME). base = offset of data inside the frame's byte range. */
static int tile_group(nvg_av1_dec *d, nvg_av1_pic *p, const uint8_t *data, size_t n, size_t base, nvg_trace_fn tr, void *tctx)
{
    nvg_br tb; nvg_br_init(&tb, data, n); tb.trace = tr; tb.tctx = tctx;
    int ntiles = d->ntiles, start = 0, end = ntiles - 1;
    if (ntiles > NVG_AV1_MAX_TILES) return NVG_AV1_UNSUPPORTED;
    if (ntiles > 1 && nvg_u(&tb, "tile_start_and_end_present_flag", 1)) {
        int bits = d->tile_cols_log2 + d->tile_rows_log2;
        start = (int)nvg_u(&tb, "tg_start", bits); end = (int)nvg_u(&tb, "tg_end", bits);
    }
    while (tb.pos & 7) nvg_u(&tb, "byte_alignment", 1);
    if (tb.err || start != d->cur_tile || end < start || end >= ntiles) return NVG_AV1_BAD;
    size_t pos = tb.pos >> 3, left = n - pos;
    for (int t = start; t <= end; t++) {
        size_t tsz;
        if (t == end) tsz = left;
        else {
            if (left < (size_t)d->tile_size_bytes) return NVG_AV1_BAD;
            tsz = 0; for (int k = 0; k < d->tile_size_bytes; k++) tsz |= (size_t)data[pos + (size_t)k] << (8 * k);
            tsz += 1; pos += (size_t)d->tile_size_bytes; left -= (size_t)d->tile_size_bytes;
        }
        if (tsz > left) return NVG_AV1_BAD;
        p->tile_off[t] = (uint32_t)(base + pos); p->tile_size[t] = (uint32_t)tsz;
        pos += tsz; left -= tsz;
    }
    p->ntiles = (uint32_t)ntiles; d->cur_tile = end + 1;
    if (d->cur_tile == ntiles) { p->complete = 1; d->seen_frame_header = 0; d->open_pic = 0; }
    return 0;
}

int nvg_av1_parse_seq_obus(nvg_av1_dec *d, const uint8_t *obus, size_t n, nvg_trace_fn tr, void *tctx)
{
    nvg_av1_tu *tu = calloc(1, sizeof *tu);
    if (!tu) return NVG_AV1_BAD;
    int rc = nvg_av1_parse_tu(d, obus, n, tu, tr, tctx);
    free(tu);
    return rc == 0 && d->seq.valid ? 0 : rc ? rc : -1;
}

int nvg_av1_parse_tu(nvg_av1_dec *d, const uint8_t *data, size_t n, nvg_av1_tu *tu, nvg_trace_fn tr, void *tctx)
{
    size_t o = 0;
    tu->npics = 0; tu->seq_new = 0;
    nvg_av1_pic *cur = NULL;
    size_t cur_start = 0;
    while (o < n) {
        size_t obu_start = o;
        uint8_t hb = data[o++];
        int type = (hb >> 3) & 15, ext = (hb >> 2) & 1, has_size = (hb >> 1) & 1;
        if (hb & 0x80) return NVG_AV1_BAD;
        d->temporal_id = d->spatial_id = 0;
        if (ext) { if (o >= n) return NVG_AV1_BAD; d->temporal_id = data[o] >> 5; d->spatial_id = (data[o] >> 3) & 3; o++; }
        uint64_t sz;
        if (has_size) { size_t l; if (leb128(data + o, n - o, &l, &sz)) return NVG_AV1_BAD; o += l; }
        else sz = n - o;
        if (sz > n - o) return NVG_AV1_BAD;
        const uint8_t *pl = data + o; size_t pn = (size_t)sz; size_t pl_off = o;
        o += pn;
        if (type != OBU_SEQ && type != OBU_TD && d->seq.valid && d->seq.op_idc && ext) {
            int in_t = (d->seq.op_idc >> d->temporal_id) & 1, in_s = (d->seq.op_idc >> (d->spatial_id + 8)) & 1;
            if (!in_t || !in_s) continue;
        }
        nvg_br b; nvg_br_init(&b, pl, pn); b.trace = tr; b.tctx = tctx;
        switch (type) {
        case OBU_SEQ: {
            nvg_av1_seq s; int rc = parse_seq(&b, &s);
            if (rc) return rc;
            if (pn <= sizeof s.raw) { memcpy(s.raw, pl, pn); s.raw_len = pn; }
            if (!d->seq.valid || d->seq.raw_len != s.raw_len || memcmp(d->seq.raw, s.raw, s.raw_len)) tu->seq_new = 1;
            d->seq = s; nvg_av1_seq_fix(&d->seq);
            break;
        }
        case OBU_TD: d->seen_frame_header = 0; d->open_pic = 0; break;
        case OBU_FRAME_HDR: case OBU_REDUNDANT_HDR: case OBU_FRAME: {
            if (d->seen_frame_header) {
                if (type == OBU_FRAME) return NVG_AV1_BAD;
                break;                                      /* frame_header_copy */
            }
            if (tu->npics >= NVG_AV1_MAX_PICS) return NVG_AV1_UNSUPPORTED;
            nvg_av1_pic *p = &tu->pic[tu->npics];
            int rc = frame_header(d, &b, p);
            if (rc) return rc;
            nvg_av1_pic_fix(p);
            tu->npics++;
            if (p->show_existing) { d->seen_frame_header = 0; break; }
            d->seen_frame_header = 1; d->open_pic = 1; d->cur_tile = 0;
            cur = p; cur_start = obu_start; p->range_off = obu_start; p->ntiles = 0;
            if (type == OBU_FRAME) {
                while (b.pos & 7) nvg_u(&b, "byte_alignment", 1);
                size_t hdr_bytes = b.pos >> 3;
                int rc2 = tile_group(d, p, pl + hdr_bytes, pn - hdr_bytes, pl_off + hdr_bytes - cur_start, tr, tctx);
                if (rc2) return rc2;
                p->range_len = o - cur_start;
                if (p->complete) cur = NULL;
            }
            break;
        }
        case OBU_TILE_GROUP: {
            if (!cur || !d->open_pic) return NVG_AV1_BAD;
            int rc2 = tile_group(d, cur, pl, pn, pl_off - cur_start, tr, tctx);
            if (rc2) return rc2;
            cur->range_len = o - cur_start;
            if (cur->complete) cur = NULL;
            break;
        }
        case OBU_TILE_LIST: return NVG_AV1_UNSUPPORTED;
        default: break;                                    /* metadata, padding, reserved */
        }
    }
    if (d->open_pic && cur) return NVG_AV1_BAD;           /* a frame whose tile groups did not all arrive */
    return 0;
}
