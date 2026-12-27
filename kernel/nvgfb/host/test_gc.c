/*
 * Host unit tests for NVGFramebuffer's gamma, cursor and scanout reserve (nvgfb_gc).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * What this proves: the ramps, the LUT surface layout, the cursor plane and the requests built against the official
 * selected OGKM KAPI, with a recording test double. It does NOT prove anything about the display engine.
 */
#include "nvgfb_gc.h"
#include "nvgfb_cursor_scale.h"
#include "nvgfb_dtrot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

struct fmem { NvU64 size; NvU8 *backing; };
static struct { int mem, surf, maps, applies, commits, refuse_commit, no_vid_fail, allocs, vid_allocs;
                struct NvKmsKapiRequestedModeSetConfig last; struct NvKmsKapiCreateSurfaceParams lastsp; } F;
static int tok;
static struct NvKmsKapiMemory *f_amem(struct NvKmsKapiDevice *d, struct NvKmsKapiAllocateMemoryParams *p)
{
    struct fmem *m; (void)d;
    F.allocs++; if (p->useVideoMemory) F.vid_allocs++;
    if (F.no_vid_fail && p->useVideoMemory) return NULL;
    m = calloc(1, sizeof *m); m->size = p->size; m->backing = calloc(1, (size_t)p->size); F.mem++;
    return (struct NvKmsKapiMemory *)m;
}
static void f_fmem(struct NvKmsKapiDevice *d, struct NvKmsKapiMemory *mm)
{ struct fmem *m = (struct fmem *)mm; (void)d; free(m->backing); free(m); F.mem--; }
static NvBool f_map(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *mm, NvKmsKapiMappingType t, void **va)
{ (void)d; if (t != NVKMS_KAPI_MAPPING_TYPE_KERNEL) return NV_FALSE; *va = ((const struct fmem *)mm)->backing; F.maps++; return NV_TRUE; }
static void f_unmap(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *mm, NvKmsKapiMappingType t, const void *va)
{ (void)d; (void)mm; (void)t; (void)va; F.maps--; }
static struct NvKmsKapiSurface *f_csurf(struct NvKmsKapiDevice *d, struct NvKmsKapiCreateSurfaceParams *p)
{ (void)d; F.lastsp = *p; F.surf++; return (struct NvKmsKapiSurface *)calloc(1, 8); }
static void f_dsurf(struct NvKmsKapiDevice *d, struct NvKmsKapiSurface *s) { (void)d; free(s); F.surf--; }
static NvBool f_apply(struct NvKmsKapiDevice *d, const struct NvKmsKapiRequestedModeSetConfig *c,
                      struct NvKmsKapiModeSetReplyConfig *r, const NvBool commit)
{
    (void)d; F.applies++; F.last = *c;
    if (commit) { F.commits++; if (F.refuse_commit) { r->flipResult = NV_KMS_FLIP_RESULT_IN_PROGRESS; return NV_FALSE; } }
    r->flipResult = NV_KMS_FLIP_RESULT_SUCCESS;
    return NV_TRUE;
}

static struct NvKmsKapiFunctionsTable T;

static struct nvgfb_dev *mkdev(int lit)
{
    struct nvgfb_dev *d = calloc(1, sizeof *d);
    d->k = &T; d->dev = (struct NvKmsKapiDevice *)&tok;
    d->caps.has_vidmem = 1; d->caps.max_cursor = 256;
    d->caps.cursor_comp_modes = 1u << NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA;
    d->caps.cursor_formats = 1ull << NvKmsSurfaceMemoryFormatA8R8G8B8;
    d->ndisplays = 1; d->active_disp = NVGFB_NO_INDEX; d->mode = NVGFB_NO_INDEX;
    d->disp[0].handle = 0x100; d->disp[0].nmodes = 1; d->disp[0].connected = 1;
    d->disp[0].modes[0].width = 1920; d->disp[0].modes[0].height = 1080;
    if (lit) { d->active_disp = 0; d->mode = 0; d->head = 1; d->head_on = 1; }
    return d;
}

