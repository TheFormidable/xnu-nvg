/* NVGVideo on the GPU: decodes Annex B clips with the real driver (through NVGMetal's runtime) and compares every frame
 * with FFmpeg's framemd5 (gen_corpus.sh writes <clip>.md5): bit-exact decode or FAIL. Also --raw MODE W H FILE for the
 * host: hashes raw NV12/P010 frames the same way, to check this tool's oracle path against FFmpeg without a GPU.
 * usage: nvgvideo_gpu [--runtime PATH] [--dump DIR] [--ref YUV FIRST] CLIP.264|CLIP.265|CLIP.ivf (AV1, VP9) ...   (each clip needs CLIP.md5 next to it)  GPL-3.0-only. */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include "../nvg_video.h"
#include "../nvg_nal.h"
#include "../nvg_dpb.h"
#include "../../../include/nvg_api.h"
#include "../../../include/nvg_binding_abi.h"
#include "nvg_md5.h"
#include "../nvg_ivf.h"

#define RUNTIME_DEFAULT "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"

/* FFmpeg's framemd5 hashes the planar frame: Y, then U, then V (yuv420p, or yuv420p10le as 16-bit little endian). */
static void frame_md5(const uint8_t *y, const uint8_t *uv, size_t stride, uint32_t w, uint32_t h, int bits, char out[33])
{
    nvg_md5 m; nvg_md5_init(&m);
    size_t bps = bits > 8 ? 2 : 1, cw = (w + 1) / 2, ch = (h + 1) / 2;
    uint8_t *row = malloc(w * 2 + 16);
    for (uint32_t r = 0; r < h; r++) {
        const uint8_t *s = y + r * stride;
        if (bps == 1) nvg_md5_add(&m, s, w);
        else { for (uint32_t x = 0; x < w; x++) { uint16_t v = (uint16_t)(s[2 * x] | s[2 * x + 1] << 8) >> 6; row[2 * x] = (uint8_t)v; row[2 * x + 1] = (uint8_t)(v >> 8); } nvg_md5_add(&m, row, w * 2); }
    }
    for (int c = 0; c < 2; c++)
        for (size_t r = 0; r < ch; r++) {
            const uint8_t *s = uv + r * stride;
            for (size_t x = 0; x < cw; x++) {
                if (bps == 1) row[x] = s[2 * x + (size_t)c];
                else { uint16_t v = (uint16_t)(s[4 * x + 2 * (size_t)c] | s[4 * x + 2 * (size_t)c + 1] << 8) >> 6; row[2 * x] = (uint8_t)v; row[2 * x + 1] = (uint8_t)(v >> 8); }
            }
            nvg_md5_add(&m, row, cw * bps);
        }
    free(row);
    nvg_md5_hex(&m, out);
}

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)l + 1); if (fread(b, 1, (size_t)l, f) != (size_t)l) { fclose(f); free(b); return NULL; }
    fclose(f); *n = (size_t)l; return b;
}

static const char *dump_dir;            /* --dump DIR: the frames that differ, planar, as DIR/CLIP.NNN.yuv (the first 12 of a clip) */
static size_t *want_size;               /* bytes of each frame FFmpeg hashed: another size means it was scaled */

