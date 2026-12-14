#include "nvg_dpb.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

void nvg_dpb_init(nvg_dpb *d, int max_frames, int num_reorder, int max_latency_plus1)
{
    memset(d, 0, sizeof *d);
    if (max_frames < 1) max_frames = 1;
    if (max_frames > 16) max_frames = 16;
    d->max_frames = max_frames; d->num_reorder = num_reorder; d->max_latency_plus1 = max_latency_plus1;
    d->nslots = max_frames + 2;
    if (d->nslots > NVG_DPB_MAX_SLOTS) d->nslots = NVG_DPB_MAX_SLOTS;
    d->max_lt_idx = -1; d->first_pic = 1;
    for (int i = 0; i < NVG_DPB_MAX_SLOTS; i++) d->pic[i].slot = i;
}

int nvg_dpb_hold(nvg_dpb *d, int slot, int delta)
{
    if (slot < 0 || slot >= NVG_DPB_MAX_SLOTS) return NVG_DPB_BAD;
    d->pic[slot].held += delta;
    if (delta > 0) d->pic[slot].in_use = 1;               /* bump() freed it: the application still has to read it */
    if (d->pic[slot].held < 0) { d->pic[slot].held = 0; return NVG_DPB_BAD; }
    if (!d->pic[slot].is_ref && !d->pic[slot].needs_output && !d->pic[slot].held) d->pic[slot].in_use = 0;
    return 0;
}

static void release_if_free(nvg_pic *p) { if (!p->is_ref && !p->needs_output && !p->held) p->in_use = 0; }

/* a free slot that is not among the pictures this call hands out: the caller reads those after the next decode was submitted */
static int alloc_slot(const nvg_dpb *d, const nvg_out *out, int nout)
{
    for (int i = 0; i < d->nslots; i++) {
        int leaving = 0;
        for (int k = 0; k < nout; k++) leaving |= out[k].slot == i;
        if (!d->pic[i].in_use && !leaving) return i;
    }
    return -1;
}

/* pictures of the DPB (C.4): references and pictures waiting for output, not the ones only the application holds */
static int count_used(const nvg_dpb *d)
{
    int n = 0;
    for (int i = 0; i < d->nslots; i++) if (d->pic[i].in_use && (d->pic[i].is_ref || d->pic[i].needs_output)) n++;
    return n;
}

static int count_waiting(const nvg_dpb *d)
{
    int n = 0;
    for (int i = 0; i < d->nslots; i++) if (d->pic[i].in_use && d->pic[i].needs_output) n++;
    return n;
}

static int pic_poc(const nvg_pic *p) { return p->poc[0] < p->poc[1] ? p->poc[0] : p->poc[1]; }

/* outputs the waiting picture with the smallest POC; returns its slot or -1 */
static int bump(nvg_dpb *d, nvg_out *out, int *nout)
{
    int best = -1;
    for (int i = 0; i < d->nslots; i++) {
        nvg_pic *p = &d->pic[i];
        if (p->in_use && p->needs_output && (best < 0 || pic_poc(p) < pic_poc(&d->pic[best]))) best = i;
    }
    if (best < 0) return -1;
    nvg_pic *p = &d->pic[best];
    if (*nout < NVG_DPB_MAX_OUT) { out[*nout].slot = best; out[*nout].poc = pic_poc(p); out[*nout].user = p->user; (*nout)++; }
    p->needs_output = 0;
    release_if_free(p);
    return best;
}

int nvg_dpb_drain(nvg_dpb *d, nvg_out *out, int *nout)
{
    *nout = 0;
    while (bump(d, out, nout) >= 0) {}
    return 0;
}

int nvg_dpb_flush(nvg_dpb *d, nvg_out *out, int *nout)
{
    *nout = 0;
    while (bump(d, out, nout) >= 0) {}
    for (int i = 0; i < d->nslots; i++) { d->pic[i].is_ref = 0; d->pic[i].long_term = 0; release_if_free(&d->pic[i]); }
    d->started = 0; d->first_pic = 1;
    return 0;
}