static void t_pure(void)
{
    struct NvKmsLutRamps *r = calloc(1, sizeof *r);
    NvU8 lin[256], dark[3 * 16]; NvU16 w16[2 * 64];
    NvU32 i;
    for (i = 0; i < 256; i++) lin[i] = (NvU8)i;
    CHECK(nvgfb_gamma_ramps(r, 1, 256, 8, lin) == 0);
    CHECK(r->red[0] == 0 && r->red[1023] == 65535);
    CHECK(r->red[512] == r->green[512] && r->green[512] == r->blue[512]);
    { int mono = 1; for (i = 1; i < 1024; i++) if (r->red[i] < r->red[i - 1]) mono = 0; CHECK(mono); }
    CHECK(r->red[512] > 32000 && r->red[512] < 33500);
    for (i = 0; i < 16; i++) { dark[i] = (NvU8)(i * 17); dark[16 + i] = 0; dark[32 + i] = (NvU8)(255 - i * 17); }
    CHECK(nvgfb_gamma_ramps(r, 3, 16, 8, dark) == 0);
    CHECK(r->red[1023] == 65535 && r->green[0] == 0 && r->green[1023] == 0 && r->blue[0] == 65535 && r->blue[1023] == 0);
    for (i = 0; i < 64; i++) { w16[i] = (NvU16)(i * 1023 / 63 * 64); w16[64 + i] = 0; }
    CHECK(nvgfb_gamma_ramps(r, 1, 64, 16, w16) == 0);
    CHECK(r->red[1023] == 65535 || r->red[1023] > 65400);
    CHECK(nvgfb_gamma_ramps(r, 2, 16, 8, dark) == -1);
    CHECK(nvgfb_gamma_ramps(r, 1, 1, 8, dark) == -1);
    CHECK(nvgfb_gamma_ramps(r, 1, 4097, 8, dark) == -1);
    CHECK(nvgfb_gamma_ramps(r, 1, 16, 0, dark) == -1);
    CHECK(nvgfb_gamma_ramps(r, 1, 16, 17, dark) == -1);
    CHECK(nvgfb_gamma_ramps(r, 1, 16, 8, NULL) == -1);
    { NvU8 z[3 * 16]; memset(z, 0, sizeof z);
      CHECK(nvgfb_gamma_all_zero(3, 16, 8, z) == 1); z[47] = 1; CHECK(nvgfb_gamma_all_zero(3, 16, 8, z) == 0);
      CHECK(nvgfb_gamma_all_zero(2, 16, 8, z) == 0); }
    CHECK(nvgfb_olut_bytes() % 256 == 0 && nvgfb_olut_bytes() >= (4 + 1025) * 8);
    { NvU64 n = nvgfb_olut_bytes(); NvU16 *lut = calloc(1, (size_t)n);
      memset(lut, 0xff, (size_t)n);
      nvgfb_gamma_ramps(r, 1, 256, 8, lin);
      nvgfb_olut_fill(lut, r);
      CHECK(lut[0] == 0 && lut[15] == 0);                                  /* header zero */
      CHECK(lut[16] == r->red[0] && lut[17] == r->green[0] && lut[18] == r->blue[0] && lut[19] == 0);
      CHECK(lut[(4 + 1023) * 4] == 65535);
      CHECK(memcmp(lut + (4 + 1024) * 4, lut + (4 + 1023) * 4, 8) == 0);   /* the 1025th entry repeats the last */
      free(lut); }
    free(r);
    { NvU32 px[4 * 4]; NvU32 out[8 * 8]; memset(px, 0, sizeof px);
      px[0] = 0x80ff8040u; px[1] = 0xff102030u; px[2] = 0x00ffffffu;
      CHECK(nvgfb_cursor_pack(out, 8, px, 4, 4) == 0);
      CHECK(out[0] == 0x80804020u);                 /* a=0x80: r 255*128/255=128, g 128*128+127/255=64, b 64*128/255=32 */
      CHECK(out[1] == 0xff102030u);
      CHECK(out[2] == 0 && out[8] == 0 && out[7] == 0 && out[63] == 0);
      CHECK(nvgfb_cursor_pack(out, 8, px, 9, 4) == -1);
      CHECK(nvgfb_cursor_pack(out, 8, px, 4, 0) == -1);
      CHECK(nvgfb_cursor_pack(out, 512, px, 4, 4) == -1);
      CHECK(nvgfb_cursor_pack(NULL, 8, px, 4, 4) == -1); }
    CHECK(nvgfb_cursor_dim(256) == 256 && nvgfb_cursor_dim(255) == 128 && nvgfb_cursor_dim(64) == 64 &&
          nvgfb_cursor_dim(33) == 32 && nvgfb_cursor_dim(31) == 0 && nvgfb_cursor_dim(1024) == 256);
    CHECK(nvgfb_cursor_clamp(40000) == 32767 && nvgfb_cursor_clamp(-40000) == -32768 && nvgfb_cursor_clamp(-5) == -5);
    CHECK(nvgfb_scanout_bytes32(3840, 2160, 256) == 33226752ull);
    CHECK(nvgfb_scanout_bytes32(0, 10, 256) == 0 && nvgfb_scanout_bytes32(10, 10, 100) == 0);
    CHECK(nvgfb_scanout_reserve(8ull << 20, 0, 256) == 33226752ull);           /* the 1080p placeholder gets the floor */
    CHECK(nvgfb_scanout_reserve(60ull << 20, 0, 256) == (60ull << 20));        /* a larger list keeps its size */
    CHECK(nvgfb_scanout_reserve(0, 70ull << 20, 256) == (70ull << 20));
    CHECK(nvgfb_scanout_fits(3440, 1440, 256, 33226752ull) == NV_TRUE);
    CHECK(nvgfb_scanout_fits(5120, 2880, 256, 33226752ull) == NV_FALSE);
    CHECK(nvgfb_scanout_fits(0, 0, 256, 33226752ull) == NV_FALSE);
}