static void dump_frame(const char *path, int idx, const uint8_t *y, const uint8_t *uv, size_t stride, uint32_t w, uint32_t h, int bits)
{
    const char *b = strrchr(path, '/'); char p[1024]; snprintf(p, sizeof p, "%s/%s.%03d.yuv", dump_dir, b ? b + 1 : path, idx);
    FILE *f = fopen(p, "wb"); if (!f) { printf("cannot write %s\n", p); return; }
    size_t bps = bits > 8 ? 2 : 1, cw = (w + 1) / 2, ch = (h + 1) / 2;
    for (uint32_t r = 0; r < h; r++) for (uint32_t x = 0; x < w; x++) {
        if (bps == 1) fputc(y[r * stride + x], f);
        else { unsigned v = (unsigned)(y[r * stride + 2 * x] | y[r * stride + 2 * x + 1] << 8) >> 6; fputc((int)(v & 255), f); fputc((int)(v >> 8), f); }
    }
    for (size_t c = 0; c < 2; c++) for (size_t r = 0; r < ch; r++) for (size_t x = 0; x < cw; x++) {
        const uint8_t *s = uv + r * stride + (2 * x + c) * bps;
        if (bps == 1) fputc(s[0], f); else { unsigned v = (unsigned)(s[0] | s[1] << 8) >> 6; fputc((int)(v & 255), f); fputc((int)(v >> 8), f); }
    }
    fclose(f);
}

/* the hashes of FFmpeg's framemd5, in output order */
static int load_md5(const char *clip, char (**out)[33])
{
    char p[1024]; snprintf(p, sizeof p, "%.*s.md5", (int)(strrchr(clip, '.') - clip), clip);
    FILE *f = fopen(p, "r"); if (!f) return -1;
    char line[512]; int n = 0; *out = NULL;
    free(want_size); want_size = NULL;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        char *h = strrchr(line, ','); if (!h) continue;
        h++; while (*h == ' ') h++;
        *out = realloc(*out, (size_t)(n + 1) * sizeof **out);
        snprintf((*out)[n], 33, "%.32s", h);
        want_size = realloc(want_size, (size_t)(n + 1) * sizeof *want_size); want_size[n] = 0;
        sscanf(line, "%*[^,],%*[^,],%*[^,],%*[^,], %zu", &want_size[n]); n++;
    }
    fclose(f); return n;
}

static int raw_mode(char **a)
{
    int bits = !strcmp(a[0], "p010") ? 10 : 8; uint32_t w = (uint32_t)atoi(a[1]), h = (uint32_t)atoi(a[2]);
    size_t n; uint8_t *b = slurp(a[3], &n); if (!b) return 2;
    size_t bps = bits > 8 ? 2 : 1, fs = w * bps * h + w * bps * ((h + 1) / 2);
    char m[33];
    for (size_t o = 0; o + fs <= n; o += fs) { frame_md5(b + o, b + o + w * bps * h, w * bps, w, h, bits, m); printf("%s\n", m); }
    free(b); return 0;
}

/* --ref YUV FIRST: FFmpeg's planar frames FIRST.. of the next clip; each such frame is compared pixel by pixel and a map of
 * its macroblocks is printed: '.' equal, 1-9 the largest difference (1, 2, 3-4, 5-8, ... 129+) in the 16x16 luma + 8x8 chroma. */
static uint8_t *ref_yuv; static size_t ref_n; static int ref_first = -1;

static unsigned px(const uint8_t *p, size_t i, int bps) { return bps == 1 ? p[i] : (unsigned)(p[2 * i] | p[2 * i + 1] << 8); }