/* ---------------------------------------------------------------- H.264 */

static void h264_wrap(nvg_dpb *d, uint32_t cur_frame_num)
{
    for (int i = 0; i < d->nslots; i++) {
        nvg_pic *p = &d->pic[i];
        if (!p->in_use || !p->is_ref || p->long_term) continue;
        p->frame_num_wrap = (int32_t)p->frame_num - (p->frame_num > cur_frame_num ? (int32_t)d->max_frame_num : 0);
    }
}

static void h264_sliding(nvg_dpb *d, const nvg_h264_sps *sps)
{
    int nshort = 0, nlong = 0;
    for (int i = 0; i < d->nslots; i++) {
        nvg_pic *p = &d->pic[i];
        if (!p->in_use || !p->is_ref) continue;
        if (p->long_term) nlong++; else nshort++;
    }
    int maxref = sps->std.max_num_ref_frames ? sps->std.max_num_ref_frames : 1;
    while (nshort + nlong >= maxref && nshort > 0) {
        int best = -1;
        for (int i = 0; i < d->nslots; i++) {
            nvg_pic *p = &d->pic[i];
            if (!p->in_use || !p->is_ref || p->long_term) continue;
            if (best < 0 || p->frame_num_wrap < d->pic[best].frame_num_wrap) best = i;
        }
        d->pic[best].is_ref = 0; release_if_free(&d->pic[best]); nshort--;
    }
}

static void h264_poc(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_slice *sl, int32_t poc[2])
{
    const StdVideoH264SequenceParameterSet *s = &sps->std;
    int32_t top = 0, bot = 0;
    uint32_t fno = d->prev_frame_num_offset;
    if (s->pic_order_cnt_type == 0) {
        int32_t pm = d->prev_poc_msb, pl = d->prev_poc_lsb;
        if (sl->idr) { pm = 0; pl = 0; }
        int32_t max = 1 << (s->log2_max_pic_order_cnt_lsb_minus4 + 4), lsb = (int32_t)sl->poc_lsb, msb;
        if (lsb < pl && (pl - lsb) >= max / 2) msb = pm + max;
        else if (lsb > pl && (lsb - pl) > max / 2) msb = pm - max;
        else msb = pm;
        top = msb + lsb; bot = top + sl->delta_poc_bottom;
        if (sl->nal_ref_idc) { d->prev_poc_msb = msb; d->prev_poc_lsb = lsb; }
    } else {
        if (sl->idr) fno = 0;
        else if (d->prev_frame_num > sl->frame_num) fno = d->prev_frame_num_offset + d->max_frame_num;
        else fno = d->prev_frame_num_offset;
        if (s->pic_order_cnt_type == 1) {
            int n = s->num_ref_frames_in_pic_order_cnt_cycle;
            int32_t abs = n ? (int32_t)(fno + sl->frame_num) : 0;
            if (!sl->nal_ref_idc && abs > 0) abs--;
            int32_t expected = 0;
            if (abs > 0) {
                int32_t cyc = (abs - 1) / n, in = (abs - 1) % n, delta_cycle = 0;
                for (int i = 0; i < n; i++) delta_cycle += sps->offset_for_ref_frame[i];
                expected = cyc * delta_cycle;
                for (int i = 0; i <= in; i++) expected += sps->offset_for_ref_frame[i];
            }
            if (!sl->nal_ref_idc) expected += s->offset_for_non_ref_pic;
            top = expected + sl->delta_poc[0];
            bot = top + s->offset_for_top_to_bottom_field + sl->delta_poc[1];
        } else {
            int32_t t = sl->idr ? 0 : sl->nal_ref_idc ? 2 * (int32_t)(fno + sl->frame_num) : 2 * (int32_t)(fno + sl->frame_num) - 1;
            top = bot = t;
        }
        d->prev_frame_num_offset = fno;
    }
    poc[0] = top; poc[1] = bot;
}