static void t_gamma(void)
{
    struct nvgfb_dev *d = mkdev(0);
    struct nvgfb_gc *g = calloc(1, sizeof *g);
    NvU8 lin[256]; NvU32 i, ap = 9;
    struct NvKmsKapiSurface *first;
    for (i = 0; i < 256; i++) lin[i] = (NvU8)i;
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_ERR_ARGS);       /* nothing attached */
    nvgfb_gc_attach(d, g);
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_OK && ap == 0 && F.applies == 0 && g->gamma_on);  /* not lit: stored */
    CHECK(nvgfb_gc_set_gamma(d, 7, 256, 8, lin, &ap) == NVGFB_ERR_ARGS);
    d->active_disp = 0; d->mode = 0; d->head = 1; d->head_on = 1;
    F.applies = F.commits = 0;
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_OK && ap == 1);
    CHECK(F.applies == 2 && F.commits == 1);                                    /* validate, then commit */
    {   const struct NvKmsKapiHeadRequestedConfig *h = &F.last.headRequestedConfig[1];
        CHECK(F.last.headsMask == 2);
        CHECK(h->flags.olutChanged && h->modeSetConfig.olut.enabled && h->modeSetConfig.olut.lutEntries == 1025);
        CHECK(h->modeSetConfig.olut.lutSurface == g->olut[0].surf && h->modeSetConfig.olut.vssSegments == 0);
        CHECK(!h->flags.modeChanged && !h->flags.activeChanged && !h->flags.displaysChanged);
        CHECK(h->modeSetConfig.bActive && h->modeSetConfig.numDisplays == 1 && h->modeSetConfig.displays[0] == 0x100);
        CHECK(h->modeSetConfig.olutFpNormScale == NVKMS_OLUT_FP_NORM_SCALE_DEFAULT);
        CHECK(!h->layerRequestedConfig[0].flags.surfaceChanged && !h->cursorRequestedConfig.flags.surfaceChanged); }
    CHECK(F.lastsp.format == NvKmsSurfaceMemoryFormatR16G16B16A16 && F.lastsp.height == 1 && F.lastsp.width == 1029);
    CHECK(F.vid_allocs >= 1);
    first = g->olut_cur;
    CHECK(((NvU16 *)g->olut[0].kva)[(4 + 1023) * 4] == 65535);
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_OK && g->olut_cur != first && g->olut_cur == g->olut[1].surf);
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_OK && g->olut_cur == first);   /* two slots alternate */
    CHECK(g->gamma_commits == 3 && F.surf == 2 && F.mem == 2);
    F.refuse_commit = 1;
    { struct NvKmsKapiSurface *keep = g->olut_cur;
      CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_ERR_COMMIT && ap == 0);
      CHECK(g->olut_cur == keep && g->gamma_fails == 1); }                      /* a failed commit keeps the previous LUT */
    F.refuse_commit = 0;
    {   struct NvKmsKapiRequestedModeSetConfig c; memset(&c, 0, sizeof c);       /* a modeset carries the LUT */
        nvgfb_gc_decorate(d, &c.headRequestedConfig[1]);
        CHECK(c.headRequestedConfig[1].modeSetConfig.olut.lutSurface == g->olut_cur && c.headRequestedConfig[1].flags.olutChanged); }
    nvgfb_gc_release(d);
    CHECK(F.surf == 0 && F.mem == 0 && F.maps == 0 && d->gc == NULL);
    free(g);
    /* no video memory: falls back to system memory */
    g = calloc(1, sizeof *g); nvgfb_gc_attach(d, g); F.no_vid_fail = 1; F.allocs = F.vid_allocs = 0;
    CHECK(nvgfb_gc_set_gamma(d, 1, 256, 8, lin, &ap) == NVGFB_OK && ap == 1 && F.vid_allocs == 1 && F.allocs == 2);
    F.no_vid_fail = 0; nvgfb_gc_release(d); free(g); free(d);
    CHECK(F.surf == 0 && F.mem == 0);
}

