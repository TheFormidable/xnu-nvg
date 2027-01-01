/*
 * NVGFramebuffer: portable core. See nvgfb_core.h.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvgfb_core.h"
#include "nvgfb_gc.h"

/* Kernel-safe helpers: no libc beyond what both XNU and a host provide as builtins. */
static void z(void *p, unsigned long n) { unsigned char *c = (unsigned char *)p; while (n--) *c++ = 0; }
static void cp(void *d, const void *s, unsigned long n)
{
    unsigned char *a = (unsigned char *)d; const unsigned char *b = (const unsigned char *)s;
    while (n--) *a++ = *b++;
}
static int same(const void *x, const void *y, unsigned long n)
{
    const unsigned char *a = (const unsigned char *)x, *b = (const unsigned char *)y;
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}
static int streq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static enum nvgfb_status fail(struct nvgfb_dev *d, enum nvgfb_status s, const char *step)
{
    d->last = s; d->last_step = step;
    return s;
}

const char *nvgfb_status_name(enum nvgfb_status s)
{
    switch (s) {
    case NVGFB_OK: return "ok";
    case NVGFB_ERR_ARGS: return "bad arguments";
    case NVGFB_ERR_VERSION: return "KAPI version is not " NVGFB_KAPI_VERSION;
    case NVGFB_ERR_TABLE: return "KAPI table lacks an entry";
    case NVGFB_ERR_ALLOC_DEVICE: return "allocateDevice failed";
    case NVGFB_ERR_OWNERSHIP: return "grabOwnership failed";
    case NVGFB_ERR_RESOURCES: return "getDeviceResourcesInfo failed";
    case NVGFB_ERR_EVENTS: return "declareEventInterest failed";
    case NVGFB_ERR_DISPLAYS: return "getDisplays failed";
    case NVGFB_ERR_NO_DISPLAY: return "no display connected";
    case NVGFB_ERR_NO_MODE: return "no valid mode";
    case NVGFB_ERR_FORMAT: return "primary layer cannot scan out the format";
    case NVGFB_ERR_SIZE: return "mode larger than the device allows";
    case NVGFB_ERR_MEMORY: return "allocateMemory failed";
    case NVGFB_ERR_SURFACE: return "createSurface failed";
    case NVGFB_ERR_MAP: return "mapMemory failed";
    case NVGFB_ERR_VALIDATE: return "mode set refused at validation";
    case NVGFB_ERR_COMMIT: return "mode set refused at commit";
    case NVGFB_ERR_FLIP_BUSY: return "flip pending";
    case NVGFB_ERR_SEMAPHORE: return "display semaphore unavailable";
    case NVGFB_ERR_SURFACE_BUSY: return "surface on screen or pending";
    case NVGFB_ERR_UNSUPPORTED: return "unsupported by the display layer";
    case NVGFB_ERR_ASLEEP: return "GPU asleep (system sleep)";
    }
    return "?";
}

/* ---- KAPI table -------------------------------------------------------------------------------------------- */

enum nvgfb_status nvgfb_check_table(const struct NvKmsKapiFunctionsTable *k)
{
    if (!k) return NVGFB_ERR_ARGS;
    if (!streq(k->versionString, NVGFB_KAPI_VERSION)) return NVGFB_ERR_VERSION;
    if (!k->allocateDevice || !k->freeDevice || !k->grabOwnership || !k->releaseOwnership ||
        !k->declareEventInterest || !k->getDeviceResourcesInfo || !k->getDisplays || !k->getConnectorInfo ||
        !k->getStaticDisplayInfo || !k->getDynamicDisplayInfo || !k->getDisplayMode ||
        !k->allocateMemory || !k->freeMemory || !k->mapMemory || !k->unmapMemory ||
        !k->createSurface || !k->destroySurface || !k->applyModeSetConfig)
        return NVGFB_ERR_TABLE;
    return NVGFB_OK;
}

/* ---- device ------------------------------------------------------------------------------------------------ */

enum nvgfb_status nvgfb_open(struct nvgfb_dev *d, const struct NvKmsKapiFunctionsTable *k, NvU32 gpu_id,
                             void *priv, void (*event_cb)(const struct NvKmsKapiEvent *))
{
    enum nvgfb_status s;
    struct NvKmsKapiAllocateDeviceParams ap;
    struct NvKmsKapiDeviceResourcesInfo *ri;
    unsigned i;

    if (!d) return NVGFB_ERR_ARGS;
    NvU32 dsr_pct[4], dsr_n = d->dsr_n <= 4 ? d->dsr_n : 0;   /* DSR factors are a setting the caller makes before open */
    for (i = 0; i < 4; i++) dsr_pct[i] = d->dsr_pct[i];
    z(d, sizeof *d);
    for (i = 0; i < 4; i++) d->dsr_pct[i] = dsr_pct[i];
    d->dsr_n = dsr_n;
    d->active_disp = NVGFB_NO_INDEX; d->mode = NVGFB_NO_INDEX; d->flip.queued = NVGFB_NO_INDEX;
    s = nvgfb_check_table(k);
    if (s != NVGFB_OK) return fail(d, s, "check_table");
    d->k = k; d->gpu_id = gpu_id;

    z(&ap, sizeof ap);
    ap.gpuId = gpu_id; ap.privateData = priv; ap.eventCallback = event_cb;
    d->dev = k->allocateDevice(&ap);
    if (!d->dev) return fail(d, NVGFB_ERR_ALLOC_DEVICE, "allocateDevice");
    if (!k->grabOwnership(d->dev)) { nvgfb_close(d); return fail(d, NVGFB_ERR_OWNERSHIP, "grabOwnership"); }
    d->owner = 1;

    ri = &d->scratch.ri;
    z(ri, sizeof *ri);
    if (!k->getDeviceResourcesInfo(d->dev, ri)) { nvgfb_close(d); return fail(d, NVGFB_ERR_RESOURCES, "getDeviceResourcesInfo"); }
    d->caps.num_heads = ri->numHeads; d->caps.num_connectors = ri->numConnectors;
    d->caps.pitch_align = ri->caps.pitchAlignment ? ri->caps.pitchAlignment : 256;
    d->caps.min_w = ri->caps.minWidthInPixels; d->caps.min_h = ri->caps.minHeightInPixels;
    d->caps.max_w = ri->caps.maxWidthInPixels; d->caps.max_h = ri->caps.maxHeightInPixels;
    d->caps.max_cursor = ri->caps.maxCursorSizeInPixels;
    d->caps.has_vidmem = ri->caps.hasVideoMemory;
    d->caps.primary_formats = ri->supportedSurfaceMemoryFormats[NVKMS_KAPI_LAYER_PRIMARY_IDX];
    d->caps.primary_comp_modes = ri->caps.layer[NVKMS_KAPI_LAYER_PRIMARY_IDX].validCompositionModes;
    d->caps.primary_rr = ri->caps.layer[NVKMS_KAPI_LAYER_PRIMARY_IDX].validRRTransforms;
    d->caps.vtfb_base = ri->vtFbBaseAddress; d->caps.vtfb_size = ri->vtFbSize;
    d->caps.generic_page_kind = ri->caps.genericPageKind;
    d->caps.contiguous_mappings = ri->caps.contiguousPhysicalMappings;
    d->caps.cursor_comp_modes = ri->caps.validCursorCompositionModes;
    d->caps.cursor_formats = ri->caps.supportedCursorSurfaceMemoryFormats;
    d->num_disp_sems = ri->caps.numDisplaySemaphores;
    z(ri, sizeof *ri);
    if (d->caps.num_heads == 0 || d->caps.num_heads > NVKMS_KAPI_MAX_HEADS) {
        nvgfb_close(d); return fail(d, NVGFB_ERR_RESOURCES, "numHeads");
    }

    if (!k->declareEventInterest(d->dev,
            (1u << NVKMS_EVENT_TYPE_DPY_CHANGED) |
            (1u << NVKMS_EVENT_TYPE_DYNAMIC_DPY_CONNECTED) |
            (1u << NVKMS_EVENT_TYPE_FLIP_OCCURRED))) {
        nvgfb_close(d); return fail(d, NVGFB_ERR_EVENTS, "declareEventInterest");
    }
    for (i = 0; i < NVGFB_NUM_BUFFERS; i++) d->buf[i].format = NvKmsSurfaceMemoryFormatX8R8G8B8;
    return NVGFB_OK;
}

static void ext_abandon(struct nvgfb_dev *d, int status);

static void home_abandon(struct nvgfb_dev *d, int status)
{
    nvgfb_flip_done_fn done = d->home.done;
    void *ctx = d->home.ctx;
    d->home.done = 0; d->home.ctx = 0;
    if (done) done(ctx, d->head, 0, status);
}

void nvgfb_close(struct nvgfb_dev *d)
{
    unsigned i;
    if (!d || !d->k) return;
    if (d->flip.queued == NVGFB_EXT_BUF) { ext_abandon(d, -1); d->flip.queued = NVGFB_NO_INDEX; }
    home_abandon(d, -1);
    for (i = 0; i < NVGFB_SURF_CACHE; i++) {
        if (d->scache[i].surf) d->k->destroySurface(d->dev, d->scache[i].surf);
        z(&d->scache[i], sizeof d->scache[i]);
    }
    d->ext_front = 0;
    nvgfb_gc_release(d);                                  /* LUT and cursor surfaces, while the KAPI device is alive */
    for (i = 0; i < NVGFB_NUM_BUFFERS; i++) nvgfb_buffer_free(d, &d->buf[i]);
    if (d->dev) {
        if (d->owner) d->k->releaseOwnership(d->dev);
        d->k->freeDevice(d->dev);
    }
    d->dev = 0; d->owner = 0;
}

/* ---- modes ------------------------------------------------------------------------------------------------- */

NvU32 nvgfb_refresh_mhz(const struct NvKmsKapiDisplayModeTimings *t)
{
    NvU64 tot;
    if (t->refreshRate) return t->refreshRate;           /* NVKMS fills RRx1k */
    tot = (NvU64)t->hTotal * t->vTotal;
    if (!tot) return 0;
    return (NvU32)(((NvU64)t->pixelClockHz * 1000u + tot / 2) / tot);
}

static int mode_same(const struct NvKmsKapiDisplayModeTimings *a, const struct NvKmsKapiDisplayModeTimings *b)
{
    return a->pixelClockHz == b->pixelClockHz && a->hVisible == b->hVisible && a->hSyncStart == b->hSyncStart &&
           a->hSyncEnd == b->hSyncEnd && a->hTotal == b->hTotal && a->vVisible == b->vVisible &&
           a->vSyncStart == b->vSyncStart && a->vSyncEnd == b->vSyncEnd && a->vTotal == b->vTotal &&
           a->flags.interlaced == b->flags.interlaced && a->flags.doubleScan == b->flags.doubleScan;
}

static int mode_before(const struct nvgfb_mode *a, const struct nvgfb_mode *b);

