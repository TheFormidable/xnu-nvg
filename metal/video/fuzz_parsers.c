/* V8: the header parsers against hostile streams. GPL-3.0-only. Pure C11.
 * A sample of a real clip (one NAL, one temporal unit, one VP9 frame), mutated (bit flips, random bytes, truncation, cut
 * runs, repeated runs), parsed with the state the clip had built so far; also the VideoToolbox encoder's sample and av1C
 * builders. Built with AddressSanitizer and UBSan by test_video.sh: any overflow, bad shift or uninitialized index aborts.
 *   fuzz_parsers h264|hevc|av1|vp9 CLIP ITERATIONS [SEED]
 * With clang's libFuzzer (-fsanitize=fuzzer -DNVG_LIBFUZZER) LLVMFuzzerTestOneInput feeds one input to every parser. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_av1.h"
#include "nvg_h264.h"
#include "nvg_hevc.h"
#include "nvg_ivf.h"
#include "nvg_nal.h"
#include "nvg_video.h"
#include "nvg_vp9.h"
#include "nvg_vtenc.h"

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

/* mutates src into dst (capacity cap): returns the new length */
static size_t mutate(const uint8_t *src, size_t n, uint8_t *dst, size_t cap)
{
    if (n > cap) n = cap;
    memcpy(dst, src, n);
    int ops = 1 + (int)(rnd() % 4);
    for (int i = 0; i < ops && n; i++) {
        switch (rnd() % 6) {
        case 0: case 1: { size_t p = rnd() % (n * 8); dst[p / 8] ^= (uint8_t)(1u << (p % 8)); break; }     /* bit flip */
        case 2: dst[rnd() % n] = (uint8_t)rnd(); break;                                                     /* random byte */
        case 3: n = 1 + rnd() % n; break;                                                                    /* truncate */
        case 4: { size_t p = rnd() % n, l = 1 + rnd() % 8; if (p + l < n) { memmove(dst + p, dst + p + l, n - p - l); n -= l; } break; }   /* cut */
        default: { size_t p = rnd() % n, l = 1 + rnd() % 8; if (n + l <= cap && p + l <= n) { memmove(dst + p + l, dst + p, n - p); n += l; } break; }   /* repeat */
        }
        if (rnd() % 16 == 0 && n) memset(dst + rnd() % n, rnd() & 1 ? 0xff : 0, 1);                        /* extremes */
    }
    return n;
}

static uint8_t mbuf[1 << 22], obuf[(1 << 22) + 4096];
static nvg_h264_sps sps[NVG_H264_MAX_SPS]; static nvg_h264_pps pps[NVG_H264_MAX_PPS];
static nvg_hevc_ps hps;

static void one_h264(const uint8_t *d, size_t n, int keep)
{
    if (!n) return;
    int t = d[0] & 31;
    if (t == 7) { nvg_h264_sps s; if (!nvg_h264_parse_sps(d, n, &s, NULL, NULL) && keep) { sps[s.std.seq_parameter_set_id % NVG_H264_MAX_SPS] = s; nvg_h264_sps_fix(&sps[s.std.seq_parameter_set_id % NVG_H264_MAX_SPS]); } }
    else if (t == 8) { nvg_h264_pps p; if (!nvg_h264_parse_pps(d, n, sps, &p, NULL, NULL) && keep) { pps[p.std.pic_parameter_set_id % NVG_H264_MAX_PPS] = p; nvg_h264_pps_fix(&pps[p.std.pic_parameter_set_id % NVG_H264_MAX_PPS]); } }
    else if (t == 1 || t == 5) { nvg_h264_slice sl; (void)nvg_h264_parse_slice(d, n, sps, pps, &sl, NULL, NULL); }
}
static void one_hevc(const uint8_t *d, size_t n, int keep)
{
    if (n < 2) return;
    int t = (d[0] >> 1) & 63;
    if (t >= 32 && t <= 34) {
        if (keep) (void)nvg_hevc_parse_param_nal(&hps, d, n, NULL, NULL);
        else { static nvg_hevc_ps tmp; tmp = hps; (void)nvg_hevc_parse_param_nal(&tmp, d, n, NULL, NULL); }
    } else if (t < 22) { nvg_hevc_slice sl; (void)nvg_hevc_parse_slice(&hps, d, n, &sl, NULL, NULL); }
}