static void t_cursor(void)
{
    struct nvgfb_dev *d = mkdev(1);
    struct nvgfb_gc *g = calloc(1, sizeof *g);
    NvU32 px[32 * 32];
    NvU32 i;
    const struct NvKmsKapiCursorRequestedConfig *cr;
    for (i = 0; i < 32 * 32; i++) px[i] = 0xff00ff00u;
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_ERR_ARGS);              /* not attached */
    nvgfb_gc_attach(d, g);
    d->caps.cursor_comp_modes = 0;
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_ERR_UNSUPPORTED && F.mem == 0);
    d->caps.cursor_comp_modes = 1u << NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA;
    d->caps.cursor_formats = 0;
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_ERR_UNSUPPORTED);
    d->caps.cursor_formats = 1ull << NvKmsSurfaceMemoryFormatA8R8G8B8;
    d->caps.max_cursor = 16;
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_ERR_UNSUPPORTED);
    d->caps.max_cursor = 256;
    F.applies = F.commits = 0;
    /* image while hidden: stored, plane made, a commit that names no surface yet */
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_OK && g->cdim == 256 && g->csurf && g->c_have_image);
    CHECK(F.lastsp.format == NvKmsSurfaceMemoryFormatA8R8G8B8 && F.lastsp.width == 256 && F.lastsp.planes[0].pitch == 1024);
    CHECK(((NvU32 *)g->ckva)[0] == 0xff00ff00u && ((NvU32 *)g->ckva)[32] == 0);
    cr = &F.last.headRequestedConfig[1].cursorRequestedConfig;
    CHECK(cr->flags.surfaceChanged && cr->surface == NULL);                      /* not visible: names NULL */
    CHECK(nvgfb_gc_cursor_state(d, 100, 50, NV_TRUE) == NVGFB_OK);
    CHECK(cr->flags.surfaceChanged && cr->surface == g->csurf && cr->dstX == 100 && cr->dstY == 50 &&
          cr->compParams.compMode == NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA && cr->flags.dstXYChanged);
    {   int before = F.commits;
        CHECK(nvgfb_gc_cursor_state(d, 100, 50, NV_TRUE) == NVGFB_OK && F.commits == before);   /* same state: nothing sent */
        CHECK(nvgfb_gc_cursor_state(d, 120, 60, NV_TRUE) == NVGFB_OK && F.commits == before + 1);
        CHECK(!cr->flags.surfaceChanged && cr->flags.dstXYChanged && cr->dstX == 120 && cr->dstY == 60);   /* a move: position alone */
        CHECK(!F.last.headRequestedConfig[1].flags.modeChanged && !F.last.headRequestedConfig[1].layerRequestedConfig[0].flags.surfaceChanged); }
    CHECK(nvgfb_gc_cursor_state(d, -40000, 99999, NV_TRUE) == NVGFB_OK && cr->dstX == -32768 && cr->dstY == 32767);
    CHECK(nvgfb_gc_cursor_state(d, 5, 5, NV_FALSE) == NVGFB_OK && cr->flags.surfaceChanged && cr->surface == NULL);
    { struct NvKmsKapiRequestedModeSetConfig c; memset(&c, 0, sizeof c);
      nvgfb_gc_decorate(d, &c.headRequestedConfig[1]);
      CHECK(c.headRequestedConfig[1].cursorRequestedConfig.surface == NULL);      /* hidden: not carried */
      nvgfb_gc_cursor_state(d, 7, 8, NV_TRUE);
      nvgfb_gc_decorate(d, &c.headRequestedConfig[1]);
      CHECK(c.headRequestedConfig[1].cursorRequestedConfig.surface == g->csurf && c.headRequestedConfig[1].cursorRequestedConfig.dstX == 7); }
    /* a new image names the surface again */
    CHECK(nvgfb_gc_cursor_image(d, px, 16, 16, 0, 0) == NVGFB_OK && cr->flags.surfaceChanged && cr->surface == g->csurf);
    CHECK(((NvU32 *)g->ckva)[16] == 0);                                           /* the old image is cleared */
    /* a refused commit: the image is dropped */
    F.refuse_commit = 1;
    CHECK(nvgfb_gc_cursor_image(d, px, 16, 16, 0, 0) == NVGFB_ERR_UNSUPPORTED && !g->c_have_image && g->cursor_fails >= 1);
    F.refuse_commit = 0;
    CHECK(nvgfb_gc_cursor_image(d, px, 300, 300, 0, 0) == NVGFB_ERR_SIZE && !g->c_have_image);
    nvgfb_gc_cursor_state(d, 1, 1, NV_TRUE);
    CHECK(nvgfb_gc_cursor_image(d, px, 32, 32, 0, 0) == NVGFB_OK);
    nvgfb_gc_cursor_drop_image(d);
    CHECK(!g->c_have_image && cr->surface == NULL && cr->flags.surfaceChanged);
    /* head off: nothing is sent */
    d->head_on = 0;
    { int before = F.applies; CHECK(nvgfb_gc_cursor_state(d, 9, 9, NV_TRUE) == NVGFB_ERR_UNSUPPORTED && F.applies == before); }
    nvgfb_gc_release(d);
    CHECK(F.surf == 0 && F.mem == 0 && F.maps == 0);
    free(g); free(d);
}