int nvgfb_mode_add(struct nvgfb_display *p, const struct NvKmsKapiDisplayMode *m, NvBool preferred)
{
    const struct NvKmsKapiDisplayModeTimings *t = &m->timings;
    NvU32 i;
    struct nvgfb_mode *o;
    /* macOS desktops are progressive; interlaced and doublescan modes are not offered */
    if (t->flags.interlaced || t->flags.doubleScan) return 0;
    if (!t->hVisible || !t->vVisible || !t->pixelClockHz || t->hTotal < t->hVisible || t->vTotal < t->vVisible) return 0;
    if (p->max_w && t->hVisible > p->max_w) return 0;
    if (p->max_h && t->vVisible > p->max_h) return 0;
    for (i = 0; i < p->nmodes; i++) {
        if (mode_same(&p->modes[i].kmode.timings, t)) {
            if (preferred) p->modes[i].preferred = 1;   /* the same timing listed twice: keep the flag */
            return 0;
        }
    }
    {   /* Two timings of one size whose refresh differs by under 50 mHz (CEA 640x480 at 25.175 MHz and DMT at
         * 25.170 MHz, K1 boot 13) show as one duplicated entry in macOS: keep one, the EDID-preferred if either is,
         * otherwise the first NVKMS listed. Distinct rates such as 60.000 and 59.940 Hz stay separate. */
        const NvU32 r = nvgfb_refresh_mhz(t);
        for (i = 0; i < p->nmodes; i++) {
            struct nvgfb_mode *e = &p->modes[i];
            const NvU32 d = e->refresh_mhz > r ? e->refresh_mhz - r : r - e->refresh_mhz;
            if (e->width != t->hVisible || e->height != t->vVisible || d >= 50u) continue;
            if (preferred && !e->preferred) { cp(&e->kmode, m, sizeof *m); e->refresh_mhz = r; e->preferred = 1; }
            return 0;
        }
    }
    if (p->nmodes >= NVGFB_MAX_MODES) {
        /* C-163/C-170: NVKMS lists more valid modes than the table holds, in its own order (an ultrawide's native size
         * or a 165 Hz rate can come last). The new mode takes the place of the one that sorts last (the smallest, then
         * the slowest), never of an EDID-preferred one, when it sorts before it; so the table ends with the largest
         * and fastest modes whatever the listing order. */
        struct nvgfb_mode cand;
        NvU32 worst = NVGFB_NO_INDEX;
        z(&cand, sizeof cand);
        cp(&cand.kmode, m, sizeof *m);
        cand.width = t->hVisible; cand.height = t->vVisible;
        cand.refresh_mhz = nvgfb_refresh_mhz(t);
        cand.preferred = preferred ? 1 : 0;
        for (i = 0; i < p->nmodes; i++) {
            if (p->modes[i].preferred) continue;
            if (worst == NVGFB_NO_INDEX || mode_before(&p->modes[worst], &p->modes[i])) worst = i;
        }
        if (worst == NVGFB_NO_INDEX || (!preferred && !mode_before(&cand, &p->modes[worst]))) return 0;
        cp(&p->modes[worst], &cand, sizeof cand);
        return 1;
    }
    o = &p->modes[p->nmodes++];
    z(o, sizeof *o);
    cp(&o->kmode, m, sizeof *m);
    o->width = t->hVisible; o->height = t->vVisible;
    o->refresh_mhz = nvgfb_refresh_mhz(t);
    o->preferred = preferred ? 1 : 0;
    return 1;
}

static int mode_before(const struct nvgfb_mode *a, const struct nvgfb_mode *b)
{
    NvU64 aa = (NvU64)a->width * a->height, bb = (NvU64)b->width * b->height;
    if (aa != bb) return aa > bb;
    if (a->width != b->width) return a->width > b->width;
    if (a->preferred != b->preferred) return a->preferred;   /* the EDID-preferred timing first among its size */
    if (a->refresh_mhz != b->refresh_mhz) return a->refresh_mhz > b->refresh_mhz;
    return a->kmode.timings.pixelClockHz < b->kmode.timings.pixelClockHz;   /* reduced blanking first */
}

void nvgfb_modes_finish(struct nvgfb_display *p)
{
    NvU32 i, j, best = NVGFB_NO_INDEX;
    struct nvgfb_mode tmp;
    for (i = 1; i < p->nmodes; i++) {                    /* insertion sort: n <= 64 */
        cp(&tmp, &p->modes[i], sizeof tmp);
        for (j = i; j > 0 && mode_before(&tmp, &p->modes[j - 1]); j--) cp(&p->modes[j], &p->modes[j - 1], sizeof tmp);
        cp(&p->modes[j], &tmp, sizeof tmp);
    }
    /* native = the EDID preferred timing; among several, the largest (the list is sorted) */
    for (i = 0; i < p->nmodes; i++) { p->modes[i].native = 0; if (best == NVGFB_NO_INDEX && p->modes[i].preferred) best = i; }
    if (best == NVGFB_NO_INDEX && p->nmodes) best = 0;
    if (best != NVGFB_NO_INDEX) p->modes[best].native = 1;
    p->native = best;
}

void nvgfb_timing_limits(const struct nvgfb_dev *d, NvU64 *max_clk_hz, NvU32 *max_hz)
{
    NvU64 clk = 0;
    NvU32 hz = 0, i, k;
    for (i = 0; d && i < d->ndisplays; i++) {
        const struct nvgfb_display *p = &d->disp[i];
        for (k = 0; p->connected && k < p->nmodes; k++) {
            const struct nvgfb_mode *m = &p->modes[k];
            const NvU32 r = (m->refresh_mhz + 999u) / 1000u;
            if (m->kmode.timings.pixelClockHz > clk) clk = m->kmode.timings.pixelClockHz;
            if (r > hz) hz = r;
        }
    }
    *max_clk_hz = clk; *max_hz = hz;
}

NvU32 nvgfb_start_mode(const struct nvgfb_display *p, NvU32 hz)
{
    NvU32 i, best;
    if (!p || p->native >= p->nmodes) return NVGFB_NO_INDEX;
    best = p->native;
    if (!hz) return best;
    {
        const struct nvgfb_mode *n = &p->modes[p->native];
        for (i = 0; i < p->nmodes; i++) {
            const struct nvgfb_mode *m = &p->modes[i];
            if (m->scaled || m->width != n->width || m->height != n->height) continue;
            if (hz > 1 && m->refresh_mhz > hz * 1000u + 500u) continue;            /* nvgfbhz=N: at most N Hz */
            if (m->refresh_mhz > p->modes[best].refresh_mhz || (hz > 1 && p->modes[best].refresh_mhz > hz * 1000u + 500u))
                best = i;
        }
    }
    return best;
}

static enum nvgfb_status read_modes(struct nvgfb_dev *d, struct nvgfb_display *p)
{
    NvU32 idx;
    struct NvKmsKapiDisplayMode m;
    p->nmodes = 0; p->native = NVGFB_NO_INDEX;
    for (idx = 0; idx < NVGFB_MAX_MODE_SCAN; idx++) {
        NvBool valid = NV_FALSE, pref = NV_FALSE;
        int more;
        z(&m, sizeof m);
        more = d->k->getDisplayMode(d->dev, p->handle, idx, &m, &valid, &pref);
        if (more < 0) return NVGFB_ERR_NO_MODE;
        if (more == 0) break;                            /* header: 0 = no mode at this index */
        if (valid) nvgfb_mode_add(p, &m, pref);
    }
    nvgfb_modes_finish(p);
    return p->nmodes ? NVGFB_OK : NVGFB_ERR_NO_MODE;
}

NvU32 nvgfb_pick_head(NvU32 head_mask, NvU32 num_heads)
{
    NvU32 h;
    for (h = 0; h < num_heads && h < NVKMS_KAPI_MAX_HEADS; h++) if (head_mask & (1u << h)) return h;
    return NVGFB_NO_INDEX;
}

NvU32 nvgfb_pick_display(const struct nvgfb_dev *d)
{
    NvU32 i, best = NVGFB_NO_INDEX;
    for (i = 0; i < d->ndisplays; i++) {
        const struct nvgfb_display *p = &d->disp[i];
        if (!p->connected || !p->nmodes || nvgfb_pick_head(p->head_mask, d->caps.num_heads) == NVGFB_NO_INDEX) continue;
        if (best == NVGFB_NO_INDEX) { best = i; continue; }
        {
            const struct nvgfb_display *b = &d->disp[best];
            if (p->internal != b->internal) { if (p->internal) best = i; continue; }
            if (p->mst != b->mst) { if (!p->mst) best = i; continue; }
            if (p->physical_index < b->physical_index) best = i;
        }
    }
    return best;
}

/* Two EDIDs of different sinks: manufacturer, product code, serial number and date of manufacture (EDID 1.x bytes
 * 8-17) differ. The same monitor whose EDID changes otherwise (a mode switched on in its menu) is the same sink. */
static int edid_other_sink(const struct nvgfb_display *a, const struct nvgfb_display *b)
{
    NvU32 i;
    if (a->edid_len < 18 || b->edid_len < 18) return 0;
    for (i = 8; i < 18; i++) if (a->edid[i] != b->edid[i]) return 1;
    return 0;
}

NvBool nvgfb_edid_valid(const NvU8 *e, NvU32 n)
{
    static const NvU8 hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
    NvU32 i, b;
    if (!e || n < 128 || n % 128) return NV_FALSE;
    for (i = 0; i < 8; i++) if (e[i] != hdr[i]) return NV_FALSE;
    if (n / 128 != (NvU32)e[126] + 1u) return NV_FALSE;
    for (b = 0; b < n; b += 128) {
        NvU8 sum = 0;
        for (i = 0; i < 128; i++) sum = (NvU8)(sum + e[b + i]);
        if (sum) return NV_FALSE;
    }
    return NV_TRUE;
}

static enum nvgfb_status enumerate_impl(struct nvgfb_dev *d, NvU32 *changed, NvBool guarded, NvBool confirm_offline)
{
    NvKmsKapiDisplay handles[NVGFB_MAX_DISPLAYS];
    NvU32 n = 0, i, ch = 0;
    NvKmsKapiDisplay active = NVGFB_NO_INDEX;
    struct NvKmsKapiDynamicDisplayParams *dd;
    struct NvKmsKapiStaticDisplayInfo si;
    struct NvKmsKapiConnectorInfo ci;

    if (changed) *changed = 0;
    if (!d || !d->dev || !d->pending_disp || d->ndisplays > NVGFB_MAX_DISPLAYS ||
        (d->active_disp != NVGFB_NO_INDEX && d->active_disp >= d->ndisplays)) return NVGFB_ERR_ARGS;
    dd = &d->scratch.dd;
    if (d->active_disp != NVGFB_NO_INDEX) active = d->disp[d->active_disp].handle;
    /* Separate preallocated scratch: fill only returned entries. */
    struct nvgfb_display *list = d->pending_disp;

    if (!d->k->getDisplays(d->dev, &n, 0)) return fail(d, NVGFB_ERR_DISPLAYS, "getDisplays(count)");
    if (n > NVGFB_MAX_DISPLAYS) return fail(d, NVGFB_ERR_DISPLAYS, "getDisplays capacity");
    if (n && !d->k->getDisplays(d->dev, &n, handles)) return fail(d, NVGFB_ERR_DISPLAYS, "getDisplays");
    if (n > NVGFB_MAX_DISPLAYS) return fail(d, NVGFB_ERR_DISPLAYS, "getDisplays returned capacity");

