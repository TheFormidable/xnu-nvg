/* Host tool: parses an Annex B file with the NVGVideo parsers and prints every syntax element ("name value bits"), one
 * NAL per "NAL <type>" line, so cmp_trace.py can compare it with FFmpeg's trace_headers. Usage: dump_headers h264|hevc FILE */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_nal.h"
#include "nvg_h264.h"
#include "nvg_hevc.h"

static void tr(void *c, const char *name, int64_t v, int bits) { (void)c; printf("%s %lld %d\n", name, (long long)v, bits); }

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    FILE *f = fopen(argv[2], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n); if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);
    size_t max = 1 << 16; nvg_nal *nals = malloc(max * sizeof *nals);
    size_t cnt = nvg_annexb_split(buf, (size_t)n, nals, max); if (cnt > max) cnt = max;
    int hevc = !strcmp(argv[1], "hevc");
    static nvg_h264_sps sps[NVG_H264_MAX_SPS]; static nvg_h264_pps pps[NVG_H264_MAX_PPS];
    static nvg_hevc_ps hps;
    for (size_t i = 0; i < cnt; i++) {
        const uint8_t *d = nals[i].data; size_t sz = nals[i].size;
        if (!hevc) {
            int t = d[0] & 31, rc = 0;
            if (t == 7) { nvg_h264_sps s; printf("NAL 7\n"); rc = nvg_h264_parse_sps(d, sz, &s, tr, NULL); if (!rc) { sps[s.std.seq_parameter_set_id] = s; nvg_h264_sps_fix(&sps[s.std.seq_parameter_set_id]); } }
            else if (t == 8) { nvg_h264_pps p; printf("NAL 8\n"); rc = nvg_h264_parse_pps(d, sz, sps, &p, tr, NULL); if (!rc) { pps[p.std.pic_parameter_set_id] = p; nvg_h264_pps_fix(&pps[p.std.pic_parameter_set_id]); } }
            else if (t == 1 || t == 5) { nvg_h264_slice sl; printf("NAL %d\n", t); rc = nvg_h264_parse_slice(d, sz, sps, pps, &sl, tr, NULL); }
            else continue;
            if (rc) { printf("ERROR %d\n", rc); return 1; }
        }
        else {
            int t = (d[0] >> 1) & 63, rc = 0;
            if (t == 32 || t == 33 || t == 34) { printf("NAL %d\n", t); rc = nvg_hevc_parse_param_nal(&hps, d, sz, tr, NULL); }
            else if (t < 22) { nvg_hevc_slice sl; printf("NAL %d\n", t); rc = nvg_hevc_parse_slice(&hps, d, sz, &sl, tr, NULL); }
            else continue;
            if (rc) { printf("ERROR %d\n", rc); return 1; }
        }
    }
    free(nals); free(buf);
    return 0;
}