/* HiDPI: a 3840x2160 desktop on the 1920x1080 raster; the plane is on the raster. */
static void t_cursor_hidpi(void)
{
    struct nvgfb_dev *d = mkdev(1);
    struct nvgfb_gc *g = calloc(1, sizeof *g);
    static NvU32 px[64 * 64];
    const struct NvKmsKapiCursorRequestedConfig *cr = &F.last.headRequestedConfig[1].cursorRequestedConfig;
    NvU32 i;
    for (i = 0; i < 64 * 64; i++) px[i] = 0xffffffffu;
    nvgfb_gc_attach(d, g);
    d->desk_w = 3840; d->desk_h = 2160;
    CHECK(nvgfb_gc_cursor_image(d, px, 64, 64, 10, 20) == NVGFB_OK);
    CHECK(((NvU32 *)g->ckva)[31] == 0xffffffffu && ((NvU32 *)g->ckva)[32] == 0 && ((NvU32 *)g->ckva)[32 * 256] == 0);
    CHECK(g->c_phx == 5 && g->c_phy == 10);
    /* hot spot at desktop (210,120) -> raster (105,60); origin = that minus the scaled hot spot */
    CHECK(nvgfb_gc_cursor_state(d, 200, 100, NV_TRUE) == NVGFB_OK && cr->dstX == 100 && cr->dstY == 50);
    /* back to a plain desktop: the same image at its own size, the position unscaled */
    d->desk_w = d->desk_h = 0;
    nvgfb_gc_modeset_done(d);
    CHECK(((NvU32 *)g->ckva)[63] == 0xffffffffu && ((NvU32 *)g->ckva)[63 * 256] == 0xffffffffu);
    CHECK(cr->dstX == 200 && cr->dstY == 100 && cr->flags.surfaceChanged);
    d->desk_w = 3840; d->desk_h = 2160;
    nvgfb_gc_modeset_done(d);
    CHECK(((NvU32 *)g->ckva)[32] == 0 && cr->dstX == 100 && cr->dstY == 50);
    CHECK(nvgfb_cursor_len(56, 3840, 5120) == 42 && nvgfb_cursor_len(1, 1000, 8000) == 1);
    nvgfb_gc_release(d);
    free(g); free(d);
}