    for (i = 0; i < n; i++) {
        struct nvgfb_display *p = &list[i];
        const struct nvgfb_display *old = 0;
        for (NvU32 j = 0; j < d->ndisplays; j++) if (d->disp[j].handle == handles[i]) { old = &d->disp[j]; break; }
        NvU8 was_conn = old ? old->connected : 0;
        NvU16 old_len = old ? old->edid_len : 0;
        NvU32 old_sum = 0, new_sum = 0, b;
        for (b = 0; b < old_len; b++) old_sum = old_sum * 31u + old->edid[b];
        z(p, sizeof *p);
        p->native = NVGFB_NO_INDEX;

        z(dd, sizeof *dd);
        dd->handle = handles[i];
        if (!d->k->getDynamicDisplayInfo(d->dev, dd)) {
            if (guarded) { if (changed) *changed = NVGFB_CHANGED_PENDING; return NVGFB_OK; }
            p->handle = handles[i]; continue;
        }
        z(&si, sizeof si);
        if (dd->connected && !d->k->getStaticDisplayInfo(d->dev, handles[i], &si)) {
            if (guarded) { if (changed) *changed = NVGFB_CHANGED_PENDING; return NVGFB_OK; }
            dd->connected = 0;
        }

        p->handle = handles[i];
        p->connected = dd->connected ? 1 : 0;
        p->vrr = dd->vrrSupported ? 1 : 0;
        p->max_w = dd->maxWidthInPixels; p->max_h = dd->maxHeightInPixels;
        p->edid_len = dd->edid.bufferSize > NVKMS_KAPI_EDID_BUFFER_SIZE ? NVKMS_KAPI_EDID_BUFFER_SIZE : dd->edid.bufferSize;
        if (!p->connected) p->edid_len = 0;
        cp(p->edid, dd->edid.buffer, p->edid_len);
        for (b = 0; b < p->edid_len; b++) new_sum = new_sum * 31u + p->edid[b];
        if (p->connected) {
            p->connector = si.connectorHandle; p->head_mask = si.headMask;
            p->internal = si.internal ? 1 : 0; p->mst = si.isDpMST ? 1 : 0;
            z(&ci, sizeof ci);
            if (d->k->getConnectorInfo(d->dev, si.connectorHandle, &ci)) {
                p->connector_type = ci.type; p->signal = ci.signalFormat; p->physical_index = ci.physicalIndex;
            } else {
                p->connector_type = NVKMS_CONNECTOR_TYPE_UNKNOWN; p->signal = NVKMS_CONNECTOR_SIGNAL_FORMAT_UNKNOWN;
                p->physical_index = 0xff;
            }
            if (read_modes(d, p) != NVGFB_OK) p->nmodes = 0;
            else if (d->dsr_n) (void)nvgfb_add_dsr(p, d->dsr_pct, d->dsr_n, d->caps.max_w, d->caps.max_h);
        } else {
            p->nmodes = 0; p->native = NVGFB_NO_INDEX;
        }
        if (was_conn != p->connected) ch |= NVGFB_CHANGED_CONNECTION;
        if (old_len != p->edid_len || old_sum != new_sum) ch |= NVGFB_CHANGED_EDID;
    }
    if (n != d->ndisplays) ch |= NVGFB_CHANGED_CONNECTION;
    NvU32 still = NVGFB_NO_INDEX;
    if (active != NVGFB_NO_INDEX) {
        for (i = 0; i < n; i++)
            if (list[i].handle == active && list[i].connected && (!guarded || list[i].nmodes)) still = i;
        const struct nvgfb_display *was = &d->disp[d->active_disp];
        /* 22-dic: an HDMI plug read mid-insertion left a malformed EDID and only NVKMS's fallback modes (800x600, black
         * on the monitor); the next reads were good, but the guard kept the old list (STALE) and stopped. As the
         * reference does with any EDID that differs on reconnect: a valid EDID that replaces an invalid one is taken
         * with its modes and the head is lit again, the same path as another monitor on the port. */
        const NvBool repaired = still != NVGFB_NO_INDEX && !nvgfb_edid_valid(was->edid, was->edid_len) &&
                                nvgfb_edid_valid(list[still].edid, list[still].edid_len);
        /* Another sink only on a valid EDID: a read malformed mid-insertion of the same monitor differs in bytes 8-17
         * too, and taking it would trade a good display for NVKMS's fallback modes (black). It falls to the guarded
         * check below instead, and the hotplug path reads again. */
        const NvBool other = still != NVGFB_NO_INDEX && edid_other_sink(was, &list[still]) &&
                             nvgfb_edid_valid(list[still].edid, list[still].edid_len);
        if (still != NVGFB_NO_INDEX && (repaired || other)) {
            /* C-154: another monitor on the same port, its disconnect never seen. Its EDID and modes are taken and the
             * active display is gone (the caller lights the new one); keeping the old mode IDs would leave macOS with
             * the previous monitor's name and modes. */
            ch |= NVGFB_CHANGED_ACTIVE | NVGFB_CHANGED_EDID;
            still = NVGFB_NO_INDEX;
        } else if (still == NVGFB_NO_INDEX) {
            if (guarded) {
                /* As in the reference lifecycle, ask the known handle even
                 * when getDisplays omitted it. Failure is not offline. */
                z(dd, sizeof *dd);
                dd->handle = active;
                if (!d->k->getDynamicDisplayInfo(d->dev, dd) || dd->connected || !confirm_offline) {
                    if (changed) *changed = NVGFB_CHANGED_PENDING;
                    return NVGFB_OK;
                }
            }
            ch |= NVGFB_CHANGED_ACTIVE;
        } else if (guarded && nvgfb_edid_valid(was->edid, was->edid_len) &&
                   !nvgfb_edid_valid(list[still].edid, list[still].edid_len)) {
            /* a malformed read of the display that is lit with a good EDID: kept as it is (STALE: flips go on, as
             * PENDING would stop them for a sink whose EDID stays bad) and read again on the slow retry */
            if (changed) *changed = NVGFB_CHANGED_STALE;
            return NVGFB_OK;
        } else if (guarded) {
            /* Verify the current timing independently of its new index.
             * Never substitute a different timing for a published mode ID. */
            const struct nvgfb_display *old = &d->disp[d->active_disp];
            struct nvgfb_display *p = &list[still];
            NvBool current = NV_FALSE;
            if (d->mode < old->nmodes && d->head < 32u &&
                (p->head_mask & (1u << d->head)) && p->connector == old->connector) {
                for (i = 0; i < p->nmodes; i++)
                    if (same(&old->modes[d->mode].kmode.timings, &p->modes[i].kmode.timings,
                             sizeof p->modes[i].kmode.timings)) { current = NV_TRUE; break; }
            }
            if (!current) {
                if (changed) *changed = NVGFB_CHANGED_PENDING;
                return NVGFB_OK;
            }
            /* Exact membership: restore old ID order, including when the
             * preferred mode changes. Otherwise retain old metadata and
             * allow only the verified current timing (no new modeset). */
            if (p->nmodes != old->nmodes) {
                if (changed) *changed = NVGFB_CHANGED_STALE;
                return NVGFB_OK;
            }
            for (i = 0; i < old->nmodes; i++) {
                NvU32 j;
                for (j = i; j < p->nmodes; j++)
                    if (same(&old->modes[i].kmode.timings, &p->modes[j].kmode.timings,
                             sizeof p->modes[j].kmode.timings)) break;
                if (j == p->nmodes) {
                    if (changed) *changed = NVGFB_CHANGED_STALE;
                    return NVGFB_OK;
                }
                if (j != i) {
                    struct nvgfb_mode tmp = p->modes[i];
                    p->modes[i] = p->modes[j]; p->modes[j] = tmp;
                }
            }
            p->native = NVGFB_NO_INDEX;
            for (i = 0; i < p->nmodes; i++) if (p->modes[i].native) p->native = i;
        }
    }
    /* Commit only populated, changed entries under the caller's gate. */
    for (i = 0; i < n; i++) if (!same(&d->disp[i], &list[i], sizeof list[i])) {
        if (i == still) ch |= NVGFB_CHANGED_EDID; /* active metadata changed; notify family */
        cp(&d->disp[i], &list[i], sizeof list[i]);
    }
    for (i = n; i < d->ndisplays; i++) z(&d->disp[i], sizeof d->disp[i]);
    d->ndisplays = n;
    if (active != NVGFB_NO_INDEX) d->active_disp = still;
    if (changed) *changed = ch;
    return NVGFB_OK;
}

enum nvgfb_status nvgfb_enumerate(struct nvgfb_dev *d, NvU32 *changed)
{
    return enumerate_impl(d, changed, NV_FALSE, NV_TRUE);
}

enum nvgfb_status nvgfb_enumerate_guarded(struct nvgfb_dev *d, NvU32 *changed, NvBool confirm_offline)
{
    return enumerate_impl(d, changed, NV_TRUE, confirm_offline);
}

/* Bounded policy: no busy retry and no false offline. After the finite
 * fast attempts, a slow probe keeps going (22-dic: a reconnect after the
 * last fast retry was never seen), besides a genuine HPD. */
NvU32 nvgfb_hp_step(struct nvgfb_hp *hp, NvU32 changed, NvBool expired)
{
    if (changed & NVGFB_CHANGED_PENDING) {
        if (!expired) { hp->state = NVGFB_HP_DEBOUNCE; return NVGFB_HP_DEBOUNCE_MS; }
        hp->state = NVGFB_HP_DEGRADED;
    } else if (changed & NVGFB_CHANGED_STALE) {
        hp->state = NVGFB_HP_STALE;
    } else {
        hp->state = NVGFB_HP_READY; hp->retries = 0; return 0;
    }
    if (hp->retries >= NVGFB_HP_RETRIES) return NVGFB_HP_SLOW_MS;   /* never stop listening: an HPD can be missed */
    hp->retries++;
    return NVGFB_HP_RETRY_MS;
}

NvBool nvgfb_hp_can_flip(const struct nvgfb_hp *hp)
{
    return hp->state == NVGFB_HP_READY || hp->state == NVGFB_HP_STALE ? NV_TRUE : NV_FALSE;
}

/* ---- surfaces ---------------------------------------------------------------------------------------------- */

NvU32 nvgfb_bytes_per_pixel(enum NvKmsSurfaceMemoryFormat f)
{
    switch (f) {
    case NvKmsSurfaceMemoryFormatA8R8G8B8: case NvKmsSurfaceMemoryFormatX8R8G8B8:
    case NvKmsSurfaceMemoryFormatA2B10G10R10: case NvKmsSurfaceMemoryFormatX2B10G10R10:
        return 4;
    case NvKmsSurfaceMemoryFormatR16G16B16A16:
        return 8;
    default:
        return 0;
    }
}

NvU32 nvgfb_pitch(NvU32 width, NvU32 bpp, NvU32 align)
{
    NvU64 p = (NvU64)width * bpp;
    if (!align) align = 1;
    p = (p + align - 1) / align * align;
    return p > 0xffffffffull ? 0 : (NvU32)p;
}

NvU64 nvgfb_surface_bytes(NvU32 pitch, NvU32 height)
{
    NvU64 s = (NvU64)pitch * height;
    if (!s || s > ~(NvU64)0 - 0xffffu) return 0;
    return (s + 0xffffu) & ~(NvU64)0xffffu;              /* 64 KiB: the big-page size of vidmem allocations */
}

/* Check whole-row CPU access against the allocation and actual mapping. */
NvBool nvgfb_scanout_span(NvU32 pitch, NvU32 w, NvU32 h, NvU64 size, NvU64 mapped)
{
    NvU64 rows = (NvU64)pitch * h;
    return w && h && pitch && !(pitch & 3u) && (NvU64)w * 4u <= pitch &&
           rows <= size && rows <= mapped ? NV_TRUE : NV_FALSE;
}