static void compare_ref(const char *path, int idx, const uint8_t *y, const uint8_t *uv, size_t stride, uint32_t w, uint32_t h, int bits)
{
    int bps = bits > 8 ? 2 : 1; size_t cw = (w + 1) / 2, ch = (h + 1) / 2, fs = (w * h + 2 * cw * ch) * (size_t)bps;
    if (ref_first < 0 || idx < ref_first || (size_t)(idx - ref_first + 1) * fs > ref_n) return;
    const uint8_t *r = ref_yuv + (size_t)(idx - ref_first) * fs, *ru = r + w * h * (size_t)bps, *rv = ru + cw * ch * (size_t)bps;
    uint32_t mw = (w + 15) / 16, mh = (h + 15) / 16; int nbad = 0; unsigned worst = 0;
    printf("%s: frame %d against the reference (rows of macroblocks):\n", path, idx);
    for (uint32_t my = 0; my < mh; my++) {
        char line[512]; uint32_t k = 0;
        for (uint32_t mx = 0; mx < mw && k < sizeof line - 1; mx++) {
            unsigned md = 0;
            for (uint32_t yy = my * 16; yy < my * 16 + 16 && yy < h; yy++)
                for (uint32_t xx = mx * 16; xx < mx * 16 + 16 && xx < w; xx++) {
                    unsigned a = bps == 1 ? y[yy * stride + xx] : (unsigned)(y[yy * stride + 2 * xx] | y[yy * stride + 2 * xx + 1] << 8) >> 6;
                    unsigned b = px(r, yy * w + xx, bps), dd = a > b ? a - b : b - a; if (dd > md) md = dd;
                }
            for (uint32_t yy = my * 8; yy < my * 8 + 8 && yy < ch; yy++)
                for (uint32_t xx = mx * 8; xx < mx * 8 + 8 && xx < cw; xx++)
                    for (int c = 0; c < 2; c++) {
                        unsigned a = bps == 1 ? uv[yy * stride + 2 * xx + (size_t)c] : (unsigned)(uv[yy * stride + 4 * xx + 2 * (size_t)c] | uv[yy * stride + 4 * xx + 2 * (size_t)c + 1] << 8) >> 6;
                        unsigned b = px(c ? rv : ru, yy * cw + xx, bps), dd = a > b ? a - b : b - a; if (dd > md) md = dd;
                    }
            int lv = 0; while (lv < 9 && md > (lv ? 1u << (lv - 1) : 0u)) lv++;
            line[k++] = md ? (char)('0' + lv) : '.'; nbad += md != 0; if (md > worst) worst = md;
        }
        line[k] = 0; printf("  %s\n", line);
    }
    printf("%s: frame %d: %d of %u macroblocks differ, largest difference %u\n", path, idx, nbad, mw * mh, worst);
}

/* av1C as a container gives it: 4 bytes, then the sequence header OBU of the first temporal unit */
static size_t av1c_of(const nvg_ivf *iv, uint8_t *c, size_t cap)
{
    const uint8_t *d = iv->fr[0].d; size_t o = 0, n = iv->fr[0].n;
    while (o < n) {
        int type = (d[o] >> 3) & 15, ext = (d[o] >> 2) & 1; size_t h = 1 + (size_t)ext, l = 0; uint64_t sz = 0;
        for (size_t k = 0; k < 8 && o + h + k < n; k++) { sz |= (uint64_t)(d[o + h + k] & 0x7f) << (7 * k); l++; if (!(d[o + h + k] & 0x80)) break; }
        if (type == 1) { if (4 + h + l + sz > cap) return 0; c[0] = 0x81; c[1] = c[2] = c[3] = 0; memcpy(c + 4, d + o, h + l + sz); return 4 + h + l + sz; }
        o += h + l + sz;
    }
    return 0;
}

static int g_kept;
static void keep_inc(void *c, uint64_t k) { (void)c; (void)k; g_kept++; }
static void keep_dec(void *c, uint64_t k) { (void)c; (void)k; g_kept--; }
static const nvg_host_keep g_keep = { NULL, keep_inc, keep_dec };