static void t_vrr(void)
{
    struct nvgfb_dev *d = mkdev(0);
    struct nvgfb_gc *g = calloc(1, sizeof *g);
    nvgfb_gc_attach(d, g);
    CHECK(nvgfb_gc_set_vrr(d, NV_TRUE) == NVGFB_OK && g->vrr_on == 1);          /* not lit: stored for the next modeset */
    { struct NvKmsKapiRequestedModeSetConfig c; memset(&c, 0, sizeof c);
      nvgfb_gc_decorate(d, &c.headRequestedConfig[1]);
      CHECK(c.headRequestedConfig[1].modeSetConfig.vrrEnabled && c.headRequestedConfig[1].flags.vrrEnabledChanged); }
    d->active_disp = 0; d->mode = 0; d->head = 1; d->head_on = 1;
    d->disp[0].vrr = 0;
    CHECK(nvgfb_gc_set_vrr(d, NV_TRUE) == NVGFB_ERR_UNSUPPORTED);                /* lit, display without VRR */
    d->disp[0].vrr = 1;
    F.commits = 0;
    CHECK(nvgfb_gc_set_vrr(d, NV_TRUE) == NVGFB_OK && F.commits == 0);           /* already on: nothing sent */
    CHECK(nvgfb_gc_set_vrr(d, NV_FALSE) == NVGFB_OK && F.commits == 1 && g->vrr_on == 0);
    CHECK(!F.last.headRequestedConfig[1].modeSetConfig.vrrEnabled && F.last.headRequestedConfig[1].flags.vrrEnabledChanged);
    CHECK(!F.last.headRequestedConfig[1].flags.modeChanged);
    CHECK(nvgfb_gc_set_vrr(d, NV_TRUE) == NVGFB_OK && F.commits == 2 && F.last.headRequestedConfig[1].modeSetConfig.vrrEnabled);
    F.refuse_commit = 1;
    CHECK(nvgfb_gc_set_vrr(d, NV_FALSE) == NVGFB_ERR_COMMIT && g->vrr_on == 1);   /* a refused commit changes nothing */
    F.refuse_commit = 0;
    nvgfb_gc_release(d); free(g); free(d);
}