enum nvgfb_status nvgfb_buffer_alloc(struct nvgfb_dev *d, struct nvgfb_buffer *b, NvU32 w, NvU32 h,
                                     enum NvKmsSurfaceMemoryFormat fmt, NvBool map_kernel)
{
    struct NvKmsKapiAllocateMemoryParams mp;
    struct NvKmsKapiCreateSurfaceParams sp;
    NvU8 compressible = 0;
    NvU32 bpp = nvgfb_bytes_per_pixel(fmt);

    if (!bpp || !(d->caps.primary_formats & (1ull << fmt))) return fail(d, NVGFB_ERR_FORMAT, "format");
    if (!w || !h || (d->caps.max_w && w > d->caps.max_w) || (d->caps.max_h && h > d->caps.max_h))
        return fail(d, NVGFB_ERR_SIZE, "surface size");
    NvU32 pitch = nvgfb_pitch(w, bpp, d->caps.pitch_align);
    NvU64 size = nvgfb_surface_bytes(pitch, h);
    if (!pitch || !size) return fail(d, NVGFB_ERR_SIZE, "surface pitch/size overflow");
    nvgfb_buffer_free(d, b);
    b->width = w; b->height = h; b->format = fmt;
    b->pitch = pitch; b->size = size;

    /* pitch-linear, uncompressed, in VRAM, not display-cached: the CPU (and later the accelerator) writes it
     * while it is on screen, as nvidia-drm's dumb buffers */
    z(&mp, sizeof mp);
    mp.layout = NvKmsSurfaceMemoryLayoutPitch;
    mp.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
    mp.size = b->size;
    mp.noDisplayCaching = NV_TRUE;
    mp.useVideoMemory = d->caps.has_vidmem ? NV_TRUE : NV_FALSE;
    mp.compressible = &compressible;
    b->mem = d->k->allocateMemory(d->dev, &mp);
    if (!b->mem) return fail(d, NVGFB_ERR_MEMORY, "allocateMemory");

    z(&sp, sizeof sp);
    sp.planes[0].memory = b->mem; sp.planes[0].offset = 0; sp.planes[0].pitch = b->pitch;
    sp.width = w; sp.height = h; sp.format = fmt;
    sp.explicit_layout = NV_TRUE; sp.layout = NvKmsSurfaceMemoryLayoutPitch;
    b->surf = d->k->createSurface(d->dev, &sp);
    if (!b->surf) { nvgfb_buffer_free(d, b); return fail(d, NVGFB_ERR_SURFACE, "createSurface"); }

    if (map_kernel) {
        void *va = 0;
        if (!d->k->mapMemory(d->dev, b->mem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, &va) || !va) {
            nvgfb_buffer_free(d, b); return fail(d, NVGFB_ERR_MAP, "mapMemory(kernel)");
        }
        b->kva = va;
    }
    return NVGFB_OK;
}

void nvgfb_buffer_free(struct nvgfb_dev *d, struct nvgfb_buffer *b)
{
    if (!d || !d->k || !b) return;
    if (b->kva && b->mem) d->k->unmapMemory(d->dev, b->mem, NVKMS_KAPI_MAPPING_TYPE_KERNEL, b->kva);
    if (b->surf) d->k->destroySurface(d->dev, b->surf);
    if (b->mem) d->k->freeMemory(d->dev, b->mem);
    b->kva = 0; b->surf = 0; b->mem = 0; b->size = 0;
}

/* ---- mode set requests ------------------------------------------------------------------------------------- */

static void layer_clear(struct NvKmsKapiLayerConfig *l)
{
    z(l, sizeof *l);
    l->csc = NVKMS_IDENTITY_CSC_MATRIX;
}

static void layer_flags_all(struct NvKmsKapiLayerRequestedConfig *r)
{
    r->flags.surfaceChanged = NV_TRUE; r->flags.srcXYChanged = NV_TRUE; r->flags.srcWHChanged = NV_TRUE;
    r->flags.dstXYChanged = NV_TRUE; r->flags.dstWHChanged = NV_TRUE; r->flags.cscChanged = NV_TRUE;
    r->flags.inputTfChanged = NV_TRUE; r->flags.outputTfChanged = NV_TRUE;
    r->flags.inputColorSpaceChanged = NV_TRUE; r->flags.inputColorRangeChanged = NV_TRUE;
    r->flags.hdrMetadataChanged = NV_TRUE; r->flags.matrixOverridesChanged = NV_TRUE;
    r->flags.ilutChanged = NV_TRUE; r->flags.tmoChanged = NV_TRUE; r->flags.precompColorPassthroughChanged = NV_TRUE;
}

static void primary_layer(struct NvKmsKapiLayerConfig *l, struct NvKmsKapiSurface *surf, NvU32 w, NvU32 h,
                          NvBool tearing)
{
    layer_clear(l);
    l->surface = surf;
    l->compParams.compMode = NVKMS_COMPOSITION_BLENDING_MODE_OPAQUE;
    l->compParams.surfaceAlpha = 0xff;
    l->minPresentInterval = tearing ? 0 : 1;
    l->tearing = tearing;
    l->srcX = 0; l->srcY = 0; l->srcWidth = (NvU16)w; l->srcHeight = (NvU16)h;
    l->dstX = 0; l->dstY = 0; l->dstWidth = (NvU16)w; l->dstHeight = (NvU16)h;   /* 1:1: no layer scaling */
    l->inputColorSpace = NVKMS_INPUT_COLOR_SPACE_NONE;
    l->inputColorRange = NVKMS_INPUT_COLOR_RANGE_DEFAULT;
    l->inputTf = NVKMS_INPUT_TF_LINEAR;
    l->outputTf = NVKMS_OUTPUT_TF_NONE;
}

/* The layer covers the whole visible timing: a DSR mode's larger source is scaled down by the head to it. */
static void primary_dst(struct NvKmsKapiLayerConfig *l, const struct NvKmsKapiDisplayMode *mode)
{
    if (!mode || !mode->timings.hVisible || !mode->timings.vVisible) return;
    l->dstWidth = (NvU16)mode->timings.hVisible;
    l->dstHeight = (NvU16)mode->timings.vVisible;
}

void nvgfb_build_modeset(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                         const struct NvKmsKapiDisplayMode *mode, struct NvKmsKapiSurface *surf,
                         NvU32 src_w, NvU32 src_h, NvBool active)
{
    struct NvKmsKapiHeadRequestedConfig *h;
    struct NvKmsKapiLayerRequestedConfig *pl;
    NvU32 l;
    z(cfg, sizeof *cfg);
    if (head >= NVKMS_KAPI_MAX_HEADS) return;
    cfg->headsMask = 1u << head;
    h = &cfg->headRequestedConfig[head];
    h->modeSetConfig.bActive = active;
    h->modeSetConfig.numDisplays = 1;
    h->modeSetConfig.displays[0] = display;
    cp(&h->modeSetConfig.mode, mode, sizeof *mode);
    h->modeSetConfig.colorFormat = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_UNKNOWN;  /* NVKMS chooses */
    h->modeSetConfig.colorBpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_UNKNOWN;
    h->flags.activeChanged = NV_TRUE; h->flags.displaysChanged = NV_TRUE; h->flags.modeChanged = NV_TRUE;
    h->flags.hdrInfoFrameChanged = NV_TRUE; h->flags.colorimetryChanged = NV_TRUE; h->flags.olutChanged = NV_TRUE;
    h->flags.olutFpNormScaleChanged = NV_TRUE; h->flags.ditheringChanged = NV_TRUE;
    h->flags.colorFormatChanged = NV_TRUE; h->flags.colorBpcChanged = NV_TRUE; h->flags.vrrEnabledChanged = NV_TRUE;
    /* The head's output-LUT normalisation factor: 0 multiplies every pixel by zero (K1 boot 10: HDMI signal at
     * 800x600, all black). NVKMS_OLUT_FP_NORM_SCALE_DEFAULT (1.0) is what nvidia-drm sets in every CRTC state. */
    h->modeSetConfig.olutFpNormScale = NVKMS_OLUT_FP_NORM_SCALE_DEFAULT;
    for (l = 0; l < NVKMS_KAPI_LAYER_MAX; l++) {                /* every overlay explicitly off */
        layer_clear(&h->layerRequestedConfig[l].config);
        layer_flags_all(&h->layerRequestedConfig[l]);
    }
    h->cursorRequestedConfig.flags.surfaceChanged = NV_TRUE;   /* cursor off until the IOKit side sets one */
    h->cursorRequestedConfig.flags.dstXYChanged = NV_TRUE;
    pl = &h->layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX];
    primary_layer(&pl->config, surf, src_w, src_h, NV_FALSE);
    primary_dst(&pl->config, mode);
}

void nvgfb_build_flip(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                      const struct NvKmsKapiDisplayMode *mode, struct NvKmsKapiSurface *surf,
                      NvU32 src_w, NvU32 src_h, NvBool tearing)
{
    struct NvKmsKapiLayerRequestedConfig *pl;
    struct NvKmsKapiHeadModeSetConfig *hm;
    z(cfg, sizeof *cfg);
    if (head >= NVKMS_KAPI_MAX_HEADS) return;
    cfg->headsMask = 1u << head;
    hm = &cfg->headRequestedConfig[head].modeSetConfig;   /* the current state, unchanged: no head flags */
    hm->bActive = NV_TRUE;
    hm->numDisplays = 1;
    hm->displays[0] = display;
    if (mode) cp(&hm->mode, mode, sizeof *mode);
    hm->colorFormat = NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_UNKNOWN;
    hm->colorBpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_UNKNOWN;
    hm->olutFpNormScale = NVKMS_OLUT_FP_NORM_SCALE_DEFAULT;
    pl = &cfg->headRequestedConfig[head].layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX];
    primary_layer(&pl->config, surf, src_w, src_h, tearing);
    primary_dst(&pl->config, mode);
    pl->flags.surfaceChanged = NV_TRUE;
}

void nvgfb_build_head_off(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                          const struct NvKmsKapiDisplayMode *mode)
{
    struct NvKmsKapiHeadRequestedConfig *h;
    z(cfg, sizeof *cfg);
    if (head >= NVKMS_KAPI_MAX_HEADS) return;
    cfg->headsMask = 1u << head;
    h = &cfg->headRequestedConfig[head];
    h->modeSetConfig.bActive = NV_FALSE;                  /* DPMS off: enabled (display kept), not active */
    h->modeSetConfig.olutFpNormScale = NVKMS_OLUT_FP_NORM_SCALE_DEFAULT;   /* KAPI passes it on every modeset */
    h->modeSetConfig.numDisplays = 1;
    h->modeSetConfig.displays[0] = display;
    cp(&h->modeSetConfig.mode, mode, sizeof *mode);
    h->flags.activeChanged = NV_TRUE;
}

/* Rotation on every commit that carries a primary surface (the sides of the source swap at 90/270); HDR on every
 * modeset (a head whose mode changes). */