static int run_nal(int hevc, const char *path, long iters)
{
    nvg_ivf none; (void)none;
    FILE *f = fopen(path, "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n); if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);
    size_t max = 1 << 16; nvg_nal *nals = malloc(max * sizeof *nals);
    size_t cnt = nvg_annexb_split(buf, (size_t)n, nals, max); if (cnt > max) cnt = max;
    if (!cnt) return 2;
    /* the clip's own parameter sets first: slices are then parsed against real ones (and, now and then, mutated ones) */
    for (size_t i = 0; i < cnt; i++) { if (hevc) { int t = (nals[i].data[0] >> 1) & 63; if (t >= 32 && t <= 34) one_hevc(nals[i].data, nals[i].size, 1); }
                                       else { int t = nals[i].data[0] & 31; if (t == 7 || t == 8) one_h264(nals[i].data, nals[i].size, 1); } }
    for (long it = 0; it < iters; it++) {
        const nvg_nal *x = &nals[rnd() % cnt];
        size_t m = mutate(x->data, x->size, mbuf, sizeof mbuf);
        const int keep = rnd() % 64 == 0;                  /* a mutated parameter set kept for the next slices */
        if (hevc) one_hevc(mbuf, m, keep); else one_h264(mbuf, m, keep);
        /* the encoder's sample builder on a mutated Annex B run */
        if (it % 8 == 0) {
            size_t s0 = x->start_off, l = (size_t)n - s0 < 4096 ? (size_t)n - s0 : 4096;
            size_t ml = mutate(buf + s0, l, mbuf, sizeof mbuf);
            (void)nvg_vtenc_sample(hevc ? NVG_VCODEC_H265 : NVG_VCODEC_H264, mbuf, ml, obuf, sizeof obuf);
            const uint8_t *ps[3]; size_t pl[3]; (void)nvg_vtenc_param_sets(hevc ? NVG_VCODEC_H265 : NVG_VCODEC_H264, mbuf, ml, ps, pl, 3);
        }
    }
    free(nals); free(buf);
    return 0;
}

static int run_ivf(int av1, const char *path, long iters)
{
    nvg_ivf iv;
    if (nvg_ivf_load(&iv, path) || !iv.nfr) return 2;
    nvg_av1_dec *d0 = calloc(1, sizeof *d0), *d = calloc(1, sizeof *d);
    nvg_av1_tu *tu = calloc(1, sizeof *tu);
    nvg_vp9_state v0, v;
    nvg_av1_init(d0); nvg_vp9_reset(&v0);
    /* the state after the first frame (sequence header / key frame): mutated frames are parsed against it */
    if (av1) (void)nvg_av1_parse_tu(d0, iv.fr[0].d, iv.fr[0].n, tu, NULL, NULL);
    else { size_t off[8], len[8]; int nf = nvg_vp9_superframe(iv.fr[0].d, iv.fr[0].n, off, len); nvg_vp9_hdr h;
           for (int k = 0; k < nf; k++) (void)nvg_vp9_parse(&v0, iv.fr[0].d + off[k], len[k], &h, NULL, NULL); }
    for (long it = 0; it < iters; it++) {
        const nvg_ivf_frame *x = &iv.fr[rnd() % iv.nfr];
        size_t m = mutate(x->d, x->n, mbuf, sizeof mbuf);
        if (av1) {
            memcpy(d, d0, sizeof *d); nvg_av1_seq_fix(&d->seq);
            (void)nvg_av1_parse_tu(d, mbuf, m, tu, NULL, NULL);
            if (it % 4 == 0) { (void)nvg_vtenc_sample(NVG_VCODEC_AV1, mbuf, m, obuf, sizeof obuf); uint8_t rec[512]; (void)nvg_vtenc_av1c(mbuf, m, rec, sizeof rec); }
            if (it % 16 == 0) { nvg_av1_dec *s = calloc(1, sizeof *s); nvg_av1_init(s); (void)nvg_av1_parse_seq_obus(s, mbuf, m, NULL, NULL); free(s); }
        } else {
            v = v0;
            size_t off[8], len[8]; int nf = nvg_vp9_superframe(mbuf, m, off, len); nvg_vp9_hdr h;
            for (int k = 0; k < nf && k < 8; k++) if (off[k] <= m && len[k] <= m - off[k]) (void)nvg_vp9_parse(&v, mbuf + off[k], len[k], &h, NULL, NULL);
            (void)nvg_vp9_parse(&v, mbuf, m, &h, NULL, NULL);
        }
    }
    free(d0); free(d); free(tu); nvg_ivf_free(&iv);
    return 0;
}

#ifdef NVG_LIBFUZZER
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n)
{
    if (!n) return 0;
    one_h264(data, n, 0); one_hevc(data, n, 0);
    static nvg_av1_dec d; static nvg_av1_tu tu; nvg_av1_init(&d); (void)nvg_av1_parse_tu(&d, data, n, &tu, NULL, NULL);
    nvg_vp9_state v; nvg_vp9_reset(&v); nvg_vp9_hdr h; (void)nvg_vp9_parse(&v, data, n, &h, NULL, NULL);
    (void)nvg_vtenc_sample(NVG_VCODEC_H264, data, n, obuf, sizeof obuf); (void)nvg_vtenc_sample(NVG_VCODEC_AV1, data, n, obuf, sizeof obuf);
    uint8_t rec[512]; (void)nvg_vtenc_av1c(data, n, rec, sizeof rec);
    return 0;
}
#else
int main(int c, char **a)
{
    if (c < 4) { printf("usage: fuzz_parsers h264|hevc|av1|vp9 CLIP ITERATIONS [SEED]\n"); return 2; }
    long iters = atol(a[3]);
    if (c > 4) rng ^= strtoull(a[4], NULL, 0) * 0x2545f4914f6cdd1dull;
    int rc = !strcmp(a[1], "h264") ? run_nal(0, a[2], iters) : !strcmp(a[1], "hevc") ? run_nal(1, a[2], iters)
           : !strcmp(a[1], "av1") ? run_ivf(1, a[2], iters) : !strcmp(a[1], "vp9") ? run_ivf(0, a[2], iters) : 2;
    printf("fuzz_parsers %s %s: %ld iterations: %s\n", a[1], a[2], iters, rc ? "FAIL" : "PASS");
    return rc;
}
#endif
