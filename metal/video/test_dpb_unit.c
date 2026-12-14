/* Unit tests the real streams cannot reach: HEVC inter-predicted short-term RPS derivation (7.4.8) from a synthetic SPS,
 * H.264 sliding window, MMCO 1-6 and frame_num gaps on hand-built slices. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_dpb.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

typedef struct { uint8_t b[256]; size_t n; } bw;
static void put(bw *w, uint32_t v, int bits) { for (int i = bits - 1; i >= 0; i--) { if (w->n % 8 == 0) w->b[w->n / 8] = 0; w->b[w->n / 8] |= (uint8_t)(((v >> i) & 1u) << (7 - w->n % 8)); w->n++; } }
static void ue(bw *w, uint32_t v) { uint32_t x = v + 1; int len = 0; while ((x >> len) > 1) len++; put(w, 0, len); put(w, x, len + 1); }

static void test_hevc_rps(void)
{
    bw w = {{0}, 0};
    put(&w, 0x42, 8); put(&w, 0x01, 8);                   /* NAL header: SPS, layer 0, tid 0 */
    put(&w, 0, 4); put(&w, 0, 3); put(&w, 1, 1);
    put(&w, 0, 2); put(&w, 0, 1); put(&w, 1, 5); put(&w, 0x60000000u, 32); put(&w, 9, 4); put(&w, 0, 22); put(&w, 0, 22); put(&w, 93, 8);
    ue(&w, 0); ue(&w, 1); ue(&w, 64); ue(&w, 64); put(&w, 0, 1); ue(&w, 0); ue(&w, 0); ue(&w, 4);
    put(&w, 1, 1); ue(&w, 4); ue(&w, 2); ue(&w, 0);
    ue(&w, 0); ue(&w, 3); ue(&w, 0); ue(&w, 3); ue(&w, 0); ue(&w, 0);
    put(&w, 0, 1); put(&w, 0, 1); put(&w, 0, 1); put(&w, 0, 1);   /* scaling, amp, sao, pcm */
    ue(&w, 3);                                                      /* three short-term RPS */
    /* set 0: explicit: negatives -1,-3 (used), positive +1 (used) */
    ue(&w, 2); ue(&w, 1); ue(&w, 0); put(&w, 1, 1); ue(&w, 1); put(&w, 1, 1); ue(&w, 0); put(&w, 1, 1);
    /* set 1: inter from set 0, deltaRps +1; used flags 1,1,1 then j=3: used 0, use_delta 1 */
    put(&w, 1, 1); put(&w, 0, 1); ue(&w, 0);
    put(&w, 1, 1); put(&w, 1, 1); put(&w, 1, 1); put(&w, 0, 1); put(&w, 1, 1);
    /* set 2: inter from set 1 (derived: -2 | +1,+2), deltaRps -1; flags: j0 (-2) used=0 use_delta=1, j1 (+1) used=1, j2 (+2) used=0 use_delta=0, j3 (self) used=1 */
    put(&w, 1, 1); put(&w, 1, 1); ue(&w, 0);
    put(&w, 0, 1); put(&w, 1, 1);  put(&w, 1, 1); put(&w, 0, 1); put(&w, 0, 1); put(&w, 1, 1);
    put(&w, 0, 1); put(&w, 0, 1); put(&w, 0, 1); put(&w, 0, 1); put(&w, 0, 1);  /* lt, tmvp, strong, vui, ext */
    put(&w, 1, 1);
    static nvg_hevc_ps ps; memset(&ps, 0, sizeof ps);
    int rc = nvg_hevc_parse_param_nal(&ps, w.b, (w.n + 7) / 8, NULL, NULL);
    CHECK(rc == 0);
    const nvg_hevc_sps *s = &ps.sps[0];
    CHECK(s->valid && s->std.num_short_term_ref_pic_sets == 3);
    const nvg_hevc_rps *r0 = &s->rps[0], *r1 = &s->rps[1], *r2 = &s->rps[2];
    CHECK(r0->num_neg == 2 && r0->delta_poc_s0[0] == -1 && r0->delta_poc_s0[1] == -3 && r0->num_pos == 1 && r0->delta_poc_s1[0] == 1);
    /* set 1 = deltaRps +1 over set 0: S0 {-2 (used flag 1)}, S1 {+1 (used 0), +2 (used 1)} */
    CHECK(r1->num_neg == 1 && r1->delta_poc_s0[0] == -2 && r1->used_s0[0] == 1);
    CHECK(r1->num_pos == 2 && r1->delta_poc_s1[0] == 1 && r1->used_s1[0] == 0 && r1->delta_poc_s1[1] == 2 && r1->used_s1[1] == 1);
    /* set 2 = deltaRps -1 over set 1: the dropped +2 (use_delta 0); -2-1 = -3 (used 0); self -1 (used 1); +1-1 = 0 is no picture */
    CHECK(r2->num_neg == 2 && r2->delta_poc_s0[0] == -1 && r2->used_s0[0] == 1 && r2->delta_poc_s0[1] == -3 && r2->used_s0[1] == 0);
    CHECK(r2->num_pos == 0);
    CHECK(s->st_rps[1].flags.inter_ref_pic_set_prediction_flag && s->st_rps[1].num_negative_pics == 1 && s->st_rps[1].delta_poc_s0_minus1[0] == 1);
}