static void xform_decorate(const struct nvgfb_dev *d, struct NvKmsKapiRequestedModeSetConfig *cfg)
{
    NvU32 h;
    for (h = 0; h < NVKMS_KAPI_MAX_HEADS; h++) {
        struct NvKmsKapiHeadRequestedConfig *hc = &cfg->headRequestedConfig[h];
        struct NvKmsKapiLayerConfig *l = &hc->layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX].config;
        if (!(cfg->headsMask & (1u << h))) continue;
        if (l->surface) {
            l->rrParams.rotation = (enum NvKmsRotation)d->rot;
            if (d->rot == NVKMS_ROTATION_90 || d->rot == NVKMS_ROTATION_270) {
                NvU16 t = l->srcWidth; l->srcWidth = l->srcHeight; l->srcHeight = t;
            }
        }
        /* every config of an active head, flips included: KAPI copies the infoframe and colorimetry of each one, so a
         * flip that left them out would fall back to SDR (as the reference's applyModeSetConfig). Never set: NVKMS's own */
        if (d->hdr_touched && hc->modeSetConfig.bActive) {
            hc->modeSetConfig.hdrInfoFrame.enabled = d->hdr_on ? NV_TRUE : NV_FALSE;
            hc->modeSetConfig.hdrInfoFrame.eotf = d->hdr_on ? NVKMS_INFOFRAME_EOTF_ST2084 : NVKMS_INFOFRAME_EOTF_SDR_GAMMA;
            if (d->hdr_on) cp(&hc->modeSetConfig.hdrInfoFrame.staticMetadata, &d->hdr_md, sizeof d->hdr_md);
            hc->modeSetConfig.colorimetry = d->hdr_on ? NVKMS_OUTPUT_COLORIMETRY_BT2100 : NVKMS_OUTPUT_COLORIMETRY_DEFAULT;
            /* never post-composition passthrough: NVKMS only takes it with precomp passthrough, no scaling and no hardware
             * cursor (ValidateColorPassthroughFlipState) and refused every HDR10 mode set because of it (K1 reinicio27) */
            hc->modeSetConfig.postcompColorPassthrough = NV_FALSE;
            if (d->hdr_on) {
                if (!hc->modeSetConfig.colorBpc) hc->modeSetConfig.colorBpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_10;
                hc->modeSetConfig.olut.enabled = NV_FALSE;   /* no gamma ramp on PQ content */
                hc->modeSetConfig.olut.lutSurface = 0; hc->modeSetConfig.olut.lutEntries = 0;
            }
            if (hc->flags.modeChanged) {
                hc->flags.hdrInfoFrameChanged = NV_TRUE; hc->flags.colorimetryChanged = NV_TRUE;
                hc->flags.postcompColorPassthroughChanged = NV_TRUE; hc->flags.olutChanged = NV_TRUE;
            }
        }
    }
}

enum nvgfb_status nvgfb_apply(struct nvgfb_dev *d, const struct NvKmsKapiRequestedModeSetConfig *cfg,
                              enum NvKmsFlipResult *flip_result)
{
    if (flip_result) *flip_result = NV_KMS_FLIP_RESULT_INVALID_PARAMS;
    if (!d || !cfg || !d->k || !d->dev || !d->k->applyModeSetConfig)
        return NVGFB_ERR_ARGS;
    if (d->asleep) return fail(d, NVGFB_ERR_ASLEEP, "apply: asleep");
    if (cfg == &d->cfg) xform_decorate(d, &d->cfg);
    struct NvKmsKapiModeSetReplyConfig *reply = &d->reply;
    z(reply, sizeof *reply);
    if (!d->k->applyModeSetConfig(d->dev, cfg, reply, NV_FALSE)) {
        if (flip_result) *flip_result = reply->flipResult;
        return fail(d, NVGFB_ERR_VALIDATE, "applyModeSetConfig(validate)");
    }
    z(reply, sizeof *reply);
    if (d->notif) {   /* the slot this commit will use reads "not begun" until the display writes it */
        NvU32 h;
        for (h = 0; h < NVKMS_KAPI_MAX_HEADS; h++)
            if (cfg->headsMask & (1u << h))
                d->notif(d->notif_ctx, d->dev, h, NVKMS_KAPI_LAYER_PRIMARY_IDX, NVGFB_NOTIF_ARM, 0);
    }
    if (!d->k->applyModeSetConfig(d->dev, cfg, reply, NV_TRUE)) {
        if (flip_result) *flip_result = reply->flipResult;
        return fail(d, NVGFB_ERR_COMMIT, "applyModeSetConfig(commit)");
    }
    if (flip_result) *flip_result = reply->flipResult;
    return NVGFB_OK;
}

/* ---- the single pipe ---------------------------------------------------------------------------------------- */

void nvgfb_scanout_dims(const struct nvgfb_display *p, NvU32 *w, NvU32 *h)
{
    NvU32 i, mw = 0, mh = 0;
    for (i = 0; p && i < p->nmodes; i++) {
        if (p->modes[i].width > mw) mw = p->modes[i].width;
        if (p->modes[i].height > mh) mh = p->modes[i].height;
    }
    if (w) *w = mw;
    if (h) *h = mh;
}

/* The shared scanout holds the largest mode, sides swapped at 90/270. */
void nvgfb_scanout_dims_rot(const struct nvgfb_dev *d, const struct nvgfb_display *p, NvU32 *w, NvU32 *h)
{
    NvU32 sw, sh;
    nvgfb_scanout_dims(p, &sw, &sh);
    if (d->rot == NVKMS_ROTATION_90 || d->rot == NVKMS_ROTATION_270) { NvU32 t = sw; sw = sh; sh = t; }
    if (w) *w = sw;
    if (h) *h = sh;
}

/* desk_w x desk_h when it fits this raster (1x to 2x), else the raster. */
void nvgfb_desk_dims(const struct nvgfb_dev *d, const struct nvgfb_mode *m, NvU32 *w, NvU32 *h)
{
    NvU32 sw = m ? m->width : 0, sh = m ? m->height : 0;
    if (d && m && d->desk_w >= sw && d->desk_h >= sh && d->desk_w <= 2u * sw && d->desk_h <= 2u * sh) {
        sw = d->desk_w; sh = d->desk_h;
    }
    if (w) *w = sw;
    if (h) *h = sh;
}

/* The buffer mode mi needs: the shared scanout size, grown for a HiDPI desktop. */
static void light_dims(const struct nvgfb_dev *d, const struct nvgfb_display *p, NvU32 mi, NvU32 *w, NvU32 *h)
{
    NvU32 dw, dh;
    nvgfb_scanout_dims_rot(d, p, w, h);
    nvgfb_desk_dims(d, &p->modes[mi], &dw, &dh);
    if (d->rot == NVKMS_ROTATION_0 && dw > *w) *w = dw;
    if (d->rot == NVKMS_ROTATION_0 && dh > *h) *h = dh;
}

int nvgfb_light_reallocates(const struct nvgfb_dev *d, NvU32 di, NvU32 mi)
{
    NvU32 w, h;
    if (!d || di >= d->ndisplays || mi >= d->disp[di].nmodes) return 1;
    light_dims(d, &d->disp[di], mi, &w, &h);
    return !d->buf[0].surf || d->buf[0].width != w || d->buf[0].height != h;
}

#include "nvgfb_vibrance.inc"

/* F13: the requested colour controls on a modeset. Returns whether anything was changed. */
static int color_decorate(const struct nvgfb_dev *d, struct NvKmsKapiHeadRequestedConfig *h)
{
    if (d->color_bpc) h->modeSetConfig.colorBpc = (enum NvKmsDpyAttributeColorBpcValue)d->color_bpc;
    if (d->color_format) h->modeSetConfig.colorFormat = (enum NvKmsDpyAttributeRequestedColorFormatValue)(d->color_format - 1);
    if (d->vibrance) {
        int m[3][3];
        struct NvKmsKapiLayerRequestedConfig *pl = &h->layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX];
        nvgfb_vibrance_matrix(d->vibrance, m);
        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) pl->config.csc.m[r][c] = m[r][c];
    }
    return d->color_bpc || d->color_format || d->vibrance;
}

/* The first mode set was refused (the reference driver saw it on an RTX 3060: black screen at login). The firmware may hold this
 * display on another head, so the same mode goes again with every other head switched off in the same commit; then the
 * display's other timings of the same raster, which the buffer already fits. *mi: the mode that was taken. */
static enum nvgfb_status first_light_retry(struct nvgfb_dev *d, const struct nvgfb_display *p, NvU32 head, NvU32 *mi,
                                           const struct nvgfb_buffer *b, NvU32 dw, NvU32 dh)
{
    struct NvKmsKapiRequestedModeSetConfig *cfg = &d->cfg;
    const NvU32 want = *mi;
    enum nvgfb_status s = NVGFB_ERR_VALIDATE;
    NvU32 k, h;

    for (k = 0; k <= p->nmodes; k++) {
        const NvU32 i = k ? k - 1 : want;   /* the asked one first, then the list's order */
        const struct nvgfb_mode *m = &p->modes[i];
        if (k && (i == want || m->width != p->modes[want].width || m->height != p->modes[want].height)) continue;
        nvgfb_build_modeset(cfg, head, p->handle, &m->kmode, b->surf, dw, dh, NV_TRUE);
        nvgfb_gc_decorate(d, &cfg->headRequestedConfig[head]);
        for (h = 0; h < d->caps.num_heads && h < NVKMS_KAPI_MAX_HEADS; h++) {
            struct NvKmsKapiHeadRequestedConfig *o = &cfg->headRequestedConfig[h];
            if (h == head) continue;
            cfg->headsMask |= 1u << h;
            o->modeSetConfig.bActive = NV_FALSE;
            o->modeSetConfig.numDisplays = 0;
            o->modeSetConfig.olutFpNormScale = NVKMS_OLUT_FP_NORM_SCALE_DEFAULT;
            o->flags.activeChanged = NV_TRUE;
            o->flags.displaysChanged = NV_TRUE;
        }
        s = nvgfb_apply(d, cfg, 0);
        if (s == NVGFB_OK) { *mi = i; return s; }
    }
    return s;
}

enum nvgfb_status nvgfb_light(struct nvgfb_dev *d, NvU32 di, NvU32 mi)
{
    struct nvgfb_display *p;
    struct nvgfb_mode *m;
    NvU32 head;
    enum nvgfb_status s;

    if (!d || di >= d->ndisplays) return NVGFB_ERR_ARGS;
    struct NvKmsKapiRequestedModeSetConfig *cfg = &d->cfg;
    p = &d->disp[di];
    if (!p->connected || mi >= p->nmodes) return fail(d, NVGFB_ERR_NO_MODE, "light: mode index");
    m = &p->modes[mi];
    head = nvgfb_pick_head(p->head_mask, d->caps.num_heads);
    if (head == NVGFB_NO_INDEX) return fail(d, NVGFB_ERR_NO_DISPLAY, "light: no head");
    if (nvgfb_flip_pending(d)) return fail(d, NVGFB_ERR_FLIP_BUSY, "light: flip pending");

    /* Single-head core: never free the scanout of a different still-active head. */
    if (d->head_on && head != d->head)
        return fail(d, NVGFB_ERR_FLIP_BUSY, "light: another head is active");