static int run_clip(nvg_video *v, const char *path)
{
    int hevc = strstr(path, ".265") != NULL, ivf = strstr(path, ".ivf") != NULL;
    size_t n = 0; uint8_t *buf = NULL; nvg_ivf iv; memset(&iv, 0, sizeof iv);
    if (ivf) { if (!nvg_ivf_load(&iv, path)) { buf = iv.buf; n = iv.n; } } else buf = slurp(path, &n);
    char (*want)[33]; int nwant = load_md5(path, &want);
    if (!buf || nwant <= 0) { printf("%s: cannot read the clip or its .md5\n", path); return 1; }
    int codec = !ivf ? (hevc ? NVG_VCODEC_H265 : NVG_VCODEC_H264) : !memcmp(iv.fourcc, "AV01", 4) ? NVG_VCODEC_AV1 : NVG_VCODEC_VP9;
    size_t max = 1 << 16; nvg_nal *nals = malloc(max * sizeof *nals);
    size_t cnt = ivf ? 0 : nvg_annexb_split(buf, n, nals, max);
    nvg_vdec *d; char why[512] = "";
    if (nvg_vdec_create(v, codec, &d, why, sizeof why)) { printf("%s: create: %s\n", path, why); return 1; }
    if (codec == NVG_VCODEC_AV1) {
        uint8_t c[512]; size_t cn = av1c_of(&iv, c, sizeof c);
        if (!cn || nvg_vdec_set_extradata(d, c, cn, why, sizeof why)) { printf("%s: av1C: %s\n", path, cn ? why : "no sequence header"); return 1; }
    }
    size_t stride = 4096; uint8_t *planes[2] = { NULL, NULL };
    /* PA7: NVGVIDEO_GPU_HOST=1 reads every frame straight into these pages (nvg_vdec_read_host), one page-aligned block as an
     * IOSurface's planes, and the md5s against FFmpeg check it */
    const char *hv = getenv("NVGVIDEO_GPU_HOST"); const int host = hv && (hv[0] == '1' || hv[0] == '2'), keepi = hv && hv[0] == '2';
    uint8_t *block = NULL;
    if (host && !posix_memalign((void **)&block, 16384, stride * (2160 + 1080))) { planes[0] = block; planes[1] = block + stride * 2160; }
    else { planes[0] = malloc(stride * 2160); planes[1] = malloc(stride * 1080); }
    int host_frames = 0, host_refused = 0; uint64_t read_ns = 0;
    int got = 0, bad = 0, scaled = 0, pics = 0, err = 0; char list[512] = "";
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf;
#define TAKE() do { for (int k = 0; k < nf; k++) { \
        size_t st2[2] = { stride, stride }; char m[33] = "read-failed"; \
        struct timespec t0_, t1_; clock_gettime(CLOCK_MONOTONIC, &t0_); \
        int hr = NVG_VIDEO_E_UNSUPPORTED; \
        if (host) { hr = nvg_vdec_read_host(d, &fr[k], planes, st2, keepi ? 1 : 0, &g_keep, why, sizeof why); \
            if (hr == NVG_VIDEO_OK) host_frames++; else if (hr == NVG_VIDEO_E_UNSUPPORTED && !host_refused++) printf("%s: host read refused: %s\n", path, why); } \
        int ok_ = hr == NVG_VIDEO_OK || (hr == NVG_VIDEO_E_UNSUPPORTED && !nvg_vdec_read(d, &fr[k], planes, st2, why, sizeof why)); \
        clock_gettime(CLOCK_MONOTONIC, &t1_); read_ns += (uint64_t)((t1_.tv_sec - t0_.tv_sec) * 1000000000ll + (t1_.tv_nsec - t0_.tv_nsec)); \
        if (ok_) { frame_md5(planes[0], planes[1], stride, fr[k].width, fr[k].height, fr[k].bit_depth, m); \
            compare_ref(path, got, planes[0], planes[1], stride, fr[k].width, fr[k].height, fr[k].bit_depth); } \
        if (got >= nwant || strcmp(m, want[got])) { if (bad < 3) printf("%s: frame %d md5 %s, FFmpeg %s\n", path, got, m, got < nwant ? want[got] : "(none)"); \
            size_t fsz = ((size_t)fr[k].width * fr[k].height + 2 * (size_t)((fr[k].width + 1) / 2) * ((fr[k].height + 1) / 2)) * (fr[k].bit_depth > 8 ? 2 : 1); \
            if (got < nwant && want_size[got] != fsz) scaled++; \
            size_t ll = strlen(list); if (ll < sizeof list - 8) snprintf(list + ll, sizeof list - ll, " %d", got); \
            if (dump_dir && bad < 12) dump_frame(path, got, planes[0], planes[1], stride, fr[k].width, fr[k].height, fr[k].bit_depth); \
            bad++; } \
        got++; nvg_vdec_release(d, &fr[k]); } } while (0)
    /* IVF: one temporal unit (AV1) or superframe (VP9) per sample */
    for (size_t i = 0; ivf && i < iv.nfr && !err; i++) {
        int rc = nvg_vdec_decode(d, iv.fr[i].d, iv.fr[i].n, 0, (uint64_t)i, fr, &nf, why, sizeof why);
        if (rc) { printf("%s: sample %zu: rc %d %s\n", path, i, rc, why); err = 1; break; }
        TAKE(); pics++;
    }
    /* access units: a unit ends where a slice starts a new picture; what follows the last slice belongs to the next unit */
    size_t ub = 0, after_vcl = 0; int has_vcl = 0;
    for (size_t i = 0; !ivf && i <= cnt && !err; i++) {
        int vcl = 0, first = 0;
        if (i < cnt) {
            const uint8_t *nd = nals[i].data;
            if (!hevc) { int t = nd[0] & 31; vcl = t == 1 || t == 5; first = vcl && (nd[1] & 0x80); }
            else { int t = (nd[0] >> 1) & 63; vcl = t < 32; first = vcl && (nd[2] & 0x80); }
        }
        if (i == cnt || (vcl && first && has_vcl)) {
            size_t ue = i == cnt ? n : after_vcl;
            int rc = nvg_vdec_decode(d, buf + ub, ue - ub, 1, (uint64_t)pics, fr, &nf, why, sizeof why);
            if (rc == NVG_VIDEO_E_RECONFIG) { nvg_vdec_flush(d, fr, &nf, why, sizeof why); TAKE(); rc = nvg_vdec_decode(d, buf + ub, ue - ub, 1, (uint64_t)pics, fr, &nf, why, sizeof why); }
            if (rc) { printf("%s: picture %d: rc %d %s\n", path, pics, rc, why); err = 1; break; }
            TAKE(); pics++; ub = after_vcl; has_vcl = 0;
        }
        if (i < cnt && vcl) { has_vcl = 1; after_vcl = i + 1 < cnt ? nals[i + 1].start_off : n; }
    }
    if (!err) { nvg_vdec_flush(d, fr, &nf, why, sizeof why); TAKE(); }
    int ok = !err && !bad && got == nwant;
    if (bad) printf("%s: frames that differ:%s\n", path, list);
    if (scaled) printf("%s: %d of them have another size than the reference, which FFmpeg scaled: no comparison\n", path, scaled);
    printf("%s: %d pictures, %d frames, %d expected, %d md5 mismatches: %s\n", path, pics, got, nwant, bad, ok ? "PASS" : "FAIL");
    nvg_vdec_destroy(d);
    printf("%s: read %.3f ms per frame (%s)\n", path, got ? read_ns / 1e6 / got : 0.0, host ? "into the pages" : "staging + CPU copy");
    if (host) printf("%s: host frames %d of %d, imports still held %d (want 0)\n", path, host_frames, got, g_kept);
    if (block) free(block); else { free(planes[0]); free(planes[1]); } free(nals); if (ivf) nvg_ivf_free(&iv); else free(buf); free(want);
    return ok ? 0 : 1;
}