static nvg_h264_sps mk_sps(int num_ref, int poc_type)
{
    nvg_h264_sps s; memset(&s, 0, sizeof s);
    s.valid = 1; s.std.max_num_ref_frames = (uint8_t)num_ref; s.std.pic_order_cnt_type = (StdVideoH264PocType)poc_type;
    s.std.log2_max_frame_num_minus4 = 0;               /* MaxFrameNum 16 */
    s.std.flags.frame_mbs_only_flag = 1; s.max_dpb_frames = 4; s.num_reorder_frames = 0;
    return s;
}

static int run_pic(nvg_dpb *d, const nvg_h264_sps *s, nvg_h264_slice *sl, uint64_t user, nvg_cur *cur, int *nout, nvg_out *out)
{
    nvg_h264_pps pps; memset(&pps, 0, sizeof pps);
    int rc = nvg_h264_dpb_begin(d, s, &pps, sl, user, cur, out, nout);
    if (rc) return rc;
    return nvg_h264_dpb_end(d, s, sl, cur, out, nout);
}

static void test_h264(void)
{
    nvg_h264_sps s = mk_sps(2, 2);
    nvg_dpb d; nvg_dpb_init(&d, 4, 0, 0);
    nvg_cur cur; nvg_out out[NVG_DPB_MAX_OUT]; int nout;
    nvg_h264_slice sl; memset(&sl, 0, sizeof sl); sl.nal_ref_idc = 1;
    /* IDR, P1, P2, P3 with two reference frames: the sliding window drops the oldest */
    sl.idr = 1; sl.nal_unit_type = 5; sl.frame_num = 0; CHECK(run_pic(&d, &s, &sl, 100, &cur, &nout, out) == 0);
    sl.idr = 0; sl.nal_unit_type = 1;
    for (uint32_t fn = 1; fn <= 3; fn++) {
        sl.frame_num = fn;
        CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 100 + fn, &cur, out, &nout) == 0);
        CHECK(cur.nrefs == 2 || fn == 1);
        if (fn == 3) CHECK(cur.refs[0].frame_num == 1 && cur.refs[1].frame_num == 2);
        CHECK(cur.poc[0] == 2 * (int)fn);
        CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    }
    /* MMCO: mark frame 3 (diff 0 from the next picture's frame_num 4: picNum 3) as long term index 0, then unmark frame 2 */
    sl.frame_num = 4; sl.adaptive_marking = 1; sl.num_mmco = 2;
    sl.mmco[0].op = 3; sl.mmco[0].a = 0; sl.mmco[0].b = 0;
    sl.mmco[1].op = 1; sl.mmco[1].a = 1;                              /* picNum 4-2 = 2 */
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 104, &cur, out, &nout) == 0);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    sl.frame_num = 5; sl.adaptive_marking = 0; sl.num_mmco = 0;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 105, &cur, out, &nout) == 0);
    int lt = 0, st = 0;
    for (int i = 0; i < cur.nrefs; i++) { if (cur.refs[i].long_term) { lt++; CHECK(cur.refs[i].frame_num == 3); } else { st++; CHECK(cur.refs[i].frame_num == 4); } }
    CHECK(lt == 1 && st == 1);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    /* with 2 reference frames and a long-term one, the sliding window keeps the long-term picture and drops the short-term 4 */
    sl.frame_num = 6;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 106, &cur, out, &nout) == 0);
    lt = st = 0; for (int i = 0; i < cur.nrefs; i++) { if (cur.refs[i].long_term) lt++; else { st++; CHECK(cur.refs[i].frame_num == 5); } }
    CHECK(lt == 1 && st == 1);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    /* MMCO 2 removes the long-term picture */
    sl.frame_num = 7; sl.adaptive_marking = 1; sl.num_mmco = 1; sl.mmco[0].op = 2; sl.mmco[0].a = 0;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 107, &cur, out, &nout) == 0);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    sl.frame_num = 8; sl.adaptive_marking = 0; sl.num_mmco = 0;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 108, &cur, out, &nout) == 0);
    for (int i = 0; i < cur.nrefs; i++) CHECK(!cur.refs[i].long_term);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    /* MMCO 5: everything is unmarked and the picture becomes frame_num 0 / POC 0 */
    sl.frame_num = 9; sl.adaptive_marking = 1; sl.num_mmco = 1; sl.mmco[0].op = 5;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 109, &cur, out, &nout) == 0);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    sl.frame_num = 1; sl.adaptive_marking = 0; sl.num_mmco = 0;                  /* next frame_num after a picture with MMCO 5 is 1 */
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 110, &cur, out, &nout) == 0);
    CHECK(cur.nrefs == 1 && cur.refs[0].frame_num == 0);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
    /* frame_num gap: 2 -> 5 inserts two non-existing frames */
    sl.frame_num = 5;
    CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, 111, &cur, out, &nout) == 0);
    int ne = 0; for (int i = 0; i < cur.nrefs; i++) ne += cur.refs[i].non_existing;
    CHECK(ne == 2 && cur.nrefs == 2);
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
}