    const int replace = nvgfb_light_reallocates(d, di, mi);
    struct nvgfb_buffer candidate;
    z(&candidate, sizeof candidate);
    struct nvgfb_buffer *next = &d->buf[0];
    if (replace) {
        NvU32 sw, sh;
        light_dims(d, p, mi, &sw, &sh);
        s = nvgfb_buffer_alloc(d, &candidate, sw, sh, d->buf[0].format, d->no_kernel_map ? NV_FALSE : NV_TRUE);
        if (s != NVGFB_OK) return s;
        next = &candidate;
    }
    NvU32 dw, dh;
    nvgfb_desk_dims(d, m, &dw, &dh);
    nvgfb_build_modeset(cfg, head, p->handle, &m->kmode, next->surf, dw, dh, NV_TRUE);
    nvgfb_gc_decorate(d, &cfg->headRequestedConfig[head]);   /* the gamma and the cursor survive a mode change */
    const int coloured = color_decorate(d, &cfg->headRequestedConfig[head]);
    s = nvgfb_apply(d, cfg, 0);
    if (s != NVGFB_OK && coloured) {   /* a combination this link refuses must not leave the screen dark */
        d->color_bpc = d->color_format = 0; d->vibrance = 0;
        nvgfb_build_modeset(cfg, head, p->handle, &m->kmode, next->surf, dw, dh, NV_TRUE);
        nvgfb_gc_decorate(d, &cfg->headRequestedConfig[head]);
        s = nvgfb_apply(d, cfg, 0);
    }
    if (s != NVGFB_OK && !d->head_on)   /* nothing of ours is lit: a refusal here is a black screen at login */
        s = first_light_retry(d, p, head, &mi, next, dw, dh);
    if (s != NVGFB_OK) {
        if (replace) nvgfb_buffer_free(d, &candidate);
        return s;
    }
    if (replace) {
        /* The caller dropped its old aperture before entry. Only a successful
         * modeset may replace the buffer owned by this core. */
        nvgfb_buffer_free(d, &d->buf[0]);
        d->buf[0] = candidate;
    }
    d->active_disp = di; d->head = head; d->mode = mi; d->head_on = 1;
    nvgfb_gc_modeset_done(d);
    d->flip.front = 0; d->flip.queued = NVGFB_NO_INDEX; d->ext_front = 0;
    return NVGFB_OK;
}

enum nvgfb_status nvgfb_flip_to(struct nvgfb_dev *d, NvU32 bi, NvBool tearing)
{
    struct NvKmsKapiRequestedModeSetConfig *cfg = &d->cfg;
    struct nvgfb_buffer *b;
    enum nvgfb_status s;
    if (!d || bi >= NVGFB_NUM_BUFFERS || d->active_disp == NVGFB_NO_INDEX) return NVGFB_ERR_ARGS;
    b = &d->buf[bi];
    if (!b->surf) return NVGFB_ERR_ARGS;
    if (nvgfb_flip_pending(d)) return fail(d, NVGFB_ERR_FLIP_BUSY, "flip: pending");
    if (d->mode == NVGFB_NO_INDEX || d->mode >= d->disp[d->active_disp].nmodes) return NVGFB_ERR_ARGS;
    {   /* the buffer may be larger than the mode (sized for the largest one): scan out the mode's rectangle */
        const struct nvgfb_mode *m = &d->disp[d->active_disp].modes[d->mode];
        NvU32 sw, sh;
        nvgfb_src_dims(d, m, &sw, &sh);
        if (b->width < sw || b->height < sh) return fail(d, NVGFB_ERR_SIZE, "flip: buffer smaller than mode");
        NvU32 fw, fh;
        nvgfb_desk_dims(d, m, &fw, &fh);
        nvgfb_build_flip(cfg, d->head, d->disp[d->active_disp].handle, &m->kmode, b->surf, fw, fh, tearing);
    }
    d->flip.waited_vblanks = 0; d->flip.ev_seen = 0; d->flip.cancelled = 0;
    d->flip.queued = bi;                                 /* before commit: the event may beat the return */
    s = nvgfb_apply(d, cfg, 0);
    if (s != NVGFB_OK) { d->flip.queued = NVGFB_NO_INDEX; return s; }
    d->flip.submitted++;
    return NVGFB_OK;
}

int nvgfb_flip_occurred(struct nvgfb_dev *d, NvU32 head, NvU32 layer, NvU64 vblank_ns)
{
    if (!d || head != d->head || layer != NVKMS_KAPI_LAYER_PRIMARY_IDX) return 0;
    d->flip.completed++;
    if (d->flip.queued == NVGFB_NO_INDEX) return 0;
    const int st = d->flip.cancelled ? NVGFB_DONE_CANCELLED : 0;
    d->flip.front = d->flip.queued;
    d->flip.queued = NVGFB_NO_INDEX;
    d->flip.cancelled = 0; d->flip.waited_vblanks = 0; d->flip.ev_seen = 0; d->flip.nocommit = 0;
    if (d->flip.front == NVGFB_EXT_BUF) {
        nvgfb_flip_done_fn done = d->ext.done;
        void *ctx = d->ext.ctx;
        d->ext_front = d->ext.surf;
        d->ext.cbh = 0;                  /* the producer callback fired before the plane could latch */
        d->ext.done = 0;
        d->ext.sem_used = 0;             /* the display released it (DONE): a late producer callback is stale */
        if (done) done(ctx, head, vblank_ns, st);
    } else {
        nvgfb_flip_done_fn hd = d->home.done;
        void *hctx = d->home.ctx;
        d->ext_front = 0;
        d->home.done = 0; d->home.ctx = 0;
        if (hd) hd(hctx, head, vblank_ns, st);   /* NVGAccelerator's return to buffer 0 latched */
    }
    return 1;
}

enum nvgfb_status nvgfb_head_power(struct nvgfb_dev *d, NvBool on)
{
    struct nvgfb_display *p;
    struct nvgfb_mode *m;
    enum nvgfb_status s;
    if (!d || d->active_disp >= d->ndisplays) return NVGFB_ERR_ARGS;
    p = &d->disp[d->active_disp];
    if (d->mode >= p->nmodes || d->head >= d->caps.num_heads) return NVGFB_ERR_ARGS;
    m = &p->modes[d->mode];
    if (nvgfb_flip_pending(d)) return fail(d, NVGFB_ERR_FLIP_BUSY, "power: flip pending");
    struct NvKmsKapiRequestedModeSetConfig *cfg = &d->cfg;
    const NvBool external = d->flip.front == NVGFB_EXT_BUF;
    if (on) {
        /* Wake on the driver's home scanout. Do not drop the external
         * surface's lifetime protection until the modeset succeeds. */
        const NvU32 bi = external ? 0 : d->flip.front;
        if (bi >= NVGFB_NUM_BUFFERS || !d->buf[bi].surf)
            return fail(d, NVGFB_ERR_ARGS, "power: invalid front buffer");
        NvU32 pw, ph;
        nvgfb_desk_dims(d, m, &pw, &ph);
        nvgfb_build_modeset(cfg, d->head, p->handle, &m->kmode, d->buf[bi].surf, pw, ph, NV_TRUE);
    } else {
        /* Head-off does not use a buffer; NVGFB_EXT_BUF is not an array index. */
        nvgfb_build_head_off(cfg, d->head, p->handle, &m->kmode);
    }
    s = nvgfb_apply(d, cfg, 0);
    if (s == NVGFB_OK) {
        d->head_on = on ? 1 : 0;
        if (on && external) { d->flip.front = 0; d->ext_front = 0; }
    }
    return s;
}

/* ---- system sleep -------------------------------------------------------------------------------------------- */

enum nvgfb_status nvgfb_sleep(struct nvgfb_dev *d)
{
    enum nvgfb_status s = NVGFB_OK;
    if (!d) return NVGFB_ERR_ARGS;
    if (d->asleep) return NVGFB_OK;
    nvgfb_flip_abandon(d);                    /* a flip that will never latch: its producer learns now */
    d->wake_lit = d->head_on && d->active_disp < d->ndisplays ? 1 : 0;
    if (d->wake_lit) s = nvgfb_head_power(d, NV_FALSE);
    d->head_on = 0;                           /* whatever the commit said: the RM takes the display down next */
    d->asleep = 1;
    return s;
}

enum nvgfb_status nvgfb_wake(struct nvgfb_dev *d)
{
    struct nvgfb_display *p;
    struct nvgfb_mode *m;
    enum nvgfb_status s;
    if (!d) return NVGFB_ERR_ARGS;
    /* awake with wake_lit still set: an earlier wake's commit failed, this call is its retry (F2) */
    if (!d->asleep && !d->wake_lit) return NVGFB_OK;
    d->asleep = 0;
    if (!d->wake_lit) return NVGFB_OK;
    if (d->active_disp >= d->ndisplays) { d->wake_lit = 0; return NVGFB_ERR_ARGS; }
    p = &d->disp[d->active_disp];
    if (!p->connected || d->mode >= p->nmodes || d->head >= d->caps.num_heads || !d->buf[0].surf) {
        d->wake_lit = 0;   /* a hotplug relights it when it comes back */
        return fail(d, NVGFB_ERR_NO_DISPLAY, "wake: the display or its mode is gone");
    }
    m = &p->modes[d->mode];
    NvU32 hw, hh;
    nvgfb_desk_dims(d, m, &hw, &hh);
    nvgfb_build_modeset(&d->cfg, d->head, p->handle, &m->kmode, d->buf[0].surf, hw, hh, NV_TRUE);
    nvgfb_gc_decorate(d, &d->cfg.headRequestedConfig[d->head]);
    s = nvgfb_apply(d, &d->cfg, 0);
    if (s != NVGFB_OK) return s;             /* wake_lit stays: the caller may try again */
    d->wake_lit = 0;
    nvgfb_gc_modeset_done(d);
    d->head_on = 1;
    d->flip.front = 0; d->flip.queued = NVGFB_NO_INDEX; d->ext_front = 0;
    return NVGFB_OK;
}

/* ---- F3: external surfaces --------------------------------------------------------------------------------- */

static struct NvKmsKapiSurface *scache_get(struct nvgfb_dev *d, struct NvKmsKapiMemory *mem, NvU32 w, NvU32 h,
                                           NvU32 pitch, enum NvKmsSurfaceMemoryFormat fmt)
{
    struct NvKmsKapiCreateSurfaceParams sp;
    NvU32 i, victim = NVGFB_NO_INDEX;
    struct nvgfb_scache *e;
    for (i = 0; i < NVGFB_SURF_CACHE; i++) {
        e = &d->scache[i];
        if (e->surf && e->mem == mem && e->w == w && e->h == h && e->pitch == pitch && e->fmt == fmt) {
            e->tick = ++d->stick;
            return e->surf;
        }
    }
    for (i = 0; i < NVGFB_SURF_CACHE; i++) {     /* a free slot, else the least recently used one not in use */
        e = &d->scache[i];
        if (!e->surf) { victim = i; break; }
        if (e->surf == d->ext_front || (d->flip.queued == NVGFB_EXT_BUF && e->surf == d->ext.surf)) continue;
        if (victim == NVGFB_NO_INDEX || e->tick < d->scache[victim].tick) victim = i;
    }
    if (victim == NVGFB_NO_INDEX) return 0;
    e = &d->scache[victim];
    if (e->surf) d->k->destroySurface(d->dev, e->surf);
    z(e, sizeof *e);
    z(&sp, sizeof sp);
    sp.planes[0].memory = mem; sp.planes[0].offset = 0; sp.planes[0].pitch = pitch;
    sp.width = w; sp.height = h; sp.format = fmt;
    sp.explicit_layout = NV_TRUE; sp.layout = NvKmsSurfaceMemoryLayoutPitch;
    e->surf = d->k->createSurface(d->dev, &sp);
    if (!e->surf) return 0;
    e->mem = mem; e->w = w; e->h = h; e->pitch = pitch; e->fmt = fmt; e->tick = ++d->stick;
    return e->surf;
}

