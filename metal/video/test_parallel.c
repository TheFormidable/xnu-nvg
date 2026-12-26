/* Parameter sets of different HEVC streams parsed on several threads at once, as an app with several videos does: every
 * result equals the one parsed alone. cc -pthread test_parallel.c nvg_nal.c nvg_hevc.c nvg_h264.c
 * usage: test_parallel A.265 B.265 ...   GPL-3.0-only. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_hevc.h"
#include "nvg_nal.h"

enum { N = 8, ROUNDS = 4000 };
static struct { nvg_nal nal[8]; int n; nvg_hevc_ps *want; } c[N];
static int nc, bad[N];

static void parse(int i, nvg_hevc_ps *p)
{
    memset(p, 0, sizeof *p);
    for (int k = 0; k < c[i].n; k++) nvg_hevc_parse_param_nal(p, c[i].nal[k].data, c[i].nal[k].size, NULL, NULL);
}

static int same(const nvg_hevc_ps *a, const nvg_hevc_ps *b)
{
    for (int i = 0; i < NVG_HEVC_MAX_SPS; i++) {
        const nvg_hevc_sps *x = &a->sps[i], *y = &b->sps[i];
        if (x->valid != y->valid) return 0;
        if (x->valid && (x->width != y->width || x->height != y->height ||
                         x->std.bit_depth_luma_minus8 != y->std.bit_depth_luma_minus8 ||
                         x->std.log2_max_pic_order_cnt_lsb_minus4 != y->std.log2_max_pic_order_cnt_lsb_minus4 ||
                         x->ptl.general_profile_idc != y->ptl.general_profile_idc)) return 0;
    }
    return 1;
}

static void *run(void *a)
{
    int i = (int)(size_t)a;
    nvg_hevc_ps *p = malloc(sizeof *p);
    for (int r = 0; r < ROUNDS; r++) { parse(i % nc, p); bad[i] += !same(p, c[i % nc].want); }
    free(p);
    return NULL;
}

int main(int argc, char **v)
{
    static nvg_nal nl[4096];
    for (int i = 1; i < argc && nc < N; i++, nc++) {
        FILE *f = fopen(v[i], "rb");
        if (!f) return 2;
        uint8_t *b = malloc(1 << 16);
        size_t n = fread(b, 1, 1 << 16, f), k = nvg_annexb_split(b, n, nl, 4096);
        fclose(f);
        for (size_t j = 0; j < k && j < 4096 && c[nc].n < 8; j++) {
            int t = nl[j].data[0] >> 1 & 63;
            if (t >= 32 && t <= 34) c[nc].nal[c[nc].n++] = nl[j];
        }
        c[nc].want = malloc(sizeof(nvg_hevc_ps));
        parse(nc, c[nc].want);
    }
    if (nc < 2) return 2;
    pthread_t t[N];
    int total = 0;
    for (int i = 0; i < N; i++) pthread_create(&t[i], NULL, run, (void *)(size_t)i);
    for (int i = 0; i < N; i++) { pthread_join(t[i], NULL); total += bad[i]; }
    printf("test_parallel %s: %d of %d parses differ\n", total ? "FAIL" : "PASS", total, N * ROUNDS);
    return total != 0;
}