/* the window across a frame_num wrap (MaxFrameNum 16): FrameNumWrap is negative, the oldest picture goes first */
static void test_h264_wrap(void)
{
    nvg_h264_sps s = mk_sps(3, 2);
    nvg_dpb d; nvg_dpb_init(&d, 4, 0, 0);
    nvg_cur cur; nvg_out out[NVG_DPB_MAX_OUT]; int nout;
    nvg_h264_slice sl; memset(&sl, 0, sizeof sl); sl.nal_ref_idc = 1;
    sl.idr = 1; sl.nal_unit_type = 5;
    for (int n = 0; n < 40; n++) {
        sl.frame_num = (uint32_t)n % 16;
        CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, (uint64_t)n, &cur, out, &nout) == 0);
        CHECK(cur.nrefs == (n < 3 ? n : 3));
        unsigned seen = 0, want = 0;
        for (int i = 0; i < cur.nrefs; i++) seen |= 1u << cur.refs[i].frame_num;
        for (int k = 1; k <= 3 && k <= n; k++) want |= 1u << ((n - k) % 16);
        CHECK(seen == want);
        CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
        sl.idr = 0; sl.nal_unit_type = 1;
    }
}

/* a picture handed out by begin() is still unread when the next one is decoded: it must not get its slot, nor later while held */
static void test_output_slot(void)
{
    nvg_h264_sps s = mk_sps(1, 2);
    s.max_dpb_frames = 2; s.num_reorder_frames = 2;
    nvg_dpb d; nvg_dpb_init(&d, 2, 2, 0);
    nvg_cur cur; nvg_out out[NVG_DPB_MAX_OUT]; int nout, seen = 0;
    nvg_h264_slice sl; memset(&sl, 0, sizeof sl); sl.nal_ref_idc = 1; sl.idr = 1; sl.nal_unit_type = 5;
    for (int n = 0; n < 12; n++) {                     /* all IDR: each begin() outputs what waits */
        CHECK(nvg_h264_dpb_begin(&d, &s, &(nvg_h264_pps){0}, &sl, (uint64_t)n, &cur, out, &nout) == 0);
        int held[NVG_DPB_MAX_OUT], nh = nout;
        for (int i = 0; i < nout; i++) { held[i] = out[i].slot; CHECK(out[i].slot != cur.slot); nvg_dpb_hold(&d, out[i].slot, 1); seen++; }
        CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
        for (int i = 0; i < nh; i++) { CHECK(d.pic[held[i]].in_use); nvg_dpb_hold(&d, held[i], -1); CHECK(!d.pic[held[i]].in_use); }
    }
    CHECK(seen == 11);
}