static void ext_sem_cb(void *p)
{
    struct nvgfb_dev *d = (struct nvgfb_dev *)p;
    if (d->defer) d->defer(d->defer_ctx, d->ext.sem_index);
    else nvgfb_sem_signal(d, d->ext.sem_index);
}

void nvgfb_sem_signal(struct nvgfb_dev *d, NvU32 sem_index)
{
    if (d && d->k && d->k->signalDisplaySemaphore) d->k->signalDisplaySemaphore(d->dev, sem_index);
}

/* An external flip that will not complete (commit refused, device closing): undo the waits, tell the producer. */
static void ext_abandon(struct nvgfb_dev *d, int status)
{
    nvgfb_flip_done_fn done = d->ext.done;
    void *ctx = d->ext.ctx;
    if (d->ext.cbh && d->k->unregisterSemaphoreSurfaceCallback)
        d->k->unregisterSemaphoreSurfaceCallback(d->dev, d->ext.ss, d->ext.ss_index, d->ext.wait_value, d->ext.cbh);
    if (d->ext.sem_used && d->k->cancelDisplaySemaphore) d->k->cancelDisplaySemaphore(d->dev, d->ext.sem_index);
    z(&d->ext, sizeof d->ext);
    if (done) done(ctx, d->head, 0, status);
}

enum nvgfb_status nvgfb_flip_ext(struct nvgfb_dev *d, struct NvKmsKapiMemory *mem, NvU32 w, NvU32 h, NvU32 pitch,
                                 enum NvKmsSurfaceMemoryFormat fmt, enum NvKmsSurfaceMemoryLayout layout,
                                 struct NvKmsKapiSemaphoreSurface *ss, NvU64 ss_index, NvU64 wait_value,
                                 nvgfb_flip_done_fn done, void *ctx, NvBool tearing)
{
    struct NvKmsKapiRequestedModeSetConfig *cfg;
    struct NvKmsKapiLayerConfig *l;
    struct NvKmsKapiSurface *surf;
    NvU32 bpp = nvgfb_bytes_per_pixel(fmt), i;
    enum nvgfb_status s;

    if (!d || !d->dev || !mem || d->active_disp == NVGFB_NO_INDEX || d->mode == NVGFB_NO_INDEX) return NVGFB_ERR_ARGS;
    if (layout != NvKmsSurfaceMemoryLayoutPitch) return fail(d, NVGFB_ERR_FORMAT, "flip_ext: layout (pitch only)");
    if (!bpp || !(d->caps.primary_formats & (1ull << fmt))) return fail(d, NVGFB_ERR_FORMAT, "flip_ext: format");
    if (!w || !h || (NvU64)pitch < (NvU64)w * bpp || (d->caps.pitch_align && pitch % d->caps.pitch_align))
        return fail(d, NVGFB_ERR_SIZE, "flip_ext: size/pitch");
    {   /* 1:1 on the primary layer: the surface must be the mode's size */
        const struct nvgfb_mode *m = &d->disp[d->active_disp].modes[d->mode];
        NvU32 ew, eh;
        nvgfb_src_dims(d, m, &ew, &eh);   /* what the compositor draws: sides swapped at 90/270 */
        if (w != ew || h != eh) return fail(d, NVGFB_ERR_SIZE, "flip_ext: not the mode's size");
    }
    if (nvgfb_flip_pending(d)) return fail(d, NVGFB_ERR_FLIP_BUSY, "flip_ext: pending");
    if (ss && (!d->k->tryInitDisplaySemaphore || !d->k->signalDisplaySemaphore || !d->k->cancelDisplaySemaphore ||
               !d->k->registerSemaphoreSurfaceCallback || !d->k->unregisterSemaphoreSurfaceCallback || !d->num_disp_sems))
        return fail(d, NVGFB_ERR_SEMAPHORE, "flip_ext: KAPI lacks display semaphores");

    surf = scache_get(d, mem, w, h, pitch, fmt);
    if (!surf) return fail(d, NVGFB_ERR_SURFACE, "flip_ext: createSurface");
    if (!ss && d->flip.front == NVGFB_EXT_BUF && surf == d->ext_front) {   /* already on screen, nothing to wait for */
        z(&d->ext, sizeof d->ext);
        d->ext.surf = surf; d->ext.done = done; d->ext.ctx = ctx;
        d->flip.waited_vblanks = 0; d->flip.ev_seen = 0; d->flip.cancelled = 0;
        d->flip.nocommit = 1; d->flip.nocommits++;
        d->flip.queued = NVGFB_EXT_BUF;
        return NVGFB_OK;
    }

    z(&d->ext, sizeof d->ext);
    d->ext.surf = surf; d->ext.done = done; d->ext.ctx = ctx;
    cfg = &d->cfg;
    /* in the mode's orientation: nvgfb_apply swaps the sides at 90/270 (w x h already are the swapped ones) */
    NvU32 xw, xh;
    nvgfb_desk_dims(d, &d->disp[d->active_disp].modes[d->mode], &xw, &xh);
    nvgfb_build_flip(cfg, d->head, d->disp[d->active_disp].handle, &d->disp[d->active_disp].modes[d->mode].kmode,
                     surf, xw, xh, tearing);
    l = &cfg->headRequestedConfig[d->head].layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX].config;

    if (ss) {
        for (i = 0; i < d->num_disp_sems; i++) {
            NvU32 idx = d->next_sem++ % d->num_disp_sems;
            if (d->k->tryInitDisplaySemaphore(d->dev, idx)) { d->ext.sem_index = idx; d->ext.sem_used = 1; break; }
        }
        if (!d->ext.sem_used) { z(&d->ext, sizeof d->ext); return fail(d, NVGFB_ERR_SEMAPHORE, "flip_ext: pool exhausted"); }
        l->syncParams.semaphoreSpecified = NV_TRUE;
        l->syncParams.u.semaphore.index = d->ext.sem_index;
        d->ext.ss = ss; d->ext.ss_index = ss_index; d->ext.wait_value = wait_value;
        switch (d->k->registerSemaphoreSurfaceCallback(d->dev, ss, ext_sem_cb, d, ss_index, wait_value, 0, &d->ext.cbh)) {
        case NVKMS_KAPI_REG_WAITER_SUCCESS:
            break;
        case NVKMS_KAPI_REG_WAITER_ALREADY_SIGNALLED:
            d->ext.cbh = 0;
            nvgfb_sem_signal(d, d->ext.sem_index);   /* producer already done: release before the commit */
            d->ext.sem_released = 1;
            break;
        default:
            d->ext.cbh = 0; d->ext.done = 0;
            ext_abandon(d, -1);
            return fail(d, NVGFB_ERR_SEMAPHORE, "flip_ext: registerSemaphoreSurfaceCallback");
        }
    }

    d->flip.waited_vblanks = 0; d->flip.ev_seen = 0; d->flip.cancelled = 0;
    d->flip.queued = NVGFB_EXT_BUF;              /* before commit: FLIP_OCCURRED may beat the return */
    {
        enum NvKmsFlipResult fr = NV_KMS_FLIP_RESULT_INVALID_PARAMS;
        s = nvgfb_apply(d, cfg, &fr);
        d->flip.last_flip_result = (NvU32)fr;
    }
    if (s != NVGFB_OK) {
        d->flip.queued = NVGFB_NO_INDEX;
        d->ext.done = 0;                         /* the caller learns it from the return value, not from done() */
        ext_abandon(d, -1);
        return s;
    }
    d->flip.submitted++;
    return NVGFB_OK;
}

static int notif_query(struct nvgfb_dev *d, NvU64 *ts)
{
    *ts = 0;
    return d->notif ? d->notif(d->notif_ctx, d->dev, d->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, NVGFB_NOTIF_QUERY, ts) : -1;
}

int nvgfb_flip_event(struct nvgfb_dev *d, NvU64 vblank_ns)
{
    NvU64 ts;
    if (!d) return 0;
    d->flip.events++;
    if (d->flip.queued == NVGFB_NO_INDEX || d->flip.nocommit) return 0;   /* completed by the notifier / nothing sent */
    if (notif_query(d, &ts) == 0) {
        /* K1 boot 18: one event per flip, the notifier never reading finished, not even 120 vblanks later. The event
         * comes from the display's own notifier write (awaken), so it is the witness, as in nvidia-drm. Only an event
         * before the first vblank poll since the commit is held to that poll (a late modeset event cannot complete a
         * flip committed just after it, before the display could have latched it). */
        d->flip.stale_events++;
        if (!d->flip.waited_vblanks) { d->flip.ev_seen = 1; return 0; }
        d->flip.event_only++;
    }
    d->flip.by_event++;
    return nvgfb_flip_occurred(d, d->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, vblank_ns);
}

int nvgfb_flip_vblank(struct nvgfb_dev *d, NvU64 vblank_ns)
{
    NvU64 ts;
    if (!d || d->flip.queued == NVGFB_NO_INDEX) return 0;
    d->flip.waited_vblanks++;
    if (d->flip.nocommit) return nvgfb_flip_occurred(d, d->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, vblank_ns);
    if (notif_query(d, &ts) == 1) {
        d->flip.by_notifier++;
        return nvgfb_flip_occurred(d, d->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, ts ? ts : vblank_ns);
    }
    if (d->flip.ev_seen) {   /* its event came before this poll */
        d->flip.event_only++; d->flip.by_event++;
        return nvgfb_flip_occurred(d, d->head, NVKMS_KAPI_LAYER_PRIMARY_IDX, vblank_ns);
    }
    if (!d->flip.cancelled || d->flip.waited_vblanks < NVGFB_CANCEL_VBLANKS) return 0;
    /* cancelled and still no witness: drop it in software. The surface may still be scanned out or latch later, so an
     * external one stays on ext_front (forget answers busy) until another flip latches. */
    d->flip.hard_abandons++;
    if (d->flip.queued == NVGFB_EXT_BUF) {
        nvgfb_flip_done_fn done = d->ext.done;
        void *ctx = d->ext.ctx;
        d->ext_front = d->ext.surf;
        z(&d->ext, sizeof d->ext);           /* waits already released by the cancel */
        if (done) done(ctx, d->head, 0, -1);
    } else {
        home_abandon(d, -1);
    }
    d->flip.queued = NVGFB_NO_INDEX;
    d->flip.cancelled = 0; d->flip.waited_vblanks = 0; d->flip.ev_seen = 0;
    return 1;
}

enum nvgfb_status nvgfb_flip_cancel(struct nvgfb_dev *d)
{
    if (!d) return NVGFB_ERR_ARGS;
    if (d->flip.queued == NVGFB_NO_INDEX) return NVGFB_OK;
    d->flip.cancels++;
    if (d->flip.queued == NVGFB_EXT_BUF) {
        if (d->ext.cbh && d->k->unregisterSemaphoreSurfaceCallback)
            d->k->unregisterSemaphoreSurfaceCallback(d->dev, d->ext.ss, d->ext.ss_index, d->ext.wait_value, d->ext.cbh);
        d->ext.cbh = 0;
        if (d->ext.sem_used && !d->ext.sem_released) {   /* the display stops waiting for the producer */
            nvgfb_sem_signal(d, d->ext.sem_index);
            d->ext.sem_released = 1;
        }
    }
    if (!d->flip.cancelled) d->flip.waited_vblanks = 0;
    d->flip.cancelled = 1;
    return NVGFB_OK;
}