/* inserts "non-existing" frames for a gap in frame_num (8.2.5.2) */
static int h264_gap(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_slice *sl, nvg_out *out, int *nout)
{
    uint32_t expect = (d->prev_ref_frame_num + 1) % d->max_frame_num;
    int guard = 0;
    while (expect != sl->frame_num && guard++ < 16) {
        h264_wrap(d, expect);
        h264_sliding(d, sps);
        int s = alloc_slot(d, out, *nout);
        while (s < 0) { if (bump(d, out, nout) < 0) return NVG_DPB_FULL; s = alloc_slot(d, out, *nout); }
        nvg_pic *p = &d->pic[s];
        memset(&p->poc, 0, sizeof p->poc);
        p->in_use = 1; p->is_ref = 1; p->long_term = 0; p->non_existing = 1; p->needs_output = 0; p->held = 0; p->frame_num = expect; p->frame_num_wrap = expect; p->user = 0;
        d->prev_ref_frame_num = expect; d->prev_frame_num = expect;
        expect = (expect + 1) % d->max_frame_num;
    }
    return 0;
}

int nvg_h264_dpb_begin(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_pps *pps, const nvg_h264_slice *sl, uint64_t user, nvg_cur *cur, nvg_out *out, int *nout)
{
    (void)pps;
    *nout = 0; memset(cur, 0, sizeof *cur);
    if (sl->field_pic) return NVG_DPB_BAD;               /* field pictures: refused by the picture layer */
    d->max_frame_num = 1u << (sps->std.log2_max_frame_num_minus4 + 4);
    if (sl->idr) {
        /* all earlier pictures are output (no_output_of_prior_pics is not honoured: dropping frames is worse than showing them) */
        while (bump(d, out, nout) >= 0) {}
        for (int i = 0; i < d->nslots; i++) { d->pic[i].is_ref = 0; d->pic[i].long_term = 0; release_if_free(&d->pic[i]); }
        d->prev_ref_frame_num = 0; d->prev_frame_num = 0; d->prev_frame_num_offset = 0; d->max_lt_idx = -1;
    } else if (d->started && sl->frame_num != d->prev_ref_frame_num && sl->frame_num != (d->prev_ref_frame_num + 1) % d->max_frame_num) {
        int rc = h264_gap(d, sps, sl, out, nout);
        if (rc) return rc;
    }
    d->started = 1;
    h264_poc(d, sps, sl, cur->poc);
    cur->frame_num = sl->frame_num; cur->idr = sl->idr; cur->is_ref = sl->nal_ref_idc != 0; cur->user = user;
    h264_wrap(d, sl->frame_num);
    /* the pictures the slices may reference: every picture marked as reference, short and long term */
    for (int i = 0; i < d->nslots && cur->nrefs < NVG_DPB_MAX_REFS; i++) {
        nvg_pic *p = &d->pic[i];
        if (!p->in_use || !p->is_ref) continue;
        nvg_ref *r = &cur->refs[cur->nrefs++];
        r->slot = i; r->frame_num = p->frame_num; r->poc[0] = p->poc[0]; r->poc[1] = p->poc[1]; r->long_term = p->long_term; r->lt_idx = p->lt_idx; r->non_existing = p->non_existing;
    }
    int s = alloc_slot(d, out, *nout);
    while (s < 0) { if (bump(d, out, nout) < 0) return NVG_DPB_FULL; s = alloc_slot(d, out, *nout); }
    cur->slot = s;
    d->pic[s].in_use = 1; d->pic[s].is_ref = 0; d->pic[s].needs_output = 0; d->pic[s].held = 0;   /* reserved: marked at end_picture */
    return 0;
}