/* a P slice whose references straddle a frame_num wrap is rewritten with its list 0 spelled out; the payload bits stay */
static void test_fix_list0(void)
{
    nvg_h264_sps sps[NVG_H264_MAX_SPS]; nvg_h264_pps pps[NVG_H264_MAX_PPS];
    memset(sps, 0, sizeof sps); memset(pps, 0, sizeof pps);
    sps[0] = mk_sps(3, 2); sps[0].valid = 1; sps[0].std.flags.frame_mbs_only_flag = 1;
    pps[0].valid = 1; pps[0].std.num_ref_idx_l0_default_active_minus1 = 2;
    /* first_mb 0, P, pps 0 | frame_num 1 | override 0, modification 0, adaptive marking 0, qp_delta 0 | payload 0xa5 | stop */
    static const uint8_t nal[] = { 0x41, 0xe2, 0x34, 0xb0 };
    nvg_cur cur; memset(&cur, 0, sizeof cur); cur.frame_num = 1; cur.nrefs = 3;
    cur.refs[0].frame_num = 14; cur.refs[1].frame_num = 0; cur.refs[2].frame_num = 15;
    nvg_h264_slice sl, sl2; uint8_t *o = NULL; size_t on = 0;
    CHECK(nvg_h264_parse_slice(nal, sizeof nal, sps, pps, &sl, NULL, NULL) == 0);
    CHECK(sl.frame_num == 1 && sl.num_l0_mod == 0);
    CHECK(nvg_h264_fix_list0(&sps[0], 0, &sl, &cur, nal, sizeof nal, &o, &on) == 1);
    if (o) {
        CHECK(nvg_h264_parse_slice(o, on, sps, pps, &sl2, NULL, NULL) == 0);
        CHECK(sl2.num_l0_mod == 3);                    /* PicNum 0, -1, -2 from 1: three steps of -1 */
        for (int i = 0; i < 3; i++) CHECK(sl2.l0_mod[i].idc == 0 && sl2.l0_mod[i].v == 0);
        CHECK(sl2.slice_qp_delta == sl.slice_qp_delta);
        for (size_t i = 0; i < 9; i++) {
            size_t a = sl.header_end + i, b = sl2.header_end + i;
            if (a < sizeof nal * 8 && b < on * 8) CHECK(((nal[a >> 3] >> (7 - (a & 7))) & 1) == ((o[b >> 3] >> (7 - (b & 7))) & 1));
        }
        free(o); o = NULL;
    }
    cur.refs[0].frame_num = 0; cur.nrefs = 1;          /* no wrap between the references: sent as it is */
    CHECK(nvg_h264_fix_list0(&sps[0], 0, &sl, &cur, nal, sizeof nal, &o, &on) == 0 && !o);
}

/* FinishDelayedFrames in the middle of a stream (a player's preroll): the IDR goes out and stays a reference for P1 */
static void test_h264_drain(void)
{
    nvg_h264_sps s = mk_sps(2, 2); s.num_reorder_frames = 1;
    nvg_dpb d; nvg_dpb_init(&d, 4, 0, 0);
    nvg_cur cur; nvg_out out[NVG_DPB_MAX_OUT]; int nout = 0;
    nvg_h264_slice sl; memset(&sl, 0, sizeof sl); sl.nal_ref_idc = 1;
    sl.idr = 1; sl.nal_unit_type = 5; sl.frame_num = 0; CHECK(run_pic(&d, &s, &sl, 100, &cur, &nout, out) == 0);
    const int early = nout;                                   /* out at once, or held back for reordering */
    CHECK(nvg_dpb_drain(&d, out, &nout) == 0);
    CHECK(early + nout == 1 && (early || out[0].user == 100));
    CHECK(nvg_dpb_drain(&d, out, &nout) == 0 && nout == 0);   /* nothing twice */
    sl.idr = 0; sl.nal_unit_type = 1; sl.frame_num = 1;
    nvg_h264_pps pps; memset(&pps, 0, sizeof pps);
    CHECK(nvg_h264_dpb_begin(&d, &s, &pps, &sl, 101, &cur, out, &nout) == 0);
    CHECK(cur.nrefs == 1 && cur.refs[0].frame_num == 0);      /* nvg_dpb_flush here leaves no reference: gray P pictures */
    CHECK(nvg_h264_dpb_end(&d, &s, &sl, &cur, out, &nout) == 0);
}

int main(void)
{
    test_hevc_rps();
    test_h264();
    test_h264_drain();
    test_h264_wrap();
    test_fix_list0();
    test_output_slot();
    printf("test_dpb_unit: %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