void nvgfb_sem_deferred(struct nvgfb_dev *d, NvU32 sem_index)
{
    if (!d) return;
    if (d->flip.queued != NVGFB_EXT_BUF || !d->ext.sem_used || d->ext.sem_released || d->ext.sem_index != sem_index) {
        d->flip.sem_stale++;
        return;
    }
    nvgfb_sem_signal(d, sem_index);
    d->ext.sem_released = 1;
    d->flip.sem_signals++;
}

void nvgfb_flip_abandon(struct nvgfb_dev *d)
{
    if (!d || d->flip.queued == NVGFB_NO_INDEX) return;
    if (d->flip.queued == NVGFB_EXT_BUF) ext_abandon(d, -1);
    else home_abandon(d, -1);
    d->flip.queued = NVGFB_NO_INDEX; d->flip.nocommit = 0;
}

enum nvgfb_status nvgfb_flip_home(struct nvgfb_dev *d, nvgfb_flip_done_fn done, void *ctx, NvBool tearing)
{
    enum nvgfb_status s;
    if (!d || !d->buf[0].surf) return NVGFB_ERR_ARGS;
    if (nvgfb_flip_pending(d)) return fail(d, NVGFB_ERR_FLIP_BUSY, "flip_home: pending");
    d->home.done = done; d->home.ctx = ctx;   /* before the commit: the event may beat the return */
    if (d->flip.front == 0 && !d->ext_front) {   /* buffer 0 already on screen: nothing for NVKMS to do */
        d->flip.waited_vblanks = 0; d->flip.ev_seen = 0; d->flip.cancelled = 0;
        d->flip.nocommit = 1; d->flip.nocommits++;
        d->flip.queued = 0;
        return NVGFB_OK;
    }
    s = nvgfb_flip_to(d, 0, tearing);
    if (s != NVGFB_OK) { d->home.done = 0; d->home.ctx = 0; }
    return s;
}

enum nvgfb_status nvgfb_forget_memory(struct nvgfb_dev *d, struct NvKmsKapiMemory *mem)
{
    NvU32 i;
    if (!d || !mem) return NVGFB_ERR_ARGS;
    for (i = 0; i < NVGFB_SURF_CACHE; i++) {
        struct nvgfb_scache *e = &d->scache[i];
        if (e->mem != mem || !e->surf) continue;
        if (e->surf == d->ext_front || (d->flip.queued == NVGFB_EXT_BUF && e->surf == d->ext.surf))
            return NVGFB_ERR_SURFACE_BUSY;
    }
    for (i = 0; i < NVGFB_SURF_CACHE; i++) {
        struct nvgfb_scache *e = &d->scache[i];
        if (e->mem != mem || !e->surf) continue;
        d->k->destroySurface(d->dev, e->surf);
        z(e, sizeof *e);
    }
    return NVGFB_OK;
}

/* ---- IOKit detailed timing --------------------------------------------------------------------------------- */

void nvgfb_dt_from_kapi(const struct NvKmsKapiDisplayModeTimings *t, struct nvgfb_dt *o)
{
    z(o, sizeof *o);
    o->pixel_clock_hz = t->pixelClockHz;
    o->h_active = t->hVisible; o->h_blank = t->hTotal - t->hVisible;
    o->h_sync_offset = t->hSyncStart - t->hVisible; o->h_sync_width = t->hSyncEnd - t->hSyncStart;
    o->v_active = t->vVisible; o->v_blank = t->vTotal - t->vVisible;
    o->v_sync_offset = t->vSyncStart - t->vVisible; o->v_sync_width = t->vSyncEnd - t->vSyncStart;
    o->h_sync_positive = t->flags.hSyncPos ? 1 : 0;
    o->v_sync_positive = t->flags.vSyncPos ? 1 : 0;
}

int nvgfb_dt_to_kapi(const struct nvgfb_dt *i, struct NvKmsKapiDisplayModeTimings *t)
{
    NvU64 tot;
    if (!i || !t || !i->h_active || !i->v_active || !i->pixel_clock_hz || i->pixel_clock_hz > 0xffffffffull) return 0;
    if (i->h_blank > 0xffffffffu - i->h_active || i->v_blank > 0xffffffffu - i->v_active ||
        i->h_sync_offset > i->h_blank || i->h_sync_width > i->h_blank - i->h_sync_offset ||
        i->v_sync_offset > i->v_blank || i->v_sync_width > i->v_blank - i->v_sync_offset) return 0;
    z(t, sizeof *t);
    t->pixelClockHz = (NvU32)i->pixel_clock_hz;
    t->hVisible = i->h_active; t->hSyncStart = i->h_active + i->h_sync_offset;
    t->hSyncEnd = t->hSyncStart + i->h_sync_width; t->hTotal = i->h_active + i->h_blank;
    t->vVisible = i->v_active; t->vSyncStart = i->v_active + i->v_sync_offset;
    t->vSyncEnd = t->vSyncStart + i->v_sync_width; t->vTotal = i->v_active + i->v_blank;
    t->flags.hSyncPos = i->h_sync_positive ? 1 : 0; t->flags.hSyncNeg = i->h_sync_positive ? 0 : 1;
    t->flags.vSyncPos = i->v_sync_positive ? 1 : 0; t->flags.vSyncNeg = i->v_sync_positive ? 0 : 1;
    tot = (NvU64)t->hTotal * t->vTotal;
    {
        NvU64 refresh = ((NvU64)t->pixelClockHz * 1000u + tot / 2) / tot;
        if (!refresh || refresh > 0xffffffffull) { z(t, sizeof *t); return 0; }
        t->refreshRate = (NvU32)refresh;
    }
    return 1;
}

/* ---- EDID -------------------------------------------------------------------------------------------------- */

NvU32 nvgfb_edid_block(const struct nvgfb_display *p, NvU32 block, NvU8 *out, NvU32 out_len)
{
    NvU32 off;
    if (!p || !out || block == 0 || out_len < 128) return 0;
    if (block > p->edid_len / 128u || p->edid_len > sizeof p->edid) return 0;
    off = (block - 1) * 128u;
    cp(out, p->edid + off, 128);
    return 128;
}

/* unused helper kept for callers that compare EDIDs byte for byte (hotplug of an identical monitor) */
int nvgfb_edid_equal(const struct nvgfb_display *a, const struct nvgfb_display *b);
int nvgfb_edid_equal(const struct nvgfb_display *a, const struct nvgfb_display *b)
{
    return a && b && a->edid_len <= sizeof a->edid && b->edid_len <= sizeof b->edid &&
           a->edid_len == b->edid_len && same(a->edid, b->edid, a->edid_len);
}

/* ---- diagnostic test pattern ---------------------------------------------------------------------------------- */

NvU32 nvgfb_pattern_pixel(NvU32 x, NvU32 y, NvU32 w, NvU32 h)
{
    static const NvU32 bars[8] = { 0xffffff, 0xffff00, 0x00ffff, 0x00ff00, 0xff00ff, 0xff0000, 0x0000ff, 0x000000 };
    NvU32 g;
    if (x < 4 || y < 4 || x + 4 >= w || y + 4 >= h) return 0xffffffffu;
    if (y < (NvU32)(((NvU64)h * 2u) / 3u)) return 0xff000000u | bars[(NvU32)(((NvU64)x * 8u) / w)];
    g = (NvU32)(((NvU64)x * 255u) / (w > 1 ? w - 1 : 1));
    return 0xff000000u | (g << 16) | (g << 8) | g;
}

void nvgfb_pattern(void *dst, NvU32 pitch, NvU32 w, NvU32 h)
{
    NvU32 x, y;
    if (!dst || !w || !h || (NvU64)pitch < (NvU64)w * 4u) return;
    for (y = 0; y < h; y++) {
        NvU32 *row = (NvU32 *)(void *)((NvU8 *)dst + (NvU64)y * pitch);
        for (x = 0; x < w; x++) row[x] = nvgfb_pattern_pixel(x, y, w, h);
    }
}

/* ---- presentation transforms: rotation, DSR, HDR10 ---------------------------------------------------------- */

enum nvgfb_status nvgfb_set_rotation(struct nvgfb_dev *d, NvU32 rot)
{
    struct NvKmsRRParams rr;
    if (!d || rot > NVKMS_ROTATION_270) return NVGFB_ERR_ARGS;
    /* The display engine's windows only scan out from a corner (0, 180 and reflections): 90/270 are asserted invalid
     * in nvkms-evo3.c and fall back to 0, whatever validRRTransforms says (K1 13-dic: a 1080x1920 box, not rotated).
     * Quarter turns would need NVKMS's head surface, which KAPI does not drive. */
    if (rot == NVKMS_ROTATION_90 || rot == NVKMS_ROTATION_270)
        return fail(d, NVGFB_ERR_UNSUPPORTED, "rotation: quarter turns are not scanned out by the window hardware");
    z(&rr, sizeof rr);
    rr.rotation = (enum NvKmsRotation)rot;
    if (rot != NVKMS_ROTATION_0 && !(d->caps.primary_rr & (1u << NvKmsRRParamsToCapBit(&rr))))
        return fail(d, NVGFB_ERR_UNSUPPORTED, "rotation: not offered by the primary layer");
    d->rot = (NvU8)rot;
    return NVGFB_OK;
}

enum nvgfb_status nvgfb_set_hdr(struct nvgfb_dev *d, const struct NvKmsHDRStaticMetadata *md)
{
    if (!d) return NVGFB_ERR_ARGS;
    d->hdr_touched = 1;
    if (md) { cp(&d->hdr_md, md, sizeof *md); d->hdr_on = 1; }
    else { z(&d->hdr_md, sizeof d->hdr_md); d->hdr_on = 0; }
    return NVGFB_OK;
}

void nvgfb_src_dims(const struct nvgfb_dev *d, const struct nvgfb_mode *m, NvU32 *w, NvU32 *h)
{
    NvU32 sw, sh;
    nvgfb_desk_dims(d, m, &sw, &sh);
    if (d && (d->rot == NVKMS_ROTATION_90 || d->rot == NVKMS_ROTATION_270)) { NvU32 t = sw; sw = sh; sh = t; }
    if (w) *w = sw;
    if (h) *h = sh;
}

NvU32 nvgfb_add_dsr(struct nvgfb_display *p, const NvU32 *pct, NvU32 n, NvU32 max_w, NvU32 max_h)
{
    NvU32 i, j, added = 0;
    const struct nvgfb_mode *nat;
    if (!p || !pct || p->native >= p->nmodes) return 0;
    nat = &p->modes[p->native];
    for (i = 0; i < n && p->nmodes < NVGFB_MAX_MODES; i++) {
        const NvU32 w = (nat->width * pct[i] / 100u) & ~7u, hh = (nat->height * pct[i] / 100u) & ~1u;
        int dup = 0;
        if (pct[i] <= 100u || (max_w && w > max_w) || (max_h && hh > max_h) || w > 0xffffu || hh > 0xffffu) continue;
        for (j = 0; j < p->nmodes; j++)
            if (p->modes[j].width == w && p->modes[j].height == hh && p->modes[j].refresh_mhz == nat->refresh_mhz) dup = 1;
        if (dup) continue;
        cp(&p->modes[p->nmodes], nat, sizeof *nat);
        p->modes[p->nmodes].width = w;
        p->modes[p->nmodes].height = hh;
        p->modes[p->nmodes].preferred = 0;
        p->modes[p->nmodes].native = 0;
        p->modes[p->nmodes].scaled = 1;
        p->nmodes++;
        added++;
    }
    return added;
}