int nvg_h264_dpb_end(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_slice *sl, const nvg_cur *cur, nvg_out *out, int *nout)
{
    *nout = 0;
    /* the current picture is not in the DPB's reference set yet: marking works on the earlier ones, then it is stored */
    nvg_pic *c = &d->pic[cur->slot];
    int mmco5 = 0, cur_long = -1;
    c->in_use = 0;                                         /* so that the marking below does not see the picture being decoded */
    if (sl->nal_ref_idc) {
        if (sl->idr) {
            if (sl->long_term_reference) { cur_long = 0; d->max_lt_idx = 0; } else d->max_lt_idx = -1;
        } else if (!sl->adaptive_marking) {
            h264_sliding(d, sps);
        } else {
            for (int k = 0; k < sl->num_mmco; k++) {
                const nvg_h264_mmco *m = &sl->mmco[k];
                uint32_t picnum_cur = cur->frame_num;
                switch (m->op) {
                case 1: {  /* unmark a short-term picture */
                    int32_t pn = (int32_t)picnum_cur - (int32_t)(m->a + 1);
                    for (int i = 0; i < d->nslots; i++) {
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && !p->long_term && (int32_t)p->frame_num_wrap == pn) { p->is_ref = 0; release_if_free(p); }
                    }
                    break; }
                case 2:    /* unmark a long-term picture */
                    for (int i = 0; i < d->nslots; i++) {
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && p->long_term && p->lt_idx == (int)m->a) { p->is_ref = 0; p->long_term = 0; release_if_free(p); }
                    }
                    break;
                case 3: {  /* short-term to long-term */
                    int32_t pn = (int32_t)picnum_cur - (int32_t)(m->a + 1);
                    for (int i = 0; i < d->nslots; i++) {   /* free the index first */
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && p->long_term && p->lt_idx == (int)m->b) { p->is_ref = 0; p->long_term = 0; release_if_free(p); }
                    }
                    for (int i = 0; i < d->nslots; i++) {
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && !p->long_term && (int32_t)p->frame_num_wrap == pn) { p->long_term = 1; p->lt_idx = (int)m->b; }
                    }
                    break; }
                case 4:
                    d->max_lt_idx = (int)m->a - 1;
                    for (int i = 0; i < d->nslots; i++) {
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && p->long_term && p->lt_idx > d->max_lt_idx) { p->is_ref = 0; p->long_term = 0; release_if_free(p); }
                    }
                    break;
                case 5:
                    for (int i = 0; i < d->nslots; i++) { nvg_pic *p = &d->pic[i]; if (p->in_use && p->is_ref) { p->is_ref = 0; p->long_term = 0; release_if_free(p); } }
                    d->max_lt_idx = -1; mmco5 = 1;
                    break;
                case 6:
                    for (int i = 0; i < d->nslots; i++) {
                        nvg_pic *p = &d->pic[i];
                        if (p->in_use && p->is_ref && p->long_term && p->lt_idx == (int)m->b) { p->is_ref = 0; p->long_term = 0; release_if_free(p); }
                    }
                    cur_long = (int)m->b;
                    break;
                default: break;
                }
            }
        }
    }
    c->in_use = 1;
    c->poc[0] = cur->poc[0]; c->poc[1] = cur->poc[1]; c->frame_num = cur->frame_num; c->frame_num_wrap = cur->frame_num;
    c->idr = cur->idr; c->non_existing = 0; c->held = c->held; c->user = cur->user;
    c->is_ref = cur->is_ref; c->long_term = cur_long >= 0; c->lt_idx = cur_long >= 0 ? cur_long : 0;
    if (mmco5) {
        /* 8.2.1: the picture's POC restarts at zero, everything earlier is output first */
        int32_t t = c->poc[0] < c->poc[1] ? c->poc[0] : c->poc[1];
        c->poc[0] -= t; c->poc[1] -= t; c->frame_num = 0; c->frame_num_wrap = 0;
        c->in_use = 0;
        while (bump(d, out, nout) >= 0) {}
        c->in_use = 1;
        d->prev_poc_msb = 0; d->prev_poc_lsb = c->poc[0]; d->prev_frame_num = 0; d->prev_frame_num_offset = 0;
    }
    if (cur->is_ref) { d->prev_ref_frame_num = c->frame_num; }
    d->prev_frame_num = c->frame_num;
    c->needs_output = 1;
    /* bumping: more waiting pictures than the reorder depth, or no room left for the next picture */
    while (count_waiting(d) > d->num_reorder) if (bump(d, out, nout) < 0) break;
    while (count_used(d) > d->max_frames && count_waiting(d) > 0) if (bump(d, out, nout) < 0) break;
    release_if_free(c);
    return 0;
}