/* --encode h264|hevc|av1 BITS W H N [QP] [OUT]: N synthetic frames (a moving gradient and square) through the GPU encoder, the
 * result decoded back by the GPU decoder (bit exact against FFmpeg on the corpus) and compared with the source: PSNR per plane.
 * PASS when every frame comes back and the worst luma PSNR is above 30 dB. OUT keeps the bitstream (Annex B, or AV1 OBUs). */
static void synth(uint8_t *y, uint8_t *uv, size_t stride, uint32_t w, uint32_t h, int bits, int k)
{
    int bps = bits > 8 ? 2 : 1;
    for (uint32_t r = 0; r < h; r++)
        for (uint32_t x = 0; x < w; x++) {
            unsigned v = (x + 2 * r + 3u * (unsigned)k) & 255;
            uint32_t sx = (uint32_t)(20 + 4 * k) % (w > 64 ? w - 64 : 1), sy = (uint32_t)(10 + 2 * k) % (h > 64 ? h - 64 : 1);
            if (x >= sx && x < sx + 48 && r >= sy && r < sy + 48) v = 235;
            if (bps == 1) y[r * stride + x] = (uint8_t)v;
            else { unsigned q = (v << 2 | (x & 3)) << 6; y[r * stride + 2 * x] = (uint8_t)q; y[r * stride + 2 * x + 1] = (uint8_t)(q >> 8); }
        }
    for (uint32_t r = 0; r < (h + 1) / 2; r++)
        for (uint32_t x = 0; x < (w + 1) / 2; x++)
            for (int c = 0; c < 2; c++) {
                unsigned v = c ? (128 + (int)((x + (unsigned)k) & 63) - 32) & 255 : (96 + r) & 255;
                size_t i = r * stride + (2 * x + (size_t)c) * (size_t)bps;
                if (bps == 1) uv[i] = (uint8_t)v; else { unsigned q = (v << 2) << 6; uv[i] = (uint8_t)q; uv[i + 1] = (uint8_t)(q >> 8); }
            }
}

