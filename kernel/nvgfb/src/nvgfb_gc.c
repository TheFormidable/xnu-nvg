/*
 * NVGFramebuffer: gamma (output LUT), hardware cursor and scanout reserve. See nvgfb_gc.h.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvgfb_gc.h"
#include "nvgfb_cursor_scale.h"

static void zz(void *p, unsigned long n) { unsigned char *c = (unsigned char *)p; while (n--) *c++ = 0; }

/* ---- gamma ---------------------------------------------------------------------------------------------------- */

static NvU32 clut_at(const void *data, NvU32 width, NvU32 idx)
{
    return width <= 8 ? (NvU32)((const NvU8 *)data)[idx] : (NvU32)((const NvU16 *)data)[idx];
}

static int clut_ok(NvU32 channels, NvU32 count, NvU32 width, const void *data)
{
    return data && (channels == 1 || channels == 3) && count >= 2 && count <= 4096 && width >= 1 && width <= 16;
}

int nvgfb_gamma_ramps(struct NvKmsLutRamps *out, NvU32 channels, NvU32 count, NvU32 width, const void *data)
{
    NvU16 *o[3];
    NvU32 c, i;
    const NvU32 maxin = (1u << width) - 1u, n = NVKMS_LUT_ARRAY_SIZE;
    if (!out || !clut_ok(channels, count, width, data)) return -1;
    o[0] = out->red; o[1] = out->green; o[2] = out->blue;
    for (c = 0; c < 3; c++) {
        const NvU32 src = channels == 3 ? c : 0;
        for (i = 0; i < n; i++) {
            const NvU64 pos = (NvU64)i * (count - 1) * 65536u / (n - 1);      /* 16.16 position in the source table */
            const NvU32 k = (NvU32)(pos >> 16), f = (NvU32)(pos & 0xffffu);
            const NvU32 k1 = k + 1 < count ? k + 1 : k;
            const NvU64 a = clut_at(data, width, src * count + k), b = clut_at(data, width, src * count + k1);
            NvU64 v = (a * (65536u - f) + b * f) >> 16;                       /* in the source's range */
            if (v > maxin) v = maxin;
            o[c][i] = (NvU16)(v * 65535u / maxin);
        }
    }
    return 0;
}

int nvgfb_gamma_all_zero(NvU32 channels, NvU32 count, NvU32 width, const void *data)
{
    NvU32 c, i;
    if (!clut_ok(channels, count, width, data)) return 0;
    for (c = 0; c < (channels == 3 ? 3u : 1u); c++)
        for (i = 0; i < count; i++)
            if (clut_at(data, width, c * count + i)) return 0;
    return 1;
}

NvU64 nvgfb_olut_bytes(void)
{
    const NvU64 hdr = NVKMS_LUT_VSS_HEADER_SIZE / NVKMS_LUT_CAPS_LUT_ENTRY_SIZE;
    return ((hdr + NVGFB_LUT_ENTRIES) * NVKMS_LUT_CAPS_LUT_ENTRY_SIZE + 255u) & ~(NvU64)255u;
}

void nvgfb_olut_fill(void *kva, const struct NvKmsLutRamps *r)
{
    volatile NvU16 *lut = (volatile NvU16 *)kva;
    const NvU32 hdr = (NvU32)(NVKMS_LUT_VSS_HEADER_SIZE / NVKMS_LUT_CAPS_LUT_ENTRY_SIZE);
    NvU32 i, c;
    for (i = 0; i < hdr * 4u; i++) lut[i] = 0;
    for (i = 0; i < NVKMS_LUT_ARRAY_SIZE; i++) {
        volatile NvU16 *e = lut + (unsigned long)(hdr + i) * 4u;
        e[0] = r->red[i]; e[1] = r->green[i]; e[2] = r->blue[i]; e[3] = 0;
    }
    {
        volatile NvU16 *last = lut + (unsigned long)(hdr + NVGFB_LUT_ENTRIES - 1) * 4u, *prev = last - 4;
        for (c = 0; c < 4; c++) last[c] = prev[c];
    }
}