/* ---- the initial P list across a frame_num wrap */

static int fn_wrap(const nvg_ref *r, uint32_t cur, int max) { return (int)r->frame_num - (r->frame_num > cur ? max : 0); }

/* RefPicList0 of a P slice of a frame (8.2.4.2.1, 8.2.4.3) as indexes into cur->refs, -1 = no picture.
 * raw: with the initial order the decoder uses, by FrameNum */
static void p_list0(const nvg_h264_slice *sl, const nvg_cur *cur, int max, int raw, int list[33])
{
    int na = sl->num_ref_idx_active[0], n = 0, init[NVG_DPB_MAX_REFS];
    for (int i = 0; i < cur->nrefs; i++) {
        const nvg_ref *r = &cur->refs[i];
        int k = n++;
        for (; k > 0; k--) {                           /* short-term by descending PicNum, then long-term by ascending index */
            const nvg_ref *q = &cur->refs[init[k - 1]];
            int before = r->long_term != q->long_term ? !r->long_term : r->long_term ? r->lt_idx < q->lt_idx
                       : raw ? r->frame_num > q->frame_num : fn_wrap(r, cur->frame_num, max) > fn_wrap(q, cur->frame_num, max);
            if (!before) break;
            init[k] = init[k - 1];
        }
        init[k] = i;
    }
    for (int i = 0; i < 33; i++) list[i] = i < na && i < n ? init[i] : -1;
    int pred = (int)cur->frame_num, at = 0;
    for (int c = 0; c < sl->num_l0_mod && at < na; c++) {
        int idc = sl->l0_mod[c].idc, want = -1;
        uint32_t v = sl->l0_mod[c].v;
        if (idc < 2) {
            int d = (int)((v + 1) % (uint32_t)max);
            pred = (pred + (idc ? d : max - d)) % max;                  /* picNumLXNoWrap, which is the picture's FrameNum */
        } else if (idc != 2) continue;
        for (int i = 0; i < cur->nrefs; i++) {
            const nvg_ref *r = &cur->refs[i];
            if (idc == 2 ? r->long_term && (uint32_t)r->lt_idx == v : !r->long_term && r->frame_num == (uint32_t)pred) want = i;
        }
        if (want < 0) continue;
        for (int i = na; i > at; i--) list[i] = list[i - 1];
        list[at++] = want;
        int o = at;
        for (int i = at; i <= na; i++) if (list[i] != want) list[o++] = list[i];
        for (; o < 33; o++) list[o] = -1;
        list[na] = -1;
    }
}

typedef struct { uint8_t *d; size_t pos; } bitw;
static void w_bit(bitw *w, int v) { if (!(w->pos & 7)) w->d[w->pos >> 3] = 0; w->d[w->pos >> 3] |= (uint8_t)((v & 1) << (7 - (w->pos & 7))); w->pos++; }
static void w_ue(bitw *w, uint32_t v) { int len = 0; v++; while (v >> len > 1) len++; for (int i = 0; i < len; i++) w_bit(w, 0); for (int i = len; i >= 0; i--) w_bit(w, (int)(v >> i)); }
static void w_copy(bitw *w, const uint8_t *s, size_t from, size_t to) { for (; from < to; from++) w_bit(w, s[from >> 3] >> (7 - (from & 7))); }

