/* Host test of nvg_vtenc (samples and records for the VideoToolbox encoder). GPL-3.0-only.
 *   test_vtenc h264|hevc FILE.264/.265: parameter sets in order, samples without them, 4-byte lengths that add up
 *   test_vtenc av1 FILE.ivf: prints av1C (hex) of the first temporal unit and checks its sample has no temporal delimiter */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_nal.h"
#include "nvg_video.h"
#include "nvg_vtenc.h"

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l + 1); *n = fread(b, 1, (size_t)l, f); fclose(f); return b;
}

int main(int c, char **a)
{
    if (c != 3) { printf("usage: test_vtenc h264|hevc|av1 FILE\n"); return 2; }
    size_t n; uint8_t *b = slurp(a[2], &n);
    if (!b) { printf("test_vtenc: cannot read %s\n", a[2]); return 2; }
    int fails = 0;
    if (!strcmp(a[1], "av1")) {
        if (n < 44 || memcmp(b, "DKIF", 4)) { printf("test_vtenc: not IVF\n"); return 2; }
        size_t hl = b[6] | b[7] << 8, fl = b[hl] | b[hl + 1] << 8 | b[hl + 2] << 16 | (size_t)b[hl + 3] << 24;
        const uint8_t *tu = b + hl + 12;
        uint8_t rec[512], *smp = malloc(fl + 16);
        size_t rl = nvg_vtenc_av1c(tu, fl, rec, sizeof rec), sl = nvg_vtenc_sample(NVG_VCODEC_AV1, tu, fl, smp, fl + 16);
        if (!rl || !sl) { printf("test_vtenc av1: av1C %zu sample %zu FAIL\n", rl, sl); return 1; }
        /* the temporal delimiter (0x12 0x00) the encoders put first is gone, everything else kept */
        if (tu[0] == 0x12 && tu[1] == 0x00 && (sl != fl - 2 || memcmp(smp, tu + 2, sl))) { printf("test_vtenc av1: sample keeps or loses more than the delimiter FAIL\n"); fails++; }
        printf("av1C ");
        for (size_t i = 0; i < rl; i++) printf("%02x", rec[i]);
        printf("\n");
        free(smp);
    } else {
        const int codec = !strcmp(a[1], "h264") ? NVG_VCODEC_H264 : NVG_VCODEC_H265;
        const uint8_t *ps[8]; size_t pl[8];
        int np = nvg_vtenc_param_sets(codec, b, n, ps, pl, 8);
        const int want = codec == NVG_VCODEC_H264 ? 2 : 3;
        if (np < want) { printf("test_vtenc %s: %d parameter sets FAIL\n", a[1], np); fails++; }
        for (int i = 0; i < np && i < want; i++) {
            int t = codec == NVG_VCODEC_H264 ? ps[i][0] & 31 : (ps[i][0] >> 1) & 63;
            int ok = codec == NVG_VCODEC_H264 ? t == 7 + i || (i && t == 8) : t == 32 + i || (i && t >= 33 && t <= 34);
            if (!ok) { printf("test_vtenc %s: parameter set %d is type %d FAIL\n", a[1], i, t); fails++; }
        }
        uint8_t *out = malloc(n * 2 + 64);
        size_t w = nvg_vtenc_sample(codec, b, n, out, n * 2 + 64);
        nvg_nal *nals = malloc(sizeof *nals * 65536);
        size_t cnt = nvg_annexb_split(b, n, nals, 65536), keep = 0, bytes = 0;
        for (size_t i = 0; i < cnt && i < 65536; i++) {
            int t = codec == NVG_VCODEC_H264 ? nals[i].data[0] & 31 : (nals[i].data[0] >> 1) & 63;
            int param = codec == NVG_VCODEC_H264 ? t == 7 || t == 8 || t == 9 || t == 13 || t == 15 : t >= 32 && t <= 35;
            if (!param) { keep++; bytes += 4 + nals[i].size; }
        }
        /* walk the lengths: they must cover the sample exactly, with no parameter set inside */
        size_t o = 0, seen = 0;
        while (o + 4 <= w) {
            size_t l = (size_t)out[o] << 24 | out[o + 1] << 16 | out[o + 2] << 8 | out[o + 3];
            if (l == 0 || o + 4 + l > w) break;
            int t = codec == NVG_VCODEC_H264 ? out[o + 4] & 31 : (out[o + 4] >> 1) & 63;
            if (codec == NVG_VCODEC_H264 ? t == 7 || t == 8 : t >= 32 && t <= 34) { printf("test_vtenc %s: parameter set in the sample FAIL\n", a[1]); fails++; break; }
            o += 4 + l; seen++;
        }
        if (w != bytes || o != w || seen != keep) { printf("test_vtenc %s: %zu bytes / %zu NALs, want %zu / %zu FAIL\n", a[1], w, seen, bytes, keep); fails++; }
        free(out); free(nals);
    }
    free(b);
    printf("test_vtenc %s: %s\n", a[1], fails ? "FAIL" : "PASS");
    return fails != 0;
}
