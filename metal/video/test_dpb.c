/* Host test of the DPB on real streams: runs the parsers and the DPB over an Annex B file, checks that every picture is
 * output exactly once, in the order FFmpeg's decoder outputs them (positions from ffprobe), that no reference is missing,
 * and prints the totals. usage: test_dpb h264|hevc FILE EXPECTED_POSITIONS.txt */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_nal.h"
#include "nvg_dpb.h"

static uint64_t *order; static size_t norder, cap_order;
static size_t *expect; static size_t nexpect;
static int fails;

static void emit(const nvg_out *o, int n, nvg_dpb *d)
{
    for (int i = 0; i < n; i++) {
        if (norder == cap_order) { cap_order = cap_order ? cap_order * 2 : 256; order = realloc(order, cap_order * sizeof *order); }
        order[norder++] = o[i].user;
        (void)d;
    }
}

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    int hevc = !strcmp(argv[1], "hevc");
    FILE *f = fopen(argv[2], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n); if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);
    f = fopen(argv[3], "r"); if (!f) return 2;
    unsigned long long v; while (fscanf(f, "%llu", &v) == 1) { expect = realloc(expect, (nexpect + 1) * sizeof *expect); expect[nexpect++] = (size_t)v; }
    fclose(f);
    size_t max = 1 << 16; nvg_nal *nals = malloc(max * sizeof *nals);
    size_t cnt = nvg_annexb_split(buf, (size_t)n, nals, max);
    static nvg_h264_sps sps264[NVG_H264_MAX_SPS]; static nvg_h264_pps pps264[NVG_H264_MAX_PPS];
    static nvg_hevc_ps ps265;
    static nvg_dpb dpb; static nvg_cur cur; nvg_out out[NVG_DPB_MAX_OUT]; int nout;
    int inited = 0, have_cur = 0, npics = 0, max_refs = 0;
    nvg_h264_slice sl264, cur264; nvg_hevc_slice sl265, cur265;
    const nvg_h264_sps *active264 = NULL; const nvg_hevc_sps *active265 = NULL;
    long last_vcl = -1; size_t cur_au = 0;
    for (size_t i = 0; i < cnt; i++) {
        const uint8_t *d = nals[i].data; size_t sz = nals[i].size;
        int vcl, newpic = 0, rc;
        if (!hevc) {
            int t = d[0] & 31; vcl = t == 1 || t == 5;
            if (t == 7) { nvg_h264_sps s; if (nvg_h264_parse_sps(d, sz, &s, NULL, NULL)) { fails++; continue; } sps264[s.std.seq_parameter_set_id] = s; nvg_h264_sps_fix(&sps264[s.std.seq_parameter_set_id]); }
            else if (t == 8) { nvg_h264_pps p; if (nvg_h264_parse_pps(d, sz, sps264, &p, NULL, NULL)) { fails++; continue; } pps264[p.std.pic_parameter_set_id] = p; nvg_h264_pps_fix(&pps264[p.std.pic_parameter_set_id]); }
            else if (vcl) { if (nvg_h264_parse_slice(d, sz, sps264, pps264, &sl264, NULL, NULL)) { fails++; continue; } newpic = sl264.first_mb == 0; }
        } else {
            int t = (d[0] >> 1) & 63; vcl = t < 32;
            if (t >= 32 && t <= 34) { if (nvg_hevc_parse_param_nal(&ps265, d, sz, NULL, NULL) < 0) { fails++; continue; } }
            else if (t < 22) { if (nvg_hevc_parse_slice(&ps265, d, sz, &sl265, NULL, NULL)) { fails++; continue; } newpic = sl265.first_slice_segment_in_pic; }
            else vcl = 0;
        }
        if (vcl && newpic) {
            /* finish the previous picture */
            if (have_cur) {
                rc = hevc ? nvg_hevc_dpb_end(&dpb, active265, &cur265, &cur, out, &nout) : nvg_h264_dpb_end(&dpb, active264, &cur264, &cur, out, &nout);
                if (rc) { printf("end rc %d\n", rc); fails++; }
                emit(out, nout, &dpb);
                if (cur.slot >= 0) { /* the backend would hold output slots while copying; nothing to do here */ }
            }
            cur_au = last_vcl < 0 ? 0 : nals[last_vcl + 1].start_off;
            if (!hevc) {
                const nvg_h264_pps *pp = &pps264[sl264.pps_id]; active264 = &sps264[pp->std.seq_parameter_set_id];
                if (!inited) { nvg_dpb_init(&dpb, active264->max_dpb_frames, active264->num_reorder_frames, 0); inited = 1; }
                rc = nvg_h264_dpb_begin(&dpb, active264, pp, &sl264, cur_au, &cur, out, &nout);
                cur264 = sl264;
            } else {
                const nvg_hevc_pps *pp = &ps265.pps[sl265.pps_id]; active265 = &ps265.sps[pp->std.pps_seq_parameter_set_id];
                if (!inited) {
                    const StdVideoH265DecPicBufMgr *m = &active265->dpb; int hi = active265->std.sps_max_sub_layers_minus1;
                    nvg_dpb_init(&dpb, m->max_dec_pic_buffering_minus1[hi] + 1, m->max_num_reorder_pics[hi], (int)m->max_latency_increase_plus1[hi]); inited = 1;
                }
                rc = nvg_hevc_dpb_begin(&dpb, active265, &sl265, cur_au, &cur, out, &nout);
                cur265 = sl265;
            }
            if (rc) { printf("begin rc %d at pic %d\n", rc, npics); fails++; return 1; }
            emit(out, nout, &dpb);
            if (cur.missing_refs) { printf("pic %d: %d missing refs\n", npics, cur.missing_refs); fails++; }
            if (cur.nrefs > max_refs) max_refs = cur.nrefs;
            have_cur = !cur.skip; npics++;
        }
        if (vcl && !(hevc ? 0 : 0)) last_vcl = (long)i;
    }
    if (have_cur) {
        int rc = hevc ? nvg_hevc_dpb_end(&dpb, active265, &cur265, &cur, out, &nout) : nvg_h264_dpb_end(&dpb, active264, &cur264, &cur, out, &nout);
        if (rc) fails++;
        emit(out, nout, &dpb);
    }
    nvg_dpb_flush(&dpb, out, &nout); emit(out, nout, &dpb);
    /* compare with FFmpeg's output order: au start offsets are what ffprobe reports as pkt_pos */
    if (norder != nexpect) { printf("outputs %zu, ffmpeg %zu\n", norder, nexpect); fails++; }
    for (size_t i = 0; i < norder && i < nexpect; i++) {
        if (order[i] + 1 < expect[i] || order[i] > expect[i] + 1) { printf("output %zu: ours au@%llu ffmpeg au@%zu\n", i, (unsigned long long)order[i], expect[i]); fails++; break; }
    }
    printf("test_dpb %s: %d pictures, %zu outputs, max %d reference slots in use: %s\n", argv[1], npics, norder, max_refs, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