int nvg_h264_fix_list0(const nvg_h264_sps *sps, int cabac, const nvg_h264_slice *sl, const nvg_cur *cur, const uint8_t *nal, size_t n, uint8_t **out, size_t *outn)
{
    if (sl->slice_type != 0 || sl->field_pic) return 0;
    int max = 1 << (sps->std.log2_max_frame_num_minus4 + 4), straddle = 0, good[33], raw[33];
    for (int i = 0; i < cur->nrefs; i++) {
        if (cur->refs[i].non_existing) return 0;       /* a command may not name such a picture */
        straddle |= !cur->refs[i].long_term && cur->refs[i].frame_num > cur->frame_num;
    }
    if (!straddle) return 0;
    p_list0(sl, cur, max, 0, good); p_list0(sl, cur, max, 1, raw);
    if (!memcmp(good, raw, sizeof good)) return 0;

    uint8_t *src = malloc(n), *rb = malloc(n + 512), *dst = malloc((n + 512) * 3 / 2 + 2);
    if (!src || !rb || !dst) { free(src); free(rb); free(dst); return -1; }
    size_t sn = nvg_unescape(nal, n, src), last = sn * 8;
    while (last > 0 && !((src[(last - 1) >> 3] >> (7 - ((last - 1) & 7))) & 1)) last--;           /* one past rbsp_stop_one_bit */
    if (sl->header_end >= last) { free(src); free(rb); free(dst); return -1; }
    bitw w = { rb, 0 };
    w_copy(&w, src, 0, sl->l0_mod_pos);
    w_bit(&w, 1);
    int pred = (int)cur->frame_num;
    for (int i = 0; i < sl->num_ref_idx_active[0] && good[i] >= 0; i++) {
        const nvg_ref *r = &cur->refs[good[i]];
        if (r->long_term) { w_ue(&w, 2); w_ue(&w, (uint32_t)r->lt_idx); continue; }
        int num = fn_wrap(r, cur->frame_num, max), d = num - pred;
        w_ue(&w, d > 0); w_ue(&w, (uint32_t)((d > 0 ? d : d < 0 ? -d : max) - 1));
        pred = num;
    }
    w_ue(&w, 3);
    w_copy(&w, src, sl->l0_mod_end, sl->header_end);
    size_t rn;
    if (cabac) {                                       /* slice data starts at a byte boundary, after cabac_alignment_one_bits */
        while (w.pos & 7) w_bit(&w, 1);
        size_t from = (sl->header_end + 7) >> 3;
        memcpy(rb + (w.pos >> 3), src + from, sn - from); rn = (w.pos >> 3) + sn - from;
    } else {
        w_copy(&w, src, sl->header_end, last);
        while (w.pos & 7) w_bit(&w, 0);
        rn = w.pos >> 3;
    }
    size_t o = 0; int z = 0;
    for (size_t i = 0; i < rn; i++) {
        if (z >= 2 && rb[i] <= 3) { dst[o++] = 3; z = 0; }
        dst[o++] = rb[i]; z = rb[i] ? 0 : z + 1;
    }
    if (o && !dst[o - 1]) dst[o++] = 3;
    free(src); free(rb);
    *out = dst; *outn = o;
    return 1;
}

/* ---------------------------------------------------------------- HEVC */

static int find_poc(const nvg_dpb *d, int32_t poc, int32_t mask, int need_ref)
{
    for (int i = 0; i < d->nslots; i++) {
        const nvg_pic *p = &d->pic[i];
        if (p->in_use && (!need_ref || p->is_ref) && (p->poc[0] & mask) == (poc & mask)) return i;
    }
    return -1;
}