static double psnr_plane(const uint8_t *a, const uint8_t *b, size_t stride, uint32_t w, uint32_t h, int bps, int inter, int c)
{
    double se = 0; uint64_t n = 0; double peak = bps == 1 ? 255.0 : 1023.0;
    for (uint32_t r = 0; r < h; r++)
        for (uint32_t x = 0; x < w; x++) {
            size_t i = r * stride + ((inter ? 2 * (size_t)x + (size_t)c : x) * (size_t)bps);
            double va = bps == 1 ? a[i] : (double)((a[i] | a[i + 1] << 8) >> 6), vb = bps == 1 ? b[i] : (double)((b[i] | b[i + 1] << 8) >> 6);
            se += (va - vb) * (va - vb); n++;
        }
    return se == 0 ? 99.0 : 10.0 * log10(peak * peak * (double)n / se);
}

static int encode_mode(nvg_video *v, char **a, int na)
{
    int codec = !strcmp(a[0], "h264") ? NVG_VCODEC_H264 : !strcmp(a[0], "hevc") ? NVG_VCODEC_H265 : NVG_VCODEC_AV1;
    int bits = atoi(a[1]); uint32_t w = (uint32_t)atoi(a[2]), h = (uint32_t)atoi(a[3]); int n = atoi(a[4]);
    int qp = na > 5 ? atoi(a[5]) : 0; const char *outp = na > 6 ? a[6] : NULL;
    nvg_venc_config cfg = { codec, w, h, bits, 30, 1, 0, qp, 0, 0, 30, 1 };
    nvg_venc *e; char why[512] = "";
    printf("encode %s %d-bit %ux%u, %d frames, qp %d\n", a[0], bits, w, h, n, qp);
    if (nvg_venc_create(v, &cfg, &e, why, sizeof why)) { printf("encode: create: %s\n", why); return 1; }
    nvg_vdec *d;
    if (nvg_vdec_create(v, codec, &d, why, sizeof why)) { printf("encode: decoder: %s\n", why); nvg_venc_destroy(e); return 1; }
    if (codec == NVG_VCODEC_AV1) {
        const uint8_t *hd; size_t hn; uint8_t c[512];
        if (nvg_venc_headers(e, &hd, &hn) || hn + 4 > sizeof c) { printf("encode: no sequence header\n"); return 1; }
        c[0] = 0x81; c[1] = c[2] = c[3] = 0; memcpy(c + 4, hd, hn);
        if (nvg_vdec_set_extradata(d, c, hn + 4, why, sizeof why)) { printf("encode: av1C: %s\n", why); return 1; }
    }
    FILE *of = outp ? fopen(outp, "wb") : NULL;
    size_t stride = 4096, bps = bits > 8 ? 2 : 1;
    uint8_t *src[2] = { malloc(stride * h), malloc(stride * ((h + 1) / 2)) }, *dec[2] = { malloc(stride * h), malloc(stride * ((h + 1) / 2)) };
    uint8_t **keep = calloc((size_t)n, sizeof *keep);
    double worst[3] = { 99, 99, 99 }, sum = 0; size_t bytes = 0; int got = 0, keys = 0, err = 0;
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf;
#define ETAKE() do { for (int k = 0; k < nf; k++) { \
        size_t st2[2] = { stride, stride }; int idx = (int)fr[k].user; \
        if (nvg_vdec_read(d, &fr[k], dec, st2, why, sizeof why)) { printf("encode: read: %s\n", why); err = 1; } \
        else if (idx >= 0 && idx < n && keep[idx]) { \
            const uint8_t *sy = keep[idx], *suv = keep[idx] + stride * h; \
            double p[3] = { psnr_plane(sy, dec[0], stride, w, h, (int)bps, 0, 0), psnr_plane(suv, dec[1], stride, (w + 1) / 2, (h + 1) / 2, (int)bps, 1, 0), \
                            psnr_plane(suv, dec[1], stride, (w + 1) / 2, (h + 1) / 2, (int)bps, 1, 1) }; \
            for (int c = 0; c < 3; c++) if (p[c] < worst[c]) worst[c] = p[c]; \
            sum += p[0]; if (idx < 3 || p[0] < 30) printf("encode: frame %d: PSNR Y %.2f U %.2f V %.2f dB\n", idx, p[0], p[1], p[2]); \
            free(keep[idx]); keep[idx] = NULL; } \
        got++; nvg_vdec_release(d, &fr[k]); } } while (0)
    for (int i = 0; i < n && !err; i++) {
        synth(src[0], src[1], stride, w, h, bits, i);
        keep[i] = malloc(stride * h + stride * ((h + 1) / 2)); memcpy(keep[i], src[0], stride * h); memcpy(keep[i] + stride * h, src[1], stride * ((h + 1) / 2));
        const uint8_t *pl[2] = { src[0], src[1] }; size_t st[2] = { stride, stride }; nvg_packet pk;
        if (nvg_venc_encode(e, pl, st, 0, (uint64_t)i, &pk, why, sizeof why)) { printf("encode: frame %d: %s\n", i, why); err = 1; break; }
        bytes += pk.size; keys += pk.key; if (of) fwrite(pk.data, 1, pk.size, of);
        if (nvg_vdec_decode(d, pk.data, pk.size, codec != NVG_VCODEC_AV1, pk.user, fr, &nf, why, sizeof why)) { printf("encode: decode back %d: %s\n", i, why); err = 1; break; }
        ETAKE();
    }
    if (!err) { nvg_vdec_flush(d, fr, &nf, why, sizeof why); ETAKE(); }
    if (of) fclose(of);
    int ok = !err && got == n && worst[0] > 30.0;
    printf("encode %s %d-bit: %d frames in, %d decoded back, %d key, %zu bytes (%.1f kbit/s at 30 fps), PSNR Y avg %.2f worst %.2f, U %.2f, V %.2f: %s\n",
           a[0], bits, n, got, keys, bytes, n ? (double)bytes * 8 * 30 / n / 1000 : 0, got ? sum / got : 0, worst[0], worst[1], worst[2], ok ? "PASS" : "FAIL");
    for (int i = 0; i < n; i++) free(keep[i]);
    free(keep); free(src[0]); free(src[1]); free(dec[0]); free(dec[1]);
    nvg_vdec_destroy(d); nvg_venc_destroy(e);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);   /* every line reaches the file even if a hang gets the process killed */
    if (argc >= 6 && !strcmp(argv[1], "--raw")) return raw_mode(argv + 2);
    const char *rtp = RUNTIME_DEFAULT; int a = 1, a0;
    if (argc > 2 && !strcmp(argv[1], "--runtime")) { rtp = argv[2]; a = 3; }
    if (a + 1 < argc && !strcmp(argv[a], "--dump")) { dump_dir = argv[a + 1]; a += 2; }
    if (a + 2 < argc && !strcmp(argv[a], "--ref")) {
        ref_yuv = slurp(argv[a + 1], &ref_n); ref_first = atoi(argv[a + 2]); a += 3;
        if (!ref_yuv) { printf("cannot read %s\n", argv[a - 2]); return 2; }
    }
    a0 = a;
    if (a >= argc) { fprintf(stderr, "usage: nvgvideo_gpu [--runtime PATH] CLIP...\n"); return 2; }
    void *h = dlopen(rtp, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("dlopen %s: %s\n", rtp, dlerror()); return 1; }
    nvg_result (*open_fn)(const nvg_runtime_open_info *, nvg_runtime **) = (nvg_result (*)(const nvg_runtime_open_info *, nvg_runtime **))dlsym(h, "nvg_runtime_open");
    nvg_result (*vk_fn)(nvg_runtime *, nvg_vk_entry *) = (nvg_result (*)(nvg_runtime *, nvg_vk_entry *))dlsym(h, "nvg_runtime_vk");
    const char *(*err_fn)(const nvg_runtime *) = (const char *(*)(const nvg_runtime *))dlsym(h, "nvg_runtime_error");
    if (!open_fn || !vk_fn || !err_fn) { printf("%s: no nvg_runtime_* exports\n", rtp); return 1; }
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvgvideo-gpu" };
    nvg_result r = open_fn(&oi, &rt);
    if (r) { const char *e = err_fn(rt); printf("nvg_runtime_open %d: %s\n", (int)r, e ? e : "?"); return 1; }
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    if (vk_fn(rt, &ve) || !ve.get_instance_proc_addr) { printf("nvg_runtime_vk: %s\n", err_fn(rt)); return 1; }
    nvg_video *v; char why[512] = "";
    if (nvg_video_open((PFN_vkGetInstanceProcAddr)(void *)ve.get_instance_proc_addr, "nvgvideo-gpu", &v, why, sizeof why)) { printf("nvg_video_open: %s\n", why); return 1; }
    const nvg_video_info *vi = nvg_video_get_info(v);
    printf("device %s, decode family %u ops 0x%x, encode family %u ops 0x%x\n", vi->device_name, vi->decode_family, vi->decode_ops, vi->encode_family, vi->encode_ops);
    static const char *names[4] = { "H.264", "HEVC", "AV1", "VP9" };
    for (int c = 0; c < 4; c++) {
        const nvg_video_codec_info *ci = &vi->dec[c];
        printf("  %s: in_queue %d implemented %d probed %d max %ux%u dpb %u refs %u align %u/%u coincide %d distinct %d formats 0x%x\n", names[c],
               ci->in_queue, ci->implemented, ci->probed, ci->max_width, ci->max_height, ci->max_dpb_slots, ci->max_active_refs,
               ci->bitstream_offset_align, ci->bitstream_size_align, ci->dpb_output_coincide, ci->dpb_output_distinct, ci->formats);
    }
    int fails = 0;
    if (a + 5 <= argc && !strcmp(argv[a], "--encode")) { fails = encode_mode(v, argv + a + 1, argc - a - 1); a = argc; a0 = argc - 1; }
    for (; a < argc; a++) fails += run_clip(v, argv[a]);
    nvg_video_close(v);
    printf("nvgvideo_gpu: %d clips, %d failed: %s\n", argc - a0, fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