/* rotation composited by WindowServer: image, hot spot and position turned into the raster */
static void t_cursor_turn(void)
{
    struct nvgfb_dev *d = mkdev(1);
    struct nvgfb_gc *g = calloc(1, sizeof *g);
    NvU32 px[4 * 2];
    const struct NvKmsKapiCursorRequestedConfig *cr = &F.last.headRequestedConfig[1].cursorRequestedConfig;
    NvU32 i, *k;
    for (i = 0; i < 8; i++) px[i] = 0xff000000u | (i + 1);
    nvgfb_gc_attach(d, g);
    CHECK(nvgfb_gc_cursor_image(d, px, 4, 2, 1, 0) == NVGFB_OK);
    const NvS32 W = (NvS32)d->disp[d->active_disp].modes[d->mode].width, H = (NvS32)d->disp[d->active_disp].modes[d->mode].height;
    nvgfb_gc_set_turn(d, NVGFB_TURN_SWAP | NVGFB_TURN_INVX);                       /* 90 */
    CHECK(nvgfb_gc_cursor_state(d, 100, 50, NV_TRUE) == NVGFB_OK);
    k = (NvU32 *)g->ckva;
    CHECK(k[0] == 0xff000004u && k[1] == 0xff000008u && k[256 * 3] == 0xff000001u && k[256 * 3 + 1] == 0xff000005u && k[2] == 0);
    CHECK(g->c_phx == 0 && g->c_phy == 2);                                         /* source pixel (1,0) */
    CHECK(cr->dstX == 50 && cr->dstY == H - 1 - 101 - 2);
    nvgfb_gc_set_turn(d, NVGFB_TURN_INVX | NVGFB_TURN_INVY);                       /* 180 */
    CHECK(k[0] == 0xff000008u && k[3] == 0xff000005u && k[256] == 0xff000004u && g->c_phx == 2 && g->c_phy == 1);
    CHECK(nvgfb_gc_cursor_state(d, 101, 50, NV_TRUE) == NVGFB_OK && cr->dstX == W - 1 - 102 - 2 && cr->dstY == H - 1 - 50 - 1);
    nvgfb_gc_set_turn(d, NVGFB_TURN_SWAP | NVGFB_TURN_INVY);                       /* 270 */
    CHECK(k[0] == 0xff000005u && k[1] == 0xff000001u && k[256 * 3 + 1] == 0xff000004u && g->c_phx == 1 && g->c_phy == 1);
    nvgfb_gc_set_turn(d, 0);
    CHECK(k[0] == 0xff000001u && nvgfb_gc_cursor_state(d, 100, 50, NV_TRUE) == NVGFB_OK && cr->dstX == 100 && cr->dstY == 50);
    CHECK(nvgfb_probe_options(0x400u | (0x3u << 16)) == (0x400u | (0x30u << 16)) &&
          nvgfb_probe_options(0x400u | (0x60u << 16)) == (0x400u | (0x60u << 16)) && nvgfb_probe_options(0x3u << 16) == (0x3u << 16));
    nvgfb_gc_release(d); free(g); free(d);
}

int main(void)
{
    T.versionString = NVGFB_KAPI_VERSION;
    T.allocateMemory = f_amem; T.freeMemory = f_fmem; T.mapMemory = f_map; T.unmapMemory = f_unmap;
    T.createSurface = f_csurf; T.destroySurface = f_dsurf; T.applyModeSetConfig = f_apply;
    t_pure(); t_gamma(); t_cursor(); t_cursor_hidpi(); t_cursor_turn(); t_vrr();
    printf("nvgfb gc: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