void nvgfb_head_olut(struct NvKmsKapiHeadRequestedConfig *h, struct NvKmsKapiSurface *olut)
{
    h->modeSetConfig.olut.enabled = olut ? NV_TRUE : NV_FALSE;
    h->modeSetConfig.olut.lutSurface = olut;
    h->modeSetConfig.olut.offset = 0;
    h->modeSetConfig.olut.vssSegments = 0;
    h->modeSetConfig.olut.lutEntries = olut ? NVGFB_LUT_ENTRIES : 0;
    h->flags.olutChanged = NV_TRUE;
}

/* ---- cursor --------------------------------------------------------------------------------------------------- */

int nvgfb_cursor_pack(NvU32 *dst, NvU32 dim, const NvU32 *src, NvU32 w, NvU32 h)
{
    NvU32 x, y;
    if (!dst || !src || !w || !h || w > dim || h > dim || dim > NVGFB_CURSOR_MAX_DIM) return -1;
    zz(dst, (unsigned long)dim * dim * sizeof *dst);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const NvU32 p = src[y * w + x], a = p >> 24;
            const NvU32 r = (((p >> 16) & 255u) * a + 127u) / 255u;
            const NvU32 g = (((p >> 8) & 255u) * a + 127u) / 255u;
            const NvU32 b = ((p & 255u) * a + 127u) / 255u;
            dst[y * dim + x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    return 0;
}

NvU32 nvgfb_cursor_dim(NvU32 max_cursor_px)
{
    NvU32 dim = NVGFB_CURSOR_MIN_DIM;
    if (max_cursor_px < NVGFB_CURSOR_MIN_DIM) return 0;
    while (dim * 2 <= max_cursor_px && dim * 2 <= NVGFB_CURSOR_MAX_DIM) dim *= 2;
    return dim;
}

NvS16 nvgfb_cursor_clamp(NvS32 v)
{
    if (v < -32768) return (NvS16)-32768;
    if (v > 32767) return (NvS16)32767;
    return (NvS16)v;
}

/* ---- scanout reserve ------------------------------------------------------------------------------------------ */

NvU64 nvgfb_scanout_bytes32(NvU32 w, NvU32 h, NvU32 align)
{
    NvU64 pitch;
    if (!w || !h || !align || (align & (align - 1u))) return 0;
    pitch = ((NvU64)w * 4u + align - 1u) & ~((NvU64)align - 1u);
    return (pitch * h + 0xffffu) & ~(NvU64)0xffffu;
}

NvU64 nvgfb_scanout_reserve(NvU64 modes, NvU64 boot, NvU32 align)
{
    NvU64 r = modes > boot ? modes : boot;
    const NvU64 fl = nvgfb_scanout_bytes32(NVGFB_RESERVE_FLOOR_W, NVGFB_RESERVE_FLOOR_H, align);
    return r > fl ? r : fl;
}

NvBool nvgfb_scanout_fits(NvU32 w, NvU32 h, NvU32 align, NvU64 allocated)
{
    const NvU64 need = nvgfb_scanout_bytes32(w, h, align);
    return need && need <= allocated ? NV_TRUE : NV_FALSE;
}

/* ---- state ---------------------------------------------------------------------------------------------------- */

void nvgfb_gc_attach(struct nvgfb_dev *d, struct nvgfb_gc *g)
{
    if (!d || !g) return;
    zz(g, sizeof *g);
    d->gc = g;
}

/* One commit that touches only what the caller flagged. Not nvgfb_apply: its notifier arming belongs to a primary
 * flip and would reset the slot of one that is pending. */
static enum nvgfb_status gc_commit(struct nvgfb_dev *d, enum NvKmsFlipResult *fr)
{
    struct NvKmsKapiModeSetReplyConfig *reply = &d->reply;
    if (fr) *fr = NV_KMS_FLIP_RESULT_INVALID_PARAMS;
    if (!d->k->applyModeSetConfig) return NVGFB_ERR_ARGS;
    zz(reply, sizeof *reply);
    if (!d->k->applyModeSetConfig(d->dev, &d->cfg, reply, NV_FALSE)) {
        if (fr) *fr = reply->flipResult;
        d->last = NVGFB_ERR_VALIDATE; d->last_step = "gc: validate";
        return NVGFB_ERR_VALIDATE;
    }
    zz(reply, sizeof *reply);
    if (!d->k->applyModeSetConfig(d->dev, &d->cfg, reply, NV_TRUE)) {
        if (fr) *fr = reply->flipResult;
        d->last = NVGFB_ERR_COMMIT; d->last_step = "gc: commit";
        return NVGFB_ERR_COMMIT;
    }
    if (fr) *fr = reply->flipResult;
    return NVGFB_OK;
}

static int gc_lit(const struct nvgfb_dev *d)
{
    return d->head_on && d->active_disp != NVGFB_NO_INDEX && d->active_disp < d->ndisplays &&
           d->mode != NVGFB_NO_INDEX && d->mode < d->disp[d->active_disp].nmodes && d->head < NVKMS_KAPI_MAX_HEADS;
}

/* cfg = the head's current state and nothing flagged. */
static struct NvKmsKapiHeadRequestedConfig *gc_head_cfg(struct nvgfb_dev *d)
{
    struct NvKmsKapiHeadRequestedConfig *h;
    const struct nvgfb_display *p = &d->disp[d->active_disp];
    zz(&d->cfg, sizeof d->cfg);
    d->cfg.headsMask = 1u << d->head;
    h = &d->cfg.headRequestedConfig[d->head];
    h->modeSetConfig.bActive = NV_TRUE;
    h->modeSetConfig.numDisplays = 1;
    h->modeSetConfig.displays[0] = p->handle;
    h->modeSetConfig.mode = p->modes[d->mode].kmode;
    h->modeSetConfig.colorFormat = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_UNKNOWN;
    h->modeSetConfig.colorBpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_UNKNOWN;
    h->modeSetConfig.olutFpNormScale = NVKMS_OLUT_FP_NORM_SCALE_DEFAULT;
    return h;
}

static void olut_free(struct nvgfb_dev *d, struct nvgfb_gc *g, int i)
{
    if (g->olut[i].surf) d->k->destroySurface(d->dev, g->olut[i].surf);
    if (g->olut[i].kva && g->olut[i].mem) d->k->unmapMemory(d->dev, g->olut[i].mem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, g->olut[i].kva);
    if (g->olut[i].mem) d->k->freeMemory(d->dev, g->olut[i].mem);
    g->olut[i].surf = 0; g->olut[i].kva = 0; g->olut[i].mem = 0;
}

static int olut_make(struct nvgfb_dev *d, struct nvgfb_gc *g, int i)
{
    int vid;
    const NvU64 bytes = nvgfb_olut_bytes();
    for (vid = d->caps.has_vidmem ? 1 : 0; vid >= 0; vid--) {
        struct NvKmsKapiAllocateMemoryParams mp;
        struct NvKmsKapiCreateSurfaceParams sp;
        NvU8 compressible = 0;
        struct NvKmsKapiMemory *m;
        struct NvKmsKapiSurface *s;
        void *kva = 0;
        zz(&mp, sizeof mp); zz(&sp, sizeof sp);
        mp.layout = NvKmsSurfaceMemoryLayoutPitch;
        mp.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
        mp.size = bytes;
        mp.useVideoMemory = vid ? NV_TRUE : NV_FALSE;
        mp.compressible = &compressible;
        m = d->k->allocateMemory(d->dev, &mp);
        if (!m) continue;
        if (!d->k->mapMemory(d->dev, m, NVKMS_KAPI_MAPPING_TYPE_KERNEL, &kva) || !kva) { d->k->freeMemory(d->dev, m); continue; }
        sp.format = NvKmsSurfaceMemoryFormatR16G16B16A16;
        sp.width = (NvU32)(NVKMS_LUT_VSS_HEADER_SIZE / NVKMS_LUT_CAPS_LUT_ENTRY_SIZE) + NVGFB_LUT_ENTRIES;
        sp.height = 1;
        sp.planes[0].memory = m; sp.planes[0].offset = 0; sp.planes[0].pitch = (NvU32)bytes;
        s = d->k->createSurface(d->dev, &sp);
        if (!s) { d->k->unmapMemory(d->dev, m, NVKMS_KAPI_MAPPING_TYPE_KERNEL, kva); d->k->freeMemory(d->dev, m); continue; }
        g->olut[i].mem = m; g->olut[i].kva = kva; g->olut[i].surf = s;
        return 1;
    }
    return 0;
}

enum nvgfb_status nvgfb_gc_set_gamma(struct nvgfb_dev *d, NvU32 channels, NvU32 count, NvU32 width, const void *data,
                                     NvU32 *applied)
{
    struct nvgfb_gc *g;
    struct NvKmsKapiHeadRequestedConfig *h;
    enum NvKmsFlipResult fr;
    enum nvgfb_status s;
    NvU32 slot;
    if (applied) *applied = 0;
    if (!d || !d->gc || !d->k) return NVGFB_ERR_ARGS;
    g = d->gc;
    if (nvgfb_gamma_ramps(&g->ramps, channels, count, width, data)) return NVGFB_ERR_ARGS;
    g->gamma_on = 1;
    if (!gc_lit(d)) return NVGFB_OK;                       /* the next modeset carries the table */
    slot = g->olut_next & 1u;
    if (!g->olut[slot].surf && !olut_make(d, g, (int)slot)) { g->gamma_fails++; return NVGFB_ERR_MEMORY; }
    nvgfb_olut_fill(g->olut[slot].kva, &g->ramps);
    h = gc_head_cfg(d);
    nvgfb_head_olut(h, g->olut[slot].surf);
    s = gc_commit(d, &fr);
    if (s != NVGFB_OK) { g->gamma_fails++; return s; }
    g->gamma_commits++;
    g->olut_cur = g->olut[slot].surf;
    g->olut_next = slot ^ 1u;
    if (applied) *applied = 1;
    return NVGFB_OK;
}

/* ---- cursor commits --------------------------------------------------------------------------------------------- */

static int cursor_plane(struct nvgfb_dev *d, struct nvgfb_gc *g)
{
    struct NvKmsKapiAllocateMemoryParams mp;
    struct NvKmsKapiCreateSurfaceParams sp;
    NvU8 compressible = 0;
    NvU32 dim;
    NvU64 sz;
    if (g->csurf) return 1;
    dim = nvgfb_cursor_dim(d->caps.max_cursor);
    if (!dim) return 0;
    if (!(d->caps.cursor_comp_modes & (1u << NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA))) return 0;
    if (!(d->caps.cursor_formats & (1ull << NvKmsSurfaceMemoryFormatA8R8G8B8))) return 0;
    sz = (NvU64)dim * dim * 4u;
    zz(&mp, sizeof mp); zz(&sp, sizeof sp);
    mp.layout = NvKmsSurfaceMemoryLayoutPitch;
    mp.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
    mp.size = sz;
    mp.useVideoMemory = d->caps.has_vidmem ? NV_TRUE : NV_FALSE;
    mp.compressible = &compressible;
    g->cmem = d->k->allocateMemory(d->dev, &mp);
    if (!g->cmem) return 0;
    if (!d->k->mapMemory(d->dev, g->cmem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, &g->ckva) || !g->ckva) {
        d->k->freeMemory(d->dev, g->cmem); g->cmem = 0; g->ckva = 0; return 0;
    }
    zz(g->ckva, (unsigned long)sz);
    sp.planes[0].memory = g->cmem; sp.planes[0].offset = 0; sp.planes[0].pitch = dim * 4u;
    sp.width = dim; sp.height = dim; sp.format = NvKmsSurfaceMemoryFormatA8R8G8B8;
    g->csurf = d->k->createSurface(d->dev, &sp);
    if (!g->csurf) {
        d->k->unmapMemory(d->dev, g->cmem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, g->ckva);
        d->k->freeMemory(d->dev, g->cmem); g->cmem = 0; g->ckva = 0; return 0;
    }
    g->cdim = dim;
    return 1;
}

/* Raster and desktop of the lit head; equal when nothing is scaled or the head is off. */
static void cursor_scale(const struct nvgfb_dev *d, NvU32 *rw, NvU32 *rh, NvU32 *dw, NvU32 *dh)
{
    *rw = *rh = *dw = *dh = 0;
    if (!gc_lit(d)) return;
    const struct nvgfb_mode *m = &d->disp[d->active_disp].modes[d->mode];
    *rw = *dw = m->width; *rh = *dh = m->height;
    if (d->rot == NVKMS_ROTATION_0) nvgfb_desk_dims(d, m, dw, dh);
}

/* Writes the kept image to the plane at the size the current mode needs. 0, or -1 when it does not fit. */
static int cursor_repack(const struct nvgfb_dev *d, struct nvgfb_gc *g)
{
    const NvU32 *img = g->c_src;
    NvU32 w = g->c_w, h = g->c_h;
    cursor_scale(d, &g->c_rw, &g->c_rh, &g->c_dw, &g->c_dh);
    g->c_phx = g->c_hx; g->c_phy = g->c_hy;
    const NvU32 nw = nvgfb_cursor_len(w, g->c_rw, g->c_dw), nh = nvgfb_cursor_len(h, g->c_rh, g->c_dh);
    /* an image that would outgrow the plane keeps its size */
    if ((nw != w || nh != h) && nw <= g->cdim && nh <= g->cdim && nvgfb_cursor_resample(g->c_tmp, nw, nh, img, w, h)) {
        g->c_phx = (NvU32)((NvU64)g->c_hx * g->c_rw / g->c_dw);
        g->c_phy = (NvU32)((NvU64)g->c_hy * g->c_rh / g->c_dh);
        img = g->c_tmp; w = nw; h = nh;
    }
    if (g->c_turn) {   /* turned as WindowServer turns the desktop (the reference's cursorPack) */
        const int swap = (g->c_turn & NVGFB_TURN_SWAP) != 0;
        const int ix = (g->c_turn & NVGFB_TURN_INVX) != 0, iy = (g->c_turn & NVGFB_TURN_INVY) != 0;
        const NvU32 dw = swap ? h : w, dh = swap ? w : h;
        for (NvU32 y = 0; y < dh; y++) for (NvU32 x = 0; x < dw; x++) {
            const NvU32 ux = iy ? dw - 1 - x : x, uy = ix ? dh - 1 - y : y;
            g->c_rot[y * dw + x] = img[(swap ? ux : uy) * w + (swap ? uy : ux)];
        }
        NvU32 hx = g->c_phx < w ? g->c_phx : w - 1, hy = g->c_phy < h ? g->c_phy : h - 1;
        if (swap) { const NvU32 t = hx; hx = hy; hy = t; }
        g->c_phx = iy ? dw - 1 - hx : hx; g->c_phy = ix ? dh - 1 - hy : hy;
        img = g->c_rot; w = dw; h = dh;
    }
    if (nvgfb_cursor_pack((NvU32 *)g->ckva, g->cdim, img, w, h)) return -1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    return 0;
}

/* Where the image origin goes on the raster: the hot spot is what scales, then the image hangs from it. */
static void cursor_dst(const struct nvgfb_gc *g, NvS32 *x, NvS32 *y)
{
    NvS64 px = g->c_x, py = g->c_y;
    const int scaled = g->c_dw && g->c_dh && (g->c_dw != g->c_rw || g->c_dh != g->c_rh);
    if (scaled || (g->c_turn && g->c_rw && g->c_rh)) {
        px += g->c_hx; py += g->c_hy;   /* the hot spot on the desktop */
        if (scaled) { px = px * (NvS64)g->c_rw / (NvS64)g->c_dw; py = py * (NvS64)g->c_rh / (NvS64)g->c_dh; }
        if (g->c_turn & NVGFB_TURN_SWAP) { const NvS64 t = px; px = py; py = t; }
        if (g->c_turn & NVGFB_TURN_INVY) px = (NvS64)g->c_rw - 1 - px;
        if (g->c_turn & NVGFB_TURN_INVX) py = (NvS64)g->c_rh - 1 - py;
        px -= (NvS64)g->c_phx; py -= (NvS64)g->c_phy;
    }
    *x = (NvS32)px; *y = (NvS32)py;
}

/* Sends the cursor: the position always, the surface when `name_surface` or when what shows changes. */
static enum nvgfb_status cursor_commit(struct nvgfb_dev *d, struct nvgfb_gc *g, int image_changed)
{
    struct NvKmsKapiHeadRequestedConfig *h;
    struct NvKmsKapiCursorRequestedConfig *cr;
    enum NvKmsFlipResult fr;
    enum nvgfb_status s;
    struct NvKmsKapiSurface *want;
    int name;
    if (!gc_lit(d) || !g->csurf) return NVGFB_ERR_UNSUPPORTED;
    h = gc_head_cfg(d);
    cr = &h->cursorRequestedConfig;
    want = (g->c_visible && g->c_have_image) ? g->csurf : 0;
    name = image_changed || !g->c_shown_known || want != g->c_shown;
    if (name) {
        cr->surface = want;
        cr->compParams.compMode = NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA;
        cr->compParams.surfaceAlpha = 0;
        cr->flags.surfaceChanged = NV_TRUE;
    }
    NvS32 dx, dy;
    cursor_dst(g, &dx, &dy);
    cr->dstX = nvgfb_cursor_clamp(dx); cr->dstY = nvgfb_cursor_clamp(dy);
    cr->flags.dstXYChanged = NV_TRUE;
    s = gc_commit(d, &fr);
    if (s != NVGFB_OK || fr != NV_KMS_FLIP_RESULT_SUCCESS) {
        g->cursor_fails++;
        if (name) g->c_shown_known = 0;
        return s != NVGFB_OK ? s : NVGFB_ERR_COMMIT;
    }
    g->cursor_commits++;
    if (name) { g->c_shown = want; g->c_shown_known = 1; }
    return NVGFB_OK;
}

enum nvgfb_status nvgfb_gc_cursor_image(struct nvgfb_dev *d, const NvU32 *argb, NvU32 w, NvU32 h,
                                        NvU32 hx, NvU32 hy)
{
    struct nvgfb_gc *g;
    enum nvgfb_status s;
    if (!d || !d->gc || !argb) return NVGFB_ERR_ARGS;
    g = d->gc;
    if (!cursor_plane(d, g)) return NVGFB_ERR_UNSUPPORTED;
    if (!w || !h || w > g->cdim || h > g->cdim) { nvgfb_gc_cursor_drop_image(d); return NVGFB_ERR_SIZE; }
    for (NvU32 i = 0; i < w * h; i++) g->c_src[i] = argb[i];
    g->c_w = w; g->c_h = h; g->c_hx = hx; g->c_hy = hy;
    if (cursor_repack(d, g)) { nvgfb_gc_cursor_drop_image(d); return NVGFB_ERR_SIZE; }
    g->c_have_image = 1;
    s = cursor_commit(d, g, 1);
    if (s != NVGFB_OK && gc_lit(d)) { g->c_have_image = 0; cursor_commit(d, g, 0); return NVGFB_ERR_UNSUPPORTED; }
    return NVGFB_OK;
}

void nvgfb_gc_cursor_drop_image(struct nvgfb_dev *d)
{
    struct nvgfb_gc *g;
    int had;
    if (!d || !d->gc) return;
    g = d->gc;
    had = g->c_have_image;
    g->c_have_image = 0;
    if (had) cursor_commit(d, g, 0);
}

enum nvgfb_status nvgfb_gc_cursor_state(struct nvgfb_dev *d, NvS32 x, NvS32 y, NvBool visible)
{
    struct nvgfb_gc *g;
    if (!d || !d->gc) return NVGFB_ERR_ARGS;
    g = d->gc;
    if (x == g->c_x && y == g->c_y && (visible ? 1 : 0) == g->c_visible && g->c_shown_known) return NVGFB_OK;
    g->c_x = x; g->c_y = y; g->c_visible = visible ? 1 : 0;
    return cursor_commit(d, g, 0);
}

void nvgfb_gc_decorate(const struct nvgfb_dev *d, struct NvKmsKapiHeadRequestedConfig *h)
{
    const struct nvgfb_gc *g;
    if (!d || !d->gc || !h) return;
    g = d->gc;
    if (g->vrr_on) { h->modeSetConfig.vrrEnabled = NV_TRUE; h->flags.vrrEnabledChanged = NV_TRUE; }
    if (g->gamma_on && g->olut_cur) nvgfb_head_olut(h, g->olut_cur);
    if (g->csurf && g->c_have_image && g->c_visible) {
        h->cursorRequestedConfig.surface = g->csurf;
        h->cursorRequestedConfig.compParams.compMode = NVKMS_COMPOSITION_BLENDING_MODE_PREMULT_ALPHA;
        h->cursorRequestedConfig.compParams.surfaceAlpha = 0;
        NvS32 dx, dy;
        cursor_dst(g, &dx, &dy);
        h->cursorRequestedConfig.dstX = nvgfb_cursor_clamp(dx);
        h->cursorRequestedConfig.dstY = nvgfb_cursor_clamp(dy);
    }
}

enum nvgfb_status nvgfb_gc_set_vrr(struct nvgfb_dev *d, NvBool on)
{
    struct nvgfb_gc *g;
    struct NvKmsKapiHeadRequestedConfig *h;
    enum NvKmsFlipResult fr;
    enum nvgfb_status s;
    if (!d || !d->gc || !d->k) return NVGFB_ERR_ARGS;
    g = d->gc;
    if (on && gc_lit(d) && !d->disp[d->active_disp].vrr) return NVGFB_ERR_UNSUPPORTED;
    if (!gc_lit(d)) { g->vrr_on = on ? 1 : 0; return NVGFB_OK; }   /* the next modeset carries it */
    if ((on ? 1 : 0) == g->vrr_on) return NVGFB_OK;
    h = gc_head_cfg(d);
    h->modeSetConfig.vrrEnabled = on ? NV_TRUE : NV_FALSE;
    h->flags.vrrEnabledChanged = NV_TRUE;
    s = gc_commit(d, &fr);
    if (s != NVGFB_OK) return s;
    g->vrr_on = on ? 1 : 0;
    return NVGFB_OK;
}

void nvgfb_gc_set_turn(struct nvgfb_dev *d, NvU32 turn)
{
    struct nvgfb_gc *g;
    if (!d || !d->gc) return;
    g = d->gc;
    if (g->c_turn == turn) return;
    g->c_turn = (NvU8)turn;
    if (g->c_have_image && g->csurf && gc_lit(d) && !cursor_repack(d, g)) cursor_commit(d, g, 1);
}

void nvgfb_gc_modeset_done(struct nvgfb_dev *d)
{
    struct nvgfb_gc *g;
    if (!d || !d->gc) return;
    g = d->gc;
    g->c_shown = (g->csurf && g->c_have_image && g->c_visible) ? g->csurf : 0;
    g->c_shown_known = 1;
    /* a new raster or desktop: macOS need not send the image again, so size the kept one and send it */
    if (!g->c_have_image || !g->csurf || !gc_lit(d)) return;
    NvU32 rw, rh, dw, dh;
    cursor_scale(d, &rw, &rh, &dw, &dh);
    if (rw == g->c_rw && rh == g->c_rh && dw == g->c_dw && dh == g->c_dh) return;
    if (!cursor_repack(d, g)) cursor_commit(d, g, 1);
}

void nvgfb_gc_release(struct nvgfb_dev *d)
{
    struct nvgfb_gc *g;
    if (!d || !d->gc) return;
    g = d->gc;
    if (d->k && d->dev) {
        olut_free(d, g, 0); olut_free(d, g, 1);
        if (g->csurf) d->k->destroySurface(d->dev, g->csurf);
        if (g->ckva && g->cmem) d->k->unmapMemory(d->dev, g->cmem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, g->ckva);
        if (g->cmem) d->k->freeMemory(d->dev, g->cmem);
    }
    g->csurf = 0; g->ckva = 0; g->cmem = 0; g->olut_cur = 0; g->c_shown = 0; g->c_shown_known = 0;
    d->gc = 0;
}