int nvg_hevc_dpb_begin(nvg_dpb *d, const nvg_hevc_sps *sps, const nvg_hevc_slice *sl, uint64_t user, nvg_cur *cur, nvg_out *out, int *nout)
{
    *nout = 0; memset(cur, 0, sizeof *cur);
    memset(cur->st_before, 0xff, sizeof cur->st_before); memset(cur->st_after, 0xff, sizeof cur->st_after); memset(cur->lt_curr, 0xff, sizeof cur->lt_curr);
    d->log2_max_poc_lsb = sps->log2_max_poc_lsb;
    int irap = sl->irap, idr = sl->idr, bla = sl->nal_unit_type >= 16 && sl->nal_unit_type <= 18;
    int cra = sl->nal_unit_type == 21;
    int no_rasl_out = 0;
    if (irap) { no_rasl_out = idr || bla || d->first_pic; d->no_rasl_output = no_rasl_out; }
    /* RASL pictures after a CRA/BLA with NoRaslOutputFlag are not decodable: skipped */
    if ((sl->nal_unit_type == 8 || sl->nal_unit_type == 9) && d->no_rasl_output) { cur->skip = 1; cur->slot = -1; return 0; }
    /* POC (8.3.1) */
    int32_t max = 1 << sps->log2_max_poc_lsb, msb;
    int32_t lsb = (int32_t)sl->poc_lsb;
    if (irap && no_rasl_out) msb = 0;
    else {
        int32_t pl = d->prev_tid0_poc & (max - 1), pm = d->prev_tid0_poc - pl;
        if (lsb < pl && (pl - lsb) >= max / 2) msb = pm + max;
        else if (lsb > pl && (lsb - pl) > max / 2) msb = pm - max;
        else msb = pm;
    }
    int32_t poc = idr ? 0 : msb + lsb;
    cur->poc[0] = cur->poc[1] = poc;
    /* sub-layer non-reference / RASL / RADL pictures do not update prevTid0Pic */
    int nt = sl->nal_unit_type;
    int slnr = nt <= 14 && (nt % 2 == 0);
    if (sl->temporal_id == 0 && !(nt >= 6 && nt <= 9) && !slnr) d->prev_tid0_poc = poc;
    /* output of earlier pictures at an IRAP with NoRaslOutputFlag (C.5.2.2): all of them go out */
    if (irap && no_rasl_out && !d->first_pic) {
        while (bump(d, out, nout) >= 0) {}
        for (int i = 0; i < d->nslots; i++) { d->pic[i].is_ref = 0; d->pic[i].long_term = 0; release_if_free(&d->pic[i]); }
    }
    /* RPS (8.3.2) */
    if (!idr) {
        int32_t before[16], after[16], foll[32], lt_curr[32], lt_foll[32]; int nb = 0, na = 0, nf = 0, nlc = 0, nlf = 0;
        uint8_t lt_msb[32], lf_msb[32];
        const nvg_hevc_rps *r = &sl->rps;
        for (int i = 0; i < r->num_neg; i++) { int32_t p = poc + r->delta_poc_s0[i]; if (r->used_s0[i]) before[nb++] = p; else foll[nf++] = p; }
        for (int i = 0; i < r->num_pos; i++) { int32_t p = poc + r->delta_poc_s1[i]; if (r->used_s1[i]) after[na++] = p; else foll[nf++] = p; }
        for (int i = 0; i < sl->num_lt; i++) {
            int32_t p = sl->lt_poc[i];
            if (sl->lt_msb_present[i]) p += poc - (int32_t)sl->lt_msb_cycle[i] * max - (poc & (max - 1));
            if (sl->lt_used[i]) { lt_curr[nlc] = p; lt_msb[nlc++] = sl->lt_msb_present[i]; }
            else { lt_foll[nlf] = p; lf_msb[nlf++] = sl->lt_msb_present[i]; }
        }
        uint8_t keep[NVG_DPB_MAX_SLOTS] = {0};
        for (int i = 0; i < nlc; i++) {
            int s = find_poc(d, lt_curr[i], lt_msb[i] ? -1 : (max - 1), 1);
            if (s < 0) { cur->missing_refs++; continue; }
            keep[s] = 1; d->pic[s].long_term = 1;
            if (i < 8) cur->lt_curr[i] = (uint8_t)s;
        }
        for (int i = 0; i < nlf; i++) {
            int s = find_poc(d, lt_foll[i], lf_msb[i] ? -1 : (max - 1), 1);
            if (s >= 0) { keep[s] = 1; d->pic[s].long_term = 1; }
        }
        for (int i = 0; i < nb; i++) {
            int s = find_poc(d, before[i], -1, 1);
            if (s < 0 || d->pic[s].long_term) { cur->missing_refs++; continue; }
            keep[s] = 1; if (i < 8) cur->st_before[i] = (uint8_t)s;
        }
        for (int i = 0; i < na; i++) {
            int s = find_poc(d, after[i], -1, 1);
            if (s < 0 || d->pic[s].long_term) { cur->missing_refs++; continue; }
            keep[s] = 1; if (i < 8) cur->st_after[i] = (uint8_t)s;
        }
        for (int i = 0; i < nf; i++) { int s = find_poc(d, foll[i], -1, 1); if (s >= 0 && !d->pic[s].long_term) keep[s] = 1; }
        for (int i = 0; i < d->nslots; i++) {
            nvg_pic *p = &d->pic[i];
            if (p->in_use && p->is_ref && !keep[i]) { p->is_ref = 0; p->long_term = 0; release_if_free(p); }
        }
    } else {
        for (int i = 0; i < d->nslots; i++) { d->pic[i].is_ref = 0; d->pic[i].long_term = 0; release_if_free(&d->pic[i]); }
    }
    (void)cra;
    for (int i = 0; i < d->nslots && cur->nrefs < NVG_DPB_MAX_REFS; i++) {
        const nvg_pic *p = &d->pic[i];
        if (!p->in_use || !p->is_ref) continue;
        nvg_ref *rf = &cur->refs[cur->nrefs++];
        rf->slot = i; rf->poc[0] = p->poc[0]; rf->poc[1] = p->poc[0]; rf->long_term = p->long_term;
    }
    /* make room (C.5.2.2): bump while the DPB is full or reordering demands it */
    while (count_waiting(d) > d->num_reorder) if (bump(d, out, nout) < 0) break;
    while (count_used(d) >= d->max_frames && count_waiting(d) > 0) if (bump(d, out, nout) < 0) break;
    int s = alloc_slot(d, out, *nout);
    while (s < 0) { if (bump(d, out, nout) < 0) return NVG_DPB_FULL; s = alloc_slot(d, out, *nout); }
    cur->slot = s; cur->idr = idr; cur->is_ref = 1; cur->user = user;
    d->pic[s].in_use = 1; d->pic[s].is_ref = 0; d->pic[s].needs_output = 0; d->pic[s].held = 0;
    d->first_pic = 0;
    return 0;
}

int nvg_hevc_dpb_end(nvg_dpb *d, const nvg_hevc_sps *sps, const nvg_hevc_slice *sl, const nvg_cur *cur, nvg_out *out, int *nout)
{
    (void)sps;
    *nout = 0;
    if (cur->skip) return 0;
    nvg_pic *c = &d->pic[cur->slot];
    c->poc[0] = c->poc[1] = cur->poc[0]; c->is_ref = 1; c->long_term = 0; c->user = cur->user; c->idr = cur->idr;
    c->needs_output = sl->pic_output_flag && !((sl->nal_unit_type == 8 || sl->nal_unit_type == 9) && d->no_rasl_output);
    /* sps_max_latency_increase is not applied: it only makes output earlier, never changes its order */
    while (count_waiting(d) > d->num_reorder) if (bump(d, out, nout) < 0) break;
    release_if_free(c);
    return 0;
}
