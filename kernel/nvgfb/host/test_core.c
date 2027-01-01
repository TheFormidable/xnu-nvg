/*
 * Host unit tests for the NVGFramebuffer core.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * What this proves: that the core calls the selected official NVIDIA KAPI the way nvkms-kapi.h documents it (order of
 * calls, request contents, error paths, flip bookkeeping, hotplug diffing). What it does NOT prove: anything about
 * the GPU. The KAPI here is a recording test double with canned answers; no display engine is involved and no
 * result of this file may be reported as display functionality.
 */
#include "nvgfb_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- recording KAPI double ---------------------------------------------------------------------------------- */

struct fake_mem { NvU64 size; struct NvKmsKapiAllocateMemoryParams p; NvU8 *backing; };
struct fake_surf { struct NvKmsKapiCreateSurfaceParams p; };

static struct {
    int dev_allocs, dev_frees, owner, events_mask;
    int connected[3];
    int dynamic_fail;   /* 1 + index of handle whose query fails */
    struct NvKmsKapiDisplayMode modes[8]; NvBool pref[8]; NvBool valid[8]; int nmodes;
    int applies, commits, last_commit_flag;
    struct NvKmsKapiRequestedModeSetConfig last_cfg;
    int refuse_commit;
    NvU32 need_heads; NvU32 need_hz;   /* first light: refuse any commit whose headsMask (or refresh, mHz) is another */
    int edid_alt;       /* display 0 answers another monitor's EDID (vendor, product, serial) on the same port */
    int edid_real;      /* display 0: 1 a valid 2-block EDID, 2 the same with a bad base-block checksum */
    int mem_live, surf_live, maps_live;
    struct fake_mem *last_mem; struct fake_surf *last_surf;
    void (*cb)(const struct NvKmsKapiEvent *); void *priv;
} F;
static int fake_dev_token;

static struct NvKmsKapiDevice *f_alloc(const struct NvKmsKapiAllocateDeviceParams *p)
{ F.dev_allocs++; F.cb = p->eventCallback; F.priv = p->privateData; return (struct NvKmsKapiDevice *)&fake_dev_token; }
static void f_free(struct NvKmsKapiDevice *d) { (void)d; F.dev_frees++; }
static NvBool f_grab(struct NvKmsKapiDevice *d) { (void)d; F.owner = 1; return NV_TRUE; }
static void f_release(struct NvKmsKapiDevice *d) { (void)d; F.owner = 0; }
static NvBool f_interest(const struct NvKmsKapiDevice *d, const NvU32 m) { (void)d; F.events_mask = (int)m; return NV_TRUE; }
static NvBool f_res(struct NvKmsKapiDevice *d, struct NvKmsKapiDeviceResourcesInfo *ri)
{
    (void)d;
    ri->numHeads = 4; ri->numConnectors = 4;
    ri->caps.pitchAlignment = 256; ri->caps.hasVideoMemory = 1;
    ri->caps.maxWidthInPixels = 32768; ri->caps.maxHeightInPixels = 32768;
    ri->supportedSurfaceMemoryFormats[NVKMS_KAPI_LAYER_PRIMARY_IDX] =
        (1ull << NvKmsSurfaceMemoryFormatX8R8G8B8) | (1ull << NvKmsSurfaceMemoryFormatA8R8G8B8);
    ri->caps.layer[0].validCompositionModes = 1u << NVKMS_COMPOSITION_BLENDING_MODE_OPAQUE;
    ri->caps.layer[0].validRRTransforms = 0x7;   /* 0, 90 and 180 degrees; not 270 */
    ri->vtFbBaseAddress = 0xe0000000ull; ri->vtFbSize = 8u << 20;
    ri->caps.numDisplaySemaphores = 4;
    return NV_TRUE;
}
/* displays: 0x100 DP (physical 1), 0x200 HDMI (physical 3), 0x400 DP (physical 0) */
static const NvKmsKapiDisplay H[3] = { 0x100, 0x200, 0x400 };
static NvBool f_displays(struct NvKmsKapiDevice *d, NvU32 *n, NvKmsKapiDisplay *h)
{ (void)d; if (h) memcpy(h, H, sizeof H); *n = 3; return NV_TRUE; }
static int idx_of(NvKmsKapiDisplay h) { for (int i = 0; i < 3; i++) if (H[i] == h) return i; return -1; }
static NvBool f_conn(struct NvKmsKapiDevice *d, NvKmsKapiConnector c, struct NvKmsKapiConnectorInfo *ci)
{
    (void)d; ci->handle = c;
    ci->type = c == 2 ? NVKMS_CONNECTOR_TYPE_HDMI : NVKMS_CONNECTOR_TYPE_DP;
    ci->signalFormat = c == 2 ? NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS : NVKMS_CONNECTOR_SIGNAL_FORMAT_DP;
    ci->physicalIndex = c == 1 ? 1 : c == 2 ? 3 : 0;
    return NV_TRUE;
}
static NvBool f_static(struct NvKmsKapiDevice *d, NvKmsKapiDisplay h, struct NvKmsKapiStaticDisplayInfo *si)
{
    (void)d; int i = idx_of(h); if (i < 0) return NV_FALSE;
    si->handle = h; si->connectorHandle = (NvKmsKapiConnector)(i + 1); si->headMask = i == 0 ? 0xf : 0xc;
    return NV_TRUE;
}
static NvBool f_dynamic(struct NvKmsKapiDevice *d, struct NvKmsKapiDynamicDisplayParams *p)
{
    (void)d; int i = idx_of(p->handle); if (i < 0 || F.dynamic_fail == i + 1) return NV_FALSE;
    p->connected = (NvU32)F.connected[i];
    if (p->connected) {
        p->edid.bufferSize = 256;
        for (int b = 0; b < 256; b++) p->edid.buffer[b] = (NvU8)(b ^ i);
        if (i == 0 && F.edid_alt) for (int b = 8; b < 18; b++) p->edid.buffer[b] ^= 0x55;
        if (i == 0 && F.edid_real) {
            static const NvU8 hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
            for (int b = 0; b < 8; b++) p->edid.buffer[b] = hdr[b];
            p->edid.buffer[126] = 1;
            for (int blk = 0; blk < 256; blk += 128) {
                NvU8 sum = 0;
                for (int b = 0; b < 127; b++) sum = (NvU8)(sum + p->edid.buffer[blk + b]);
                p->edid.buffer[blk + 127] = (NvU8)(0u - sum);
            }
            if (F.edid_real == 2) p->edid.buffer[127] ^= 1;
        }
    }
    return NV_TRUE;
}
static int f_mode(struct NvKmsKapiDevice *d, NvKmsKapiDisplay h, NvU32 idx, struct NvKmsKapiDisplayMode *m,
                  NvBool *valid, NvBool *pref)
{
    (void)d; (void)h;
    if ((int)idx >= F.nmodes) return 0;
    *m = F.modes[idx]; *valid = F.valid[idx]; *pref = F.pref[idx];
    return 1;
}
static struct NvKmsKapiMemory *f_amem(struct NvKmsKapiDevice *d, struct NvKmsKapiAllocateMemoryParams *p)
{
    (void)d; struct fake_mem *m = calloc(1, sizeof *m); m->size = p->size; m->p = *p; m->p.compressible = 0;
    m->backing = calloc(1, (size_t)p->size); F.mem_live++; F.last_mem = m;
    return (struct NvKmsKapiMemory *)m;
}
static void f_fmem(struct NvKmsKapiDevice *d, struct NvKmsKapiMemory *mm)
{ (void)d; struct fake_mem *m = (struct fake_mem *)mm; free(m->backing); free(m); F.mem_live--; }
static NvBool f_map(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *mm, NvKmsKapiMappingType t, void **va)
{ (void)d; if (t != NVKMS_KAPI_MAPPING_TYPE_KERNEL) return NV_FALSE; *va = ((struct fake_mem *)mm)->backing; F.maps_live++; return NV_TRUE; }
static void f_unmap(const struct NvKmsKapiDevice *d, const struct NvKmsKapiMemory *mm, NvKmsKapiMappingType t, const void *va)
{ (void)d; (void)mm; (void)t; (void)va; F.maps_live--; }
static struct NvKmsKapiSurface *f_csurf(struct NvKmsKapiDevice *d, struct NvKmsKapiCreateSurfaceParams *p)
{ (void)d; struct fake_surf *s = calloc(1, sizeof *s); s->p = *p; F.surf_live++; F.last_surf = s; return (struct NvKmsKapiSurface *)s; }
static void f_dsurf(struct NvKmsKapiDevice *d, struct NvKmsKapiSurface *s) { (void)d; free(s); F.surf_live--; }
static NvBool f_apply(struct NvKmsKapiDevice *d, const struct NvKmsKapiRequestedModeSetConfig *c,
                      struct NvKmsKapiModeSetReplyConfig *r, const NvBool commit)
{
    (void)d; F.applies++; F.last_commit_flag = commit; F.last_cfg = *c;
    if ((F.need_heads && c->headsMask != F.need_heads) ||
        (F.need_hz && c->headRequestedConfig[0].modeSetConfig.mode.timings.refreshRate != F.need_hz)) return NV_FALSE;
    if (commit) { F.commits++; if (F.refuse_commit) { r->flipResult = NV_KMS_FLIP_RESULT_IN_PROGRESS; return NV_FALSE; } }
    r->flipResult = NV_KMS_FLIP_RESULT_SUCCESS;
    return NV_TRUE;
}

static struct {
    int init_ok[4], inited[4], signalled[4], cancelled[4];
    NvKmsKapiRegisterWaiterResult reg_result;
    NvKmsSemaphoreSurfaceCallbackProc *cb; void *cb_data; NvU64 cb_index, cb_wait, cb_new; int unregistered;
} S;
static int sem_cb_token;
static NvBool f_tryinit(struct NvKmsKapiDevice *d, NvU32 i) { (void)d; if (i >= 4 || !S.init_ok[i]) return NV_FALSE; S.inited[i]++; return NV_TRUE; }
static void f_signal(struct NvKmsKapiDevice *d, NvU32 i) { (void)d; if (i < 4) S.signalled[i]++; }
static void f_cancel(struct NvKmsKapiDevice *d, NvU32 i) { (void)d; if (i < 4) S.cancelled[i]++; }
static NvKmsKapiRegisterWaiterResult f_reg(struct NvKmsKapiDevice *d, struct NvKmsKapiSemaphoreSurface *ss,
    NvKmsSemaphoreSurfaceCallbackProc *cb, void *data, NvU64 index, NvU64 wait, NvU64 nv,
    struct NvKmsKapiSemaphoreSurfaceCallback **h)
{
    (void)d; (void)ss;
    S.cb = cb; S.cb_data = data; S.cb_index = index; S.cb_wait = wait; S.cb_new = nv;
    *h = S.reg_result == NVKMS_KAPI_REG_WAITER_SUCCESS ? (struct NvKmsKapiSemaphoreSurfaceCallback *)&sem_cb_token : NULL;
    return S.reg_result;
}
static NvBool f_unreg(struct NvKmsKapiDevice *d, struct NvKmsKapiSemaphoreSurface *ss, NvU64 i, NvU64 w,
                      struct NvKmsKapiSemaphoreSurfaceCallback *h)
{ (void)d; (void)ss; (void)i; (void)w; (void)h; S.unregistered++; return NV_TRUE; }

static struct NvKmsKapiFunctionsTable T = {
    .versionString = NVGFB_KAPI_VERSION,
    .allocateDevice = f_alloc, .freeDevice = f_free, .grabOwnership = f_grab, .releaseOwnership = f_release,
    .declareEventInterest = f_interest, .getDeviceResourcesInfo = f_res, .getDisplays = f_displays,
    .getConnectorInfo = f_conn, .getStaticDisplayInfo = f_static, .getDynamicDisplayInfo = f_dynamic,
    .getDisplayMode = f_mode, .allocateMemory = f_amem, .freeMemory = f_fmem, .mapMemory = f_map,
    .unmapMemory = f_unmap, .createSurface = f_csurf, .destroySurface = f_dsurf, .applyModeSetConfig = f_apply,
    .tryInitDisplaySemaphore = f_tryinit, .signalDisplaySemaphore = f_signal, .cancelDisplaySemaphore = f_cancel,
    .registerSemaphoreSurfaceCallback = f_reg, .unregisterSemaphoreSurfaceCallback = f_unreg,
};

static struct NvKmsKapiDisplayMode mk(NvU32 w, NvU32 h, NvU32 hfp, NvU32 hs, NvU32 hbp, NvU32 vfp, NvU32 vs,
                                      NvU32 vbp, NvU32 khz, int il)
{
    struct NvKmsKapiDisplayMode m; memset(&m, 0, sizeof m);
    m.timings.pixelClockHz = khz * 1000u;
    m.timings.hVisible = w; m.timings.hSyncStart = w + hfp; m.timings.hSyncEnd = w + hfp + hs; m.timings.hTotal = w + hfp + hs + hbp;
    m.timings.vVisible = h; m.timings.vSyncStart = h + vfp; m.timings.vSyncEnd = h + vfp + vs; m.timings.vTotal = h + vfp + vs + vbp;
    m.timings.flags.interlaced = il ? 1 : 0;
    snprintf(m.name, sizeof m.name, "%ux%u", w, h);
    return m;
}

static void setup_modes(void)
{
    F.nmodes = 0;
#define ADD(m, v, p) do { F.modes[F.nmodes] = (m); F.valid[F.nmodes] = (v); F.pref[F.nmodes] = (p); F.nmodes++; } while (0)
    ADD(mk(1920, 1080, 88, 44, 148, 4, 5, 36, 148500, 0), NV_TRUE, NV_FALSE);   /* 1080p60 (CEA) */
    ADD(mk(2560, 1440, 48, 32, 80, 3, 5, 33, 241500, 0), NV_TRUE, NV_FALSE);    /* 1440p60 CVT-RB */
    ADD(mk(2560, 1440, 48, 32, 80, 3, 5, 99, 694300, 0), NV_TRUE, NV_TRUE);     /* 1440p 165 Hz, EDID preferred */
    ADD(mk(1920, 1080, 88, 44, 148, 2, 5, 15, 74250, 1), NV_TRUE, NV_FALSE);    /* 1080i: dropped */
    ADD(mk(3840, 2160, 176, 88, 296, 8, 10, 72, 594000, 0), NV_FALSE, NV_FALSE);/* NVKMS says invalid: dropped */
    ADD(mk(1920, 1080, 88, 44, 148, 4, 5, 36, 148500, 0), NV_TRUE, NV_FALSE);   /* duplicate: dropped */
#undef ADD
}

static struct nvgfb_dev D;   /* large: static, as in the kext */
static struct nvgfb_display Pending[NVGFB_MAX_DISPLAYS];
static void ext_done(void *c, NvU32 h, NvU64 ns, int st)
{
    struct done_ctx { int *n; int *st; NvU64 *ns; } *dc = c;
    (void)h; (*dc->n)++; *dc->st = st; *dc->ns = ns;
}
/* NVGDisplay's notifier reader: arm resets the slot, the "display" sets nf_fin when the flip latches */
static int nf_fin, nf_arms, nf_queries;
static int f_notif(void *ctx, struct NvKmsKapiDevice *dev, NvU32 head, NvU32 layer, int op, NvU64 *ts)
{
    (void)ctx; (void)dev; (void)head; (void)layer;
    if (op == NVGFB_NOTIF_ARM) { nf_arms++; nf_fin = 0; return 0; }
    nf_queries++; *ts = nf_fin ? 4242 : 0;
    return nf_fin;
}
static int events_seen;
static void on_event(const struct NvKmsKapiEvent *e) { (void)e; events_seen++; }

int main(void)
{
    enum nvgfb_status s;
    NvU32 changed = 0;

    {   /* nvgfb_start_mode (nvgfbhz) */
        static struct nvgfb_display P;
        memset(&P, 0, sizeof P);
        const NvU32 hz[4] = { 60000, 100000, 84905, 59940 };
        for (int i = 0; i < 4; i++) { P.modes[i].width = 1920; P.modes[i].height = 1080; P.modes[i].refresh_mhz = hz[i]; }
        P.modes[4].width = 1280; P.modes[4].height = 720; P.modes[4].refresh_mhz = 120000;
        P.nmodes = 5; P.native = 0;
        CHECK(nvgfb_start_mode(&P, 0) == 0);     /* default: native */
        CHECK(nvgfb_start_mode(&P, 1) == 1);     /* fastest at the native raster, not the 720p one */
        CHECK(nvgfb_start_mode(&P, 85) == 2);    /* at most 85 Hz */
        CHECK(nvgfb_start_mode(&P, 30) == 0);    /* nothing below: native */
        CHECK(nvgfb_start_mode(NULL, 1) == NVGFB_NO_INDEX);
    }
    {   /* C-146: the refresh macOS is told (and the display link paces GL's swap interval by) is the mode's own:
         * 100 Hz from NVKMS's RRx1k, or from the timing when NVKMS leaves it 0 -- never a fixed 60 */
        struct NvKmsKapiDisplayModeTimings t;
        memset(&t, 0, sizeof t);
        t.hTotal = 2200; t.vTotal = 1125; t.pixelClockHz = 247500000u;
        CHECK(nvgfb_refresh_mhz(&t) == 100000);
        t.refreshRate = 143856;
        CHECK(nvgfb_refresh_mhz(&t) == 143856);
    }
    /* table checks */
    {
        struct NvKmsKapiFunctionsTable bad = T;
        bad.versionString = "not-the-selected-release";
        CHECK(nvgfb_check_table(&bad) == NVGFB_ERR_VERSION);
        bad = T; bad.applyModeSetConfig = NULL;
        CHECK(nvgfb_check_table(&bad) == NVGFB_ERR_TABLE);
        CHECK(nvgfb_check_table(&T) == NVGFB_OK);
        CHECK(T.getFlipPendingStatus == NULL);   /* no selected OGKM implementation; core uses semaphore-surface notifiers */
    }

    /* open */
    s = nvgfb_open(&D, &T, 0x100, &D, on_event);
    CHECK(s == NVGFB_OK);
    CHECK(F.owner == 1 && F.dev_allocs == 1);
    CHECK(F.events_mask == ((1 << NVKMS_EVENT_TYPE_DPY_CHANGED) | (1 << NVKMS_EVENT_TYPE_DYNAMIC_DPY_CONNECTED) |
                            (1 << NVKMS_EVENT_TYPE_FLIP_OCCURRED)));
    CHECK(D.caps.num_heads == 4 && D.caps.pitch_align == 256 && D.caps.vtfb_size == (8u << 20));
    CHECK(F.cb == on_event && F.priv == &D);

    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_ERR_ARGS); /* missing scratch fails closed */
    D.pending_disp = Pending;
    /* enumerate: DP at 0x100 and DP at 0x400 connected, HDMI not */
    setup_modes();
    F.connected[0] = 1; F.connected[1] = 0; F.connected[2] = 1;
    s = nvgfb_enumerate(&D, &changed);
    CHECK(s == NVGFB_OK);
    CHECK(D.ndisplays == 3);
    CHECK(changed & NVGFB_CHANGED_CONNECTION);
    CHECK(D.disp[0].connected && !D.disp[1].connected && D.disp[2].connected);
    CHECK(D.disp[0].nmodes == 3);                       /* interlaced, invalid and duplicate dropped */
    CHECK(D.disp[0].modes[0].width == 2560 && D.disp[0].modes[0].refresh_mhz > D.disp[0].modes[1].refresh_mhz);
    CHECK(D.disp[0].native == 0 && D.disp[0].modes[0].preferred && D.disp[0].modes[0].native);
    CHECK(D.disp[0].modes[2].width == 1920);
    {   /* C-047: the timing range macOS gets covers every mode of every connected display */
        NvU64 clk = 0; NvU32 hz = 0, i, k;
        NvU64 want_clk = 0; NvU32 want_hz = 0;
        nvgfb_timing_limits(&D, &clk, &hz);
        for (i = 0; i < D.ndisplays; i++)
            for (k = 0; D.disp[i].connected && k < D.disp[i].nmodes; k++) {
                const struct nvgfb_mode *m = &D.disp[i].modes[k];
                if (m->kmode.timings.pixelClockHz > want_clk) want_clk = m->kmode.timings.pixelClockHz;
                if ((m->refresh_mhz + 999u) / 1000u > want_hz) want_hz = (m->refresh_mhz + 999u) / 1000u;
            }
        CHECK(want_clk && clk == want_clk && hz == want_hz);
        nvgfb_timing_limits(NULL, &clk, &hz);
        CHECK(clk == 0 && hz == 0);
    }
    CHECK(D.disp[0].modes[1].refresh_mhz > 59000 && D.disp[0].modes[1].refresh_mhz < 61000);
    CHECK(D.disp[0].modes[0].refresh_mhz > 164000 && D.disp[0].modes[0].refresh_mhz < 166000);
    CHECK(D.disp[0].connector_type == NVKMS_CONNECTOR_TYPE_DP && D.disp[0].physical_index == 1);
    CHECK(D.disp[0].edid_len == 256);

    /* near-identical rates of one size collapse to one entry; the preferred one wins; distinct rates stay */
    {
        static struct nvgfb_display P;
        struct NvKmsKapiDisplayMode a, b, c, e;
        memset(&P, 0, sizeof P); memset(&a, 0, sizeof a);
        a.timings.hVisible = 640; a.timings.vVisible = 480; a.timings.hTotal = 800; a.timings.vTotal = 525;
        a.timings.hSyncStart = 656; a.timings.hSyncEnd = 752; a.timings.vSyncStart = 490; a.timings.vSyncEnd = 492;
        a.timings.pixelClockHz = 25175000;
        b = a; b.timings.pixelClockHz = 25170000;                  /* 59.940 vs 59.929 Hz: one entry */
        CHECK(nvgfb_mode_add(&P, &a, NV_FALSE) == 1 && nvgfb_mode_add(&P, &b, NV_TRUE) == 0 && P.nmodes == 1);
        CHECK(P.modes[0].preferred && P.modes[0].kmode.timings.pixelClockHz == 25170000);
        c = a; c.timings.hTotal = 2200; c.timings.vTotal = 1125; c.timings.hVisible = 1920; c.timings.vVisible = 1080;
        c.timings.hSyncStart = 2008; c.timings.hSyncEnd = 2052; c.timings.vSyncStart = 1084; c.timings.vSyncEnd = 1089;
        c.timings.pixelClockHz = 148500000;                         /* 60.000 Hz */
        e = c; e.timings.pixelClockHz = 148351648;                  /* 59.940 Hz */
        CHECK(nvgfb_mode_add(&P, &c, NV_FALSE) == 1 && nvgfb_mode_add(&P, &e, NV_FALSE) == 1 && P.nmodes == 3);
    }

    /* C-163/C-170: NVKMS lists more modes than the table holds; the large and fast ones listed last (an ultrawide's
     * native 5120x1440 and a 165 Hz rate) are kept, the smallest give way, and the preferred one is never dropped */
    {
        static struct nvgfb_display P;
        struct NvKmsKapiDisplayMode m;
        memset(&P, 0, sizeof P);
        NvU32 i, have_uw = 0, have_165 = 0, have_pref = 0;
        for (i = 0; i < NVGFB_MAX_MODES + 16; i++) {           /* 640..: one size per entry, all 60 Hz */
            memset(&m, 0, sizeof m);
            m.timings.hVisible = 640 + 8 * i; m.timings.vVisible = 480; m.timings.hTotal = m.timings.hVisible + 160;
            m.timings.vTotal = 525; m.timings.hSyncStart = m.timings.hVisible + 16; m.timings.hSyncEnd = m.timings.hVisible + 112;
            m.timings.vSyncStart = 490; m.timings.vSyncEnd = 492;
            m.timings.pixelClockHz = (NvU32)((NvU64)m.timings.hTotal * 525u * 60u);
            (void)nvgfb_mode_add(&P, &m, i == 0 ? NV_TRUE : NV_FALSE);   /* the smallest is the EDID-preferred */
        }
        CHECK(P.nmodes == NVGFB_MAX_MODES);
        memset(&m, 0, sizeof m);
        m.timings.hVisible = 5120; m.timings.vVisible = 1440; m.timings.hTotal = 5280; m.timings.vTotal = 1481;
        m.timings.hSyncStart = 5168; m.timings.hSyncEnd = 5200; m.timings.vSyncStart = 1443; m.timings.vSyncEnd = 1453;
        m.timings.pixelClockHz = 469185600;                         /* 60 Hz */
        CHECK(nvgfb_mode_add(&P, &m, NV_FALSE) == 1);
        m.timings.hVisible = 1920; m.timings.vVisible = 1080; m.timings.hTotal = 2000; m.timings.vTotal = 1111;
        m.timings.hSyncStart = 1968; m.timings.hSyncEnd = 2000 - 0; m.timings.vSyncStart = 1083; m.timings.vSyncEnd = 1088;
        m.timings.pixelClockHz = 366630000;                         /* 165 Hz */
        CHECK(nvgfb_mode_add(&P, &m, NV_FALSE) == 1);
        CHECK(P.nmodes == NVGFB_MAX_MODES);
        nvgfb_modes_finish(&P);
        for (i = 0; i < P.nmodes; i++) {
            if (P.modes[i].width == 5120 && P.modes[i].height == 1440) have_uw = 1;
            if (P.modes[i].width == 1920 && P.modes[i].refresh_mhz / 1000 == 165) have_165 = 1;
            if (P.modes[i].preferred && P.modes[i].width == 640) have_pref = 1;
        }
        CHECK(have_uw && have_165 && have_pref);
        CHECK(P.modes[P.native].width == 640);                      /* native still the EDID-preferred */
    }

    /* lowest physical connector wins among external SST displays */
    CHECK(nvgfb_pick_display(&D) == 2);
    CHECK(nvgfb_pick_head(0xc, 4) == 2 && nvgfb_pick_head(0, 4) == NVGFB_NO_INDEX && nvgfb_pick_head(0x10, 4) == NVGFB_NO_INDEX);

    /* EDID blocks for IODisplay */
    {
        NvU8 blk[128];
        CHECK(nvgfb_edid_block(&D.disp[0], 1, blk, sizeof blk) == 128 && blk[5] == 5);
        CHECK(nvgfb_edid_block(&D.disp[0], 2, blk, sizeof blk) == 128 && blk[0] == 128);
        CHECK(nvgfb_edid_block(&D.disp[0], 3, blk, sizeof blk) == 0);
        CHECK(nvgfb_edid_block(&D.disp[0], 0, blk, sizeof blk) == 0);
    }

    /* IOKit detailed timing round trip */
    {
        struct nvgfb_dt dt; struct NvKmsKapiDisplayModeTimings back;
        struct NvKmsKapiDisplayMode m = mk(2560, 1440, 48, 32, 80, 3, 5, 99, 694300, 0);
        m.timings.flags.hSyncPos = 1; m.timings.flags.vSyncNeg = 1;
        nvgfb_dt_from_kapi(&m.timings, &dt);
        CHECK(dt.h_active == 2560 && dt.h_blank == 160 && dt.h_sync_offset == 48 && dt.h_sync_width == 32);
        CHECK(dt.v_active == 1440 && dt.v_blank == 107 && dt.v_sync_offset == 3 && dt.v_sync_width == 5);
        CHECK(dt.h_sync_positive == 1 && dt.v_sync_positive == 0 && dt.pixel_clock_hz == 694300000ull);
        CHECK(nvgfb_dt_to_kapi(&dt, &back) == 1);
        CHECK(back.hTotal == m.timings.hTotal && back.vSyncEnd == m.timings.vSyncEnd && back.hSyncStart == m.timings.hSyncStart);
        CHECK(back.refreshRate > 164900 && back.refreshRate < 165100);
        dt.h_sync_width = 1000;
        CHECK(nvgfb_dt_to_kapi(&dt, &back) == 0);
    }

    /* pitch / sizes */
    CHECK(nvgfb_pitch(2560, 4, 256) == 10240);
    CHECK(nvgfb_pitch(1366, 4, 256) == 5632);
    CHECK(nvgfb_pitch(0xffffffffu, 4, 256) == 0);
    CHECK(nvgfb_scanout_span(7680, 1920, 1080, 8294400, 8294400));
    CHECK(!nvgfb_scanout_span(7680, 1920, 1080, 8294400, 8294399));
    CHECK(!nvgfb_scanout_span(7679, 1920, 1080, 8294400, 8294400));
    CHECK(!nvgfb_scanout_span(4, 0xffffffffu, 1, 4, 4));
    CHECK(!nvgfb_scanout_span(0, 1, 1, 4, 4));
    CHECK(nvgfb_surface_bytes(10240, 1440) % 65536 == 0 && nvgfb_surface_bytes(10240, 1440) >= 10240ull * 1440);
    CHECK(nvgfb_bytes_per_pixel(NvKmsSurfaceMemoryFormatR16G16B16A16) == 8);

    /* light display 0x100 at its native mode */
    {
        NvU32 di = 0, mi = D.disp[0].native;
        int applies0 = F.applies;
        CHECK(mi == 0 || D.disp[0].modes[mi - 1].width != D.disp[0].modes[mi].width ||
              D.disp[0].modes[mi - 1].height != D.disp[0].modes[mi].height);   /* preferred first among its size */
        CHECK(nvgfb_light_reallocates(&D, di, mi) == 1);          /* no buffer yet */
        CHECK(nvgfb_light_reallocates(&D, di, 999) == 1 && nvgfb_light_reallocates(&D, 99, mi) == 1);
        s = nvgfb_light(&D, di, mi);
        CHECK(s == NVGFB_OK);
        CHECK(nvgfb_light_reallocates(&D, di, mi) == 0);          /* relight at the same size keeps the buffer */
        CHECK(F.applies == applies0 + 2 && F.commits == 1 && F.last_commit_flag == 1);   /* validate, then commit */
        CHECK(D.head == 0 && D.head_on && D.active_disp == 0);
        CHECK(F.last_mem->p.type == NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT && F.last_mem->p.useVideoMemory &&
              F.last_mem->p.noDisplayCaching && F.last_mem->p.layout == NvKmsSurfaceMemoryLayoutPitch);
        CHECK(F.last_surf->p.planes[0].pitch == 10240 && F.last_surf->p.width == 2560 && F.last_surf->p.height == 1440);
        CHECK(F.last_surf->p.format == NvKmsSurfaceMemoryFormatX8R8G8B8 && F.last_surf->p.explicit_layout);
        CHECK(D.buf[0].kva != NULL && F.maps_live == 1);
        const struct NvKmsKapiHeadRequestedConfig *h = &F.last_cfg.headRequestedConfig[0];
        CHECK(F.last_cfg.headsMask == 1);
        CHECK(h->modeSetConfig.bActive && h->modeSetConfig.numDisplays == 1 && h->modeSetConfig.displays[0] == 0x100);
        CHECK(h->modeSetConfig.mode.timings.hVisible == 2560 && h->modeSetConfig.mode.timings.pixelClockHz == 694300000u);
        CHECK(h->flags.modeChanged && h->flags.displaysChanged && h->flags.activeChanged);
        CHECK(h->flags.olutFpNormScaleChanged && h->modeSetConfig.olutFpNormScale == NVKMS_OLUT_FP_NORM_SCALE_DEFAULT);
        /* C-074: the output colour format and depth are NVKMS's choice (YCbCr for a mode the sink only takes that way) */
        CHECK(h->flags.colorFormatChanged && h->modeSetConfig.colorFormat == NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_UNKNOWN);
        CHECK(h->flags.colorBpcChanged && h->modeSetConfig.colorBpc == NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_UNKNOWN);
        const struct NvKmsKapiLayerRequestedConfig *pl = &h->layerRequestedConfig[0];
        CHECK(pl->config.surface == (struct NvKmsKapiSurface *)F.last_surf && pl->flags.surfaceChanged);
        CHECK(pl->config.srcWidth == 2560 && pl->config.dstWidth == 2560 && pl->config.srcHeight == 1440);
        CHECK(pl->config.compParams.compMode == NVKMS_COMPOSITION_BLENDING_MODE_OPAQUE);
        CHECK(pl->config.csc.m[0][0] == 0x10000 && pl->config.csc.m[1][1] == 0x10000 && pl->config.csc.m[2][2] == 0x10000);
        CHECK(pl->config.minPresentInterval == 1 && !pl->config.tearing);
        for (int l = 1; l < NVKMS_KAPI_LAYER_MAX; l++)
            CHECK(h->layerRequestedConfig[l].config.surface == NULL && h->layerRequestedConfig[l].flags.surfaceChanged);
    }

    /* a smaller mode scans out of the same buffer (sized for the largest mode): no reallocation, same pitch,
     * the layer reads the mode's rectangle; then back to native */
    {
        NvU32 di = 0, nat = D.disp[0].native, small = NVGFB_NO_INDEX, sw = 0, sh = 0;
        for (NvU32 i = 0; i < D.disp[0].nmodes; i++)
            if (D.disp[0].modes[i].width < D.disp[0].modes[nat].width) { small = i; break; }
        nvgfb_scanout_dims(&D.disp[0], &sw, &sh);
        CHECK(sw == D.buf[0].width && sh == D.buf[0].height && sw >= 2560);
        CHECK(small != NVGFB_NO_INDEX);
        if (small != NVGFB_NO_INDEX) {
            struct NvKmsKapiSurface *surf0 = D.buf[0].surf;
            int allocs0 = F.mem_live;
            CHECK(nvgfb_light_reallocates(&D, di, small) == 0);
            CHECK(nvgfb_light(&D, di, small) == NVGFB_OK && D.buf[0].surf == surf0 && F.mem_live == allocs0);
            const struct NvKmsKapiLayerRequestedConfig *pl = &F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0];
            CHECK(pl->config.srcWidth == D.disp[0].modes[small].width && pl->config.dstWidth == D.disp[0].modes[small].width);
            CHECK(pl->config.srcHeight == D.disp[0].modes[small].height);
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK && D.buf[0].surf == surf0 && D.mode == nat);
            /* F7: a HiDPI desktop grows the buffer and is what the layer reads; the raster stays the mode */
            D.desk_w = D.disp[0].modes[nat].width * 3 / 2; D.desk_h = D.disp[0].modes[nat].height * 3 / 2;
            CHECK(nvgfb_light_reallocates(&D, di, nat) == 1);
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK && D.buf[0].width == D.desk_w && D.buf[0].height == D.desk_h);
            const struct NvKmsKapiLayerConfig *hl = &F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0].config;
            CHECK(hl->srcWidth == D.desk_w && hl->srcHeight == D.desk_h && hl->dstWidth == D.disp[0].modes[nat].width);
            D.desk_w = D.desk_h = 0;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK && D.buf[0].width == sw);
            surf0 = D.buf[0].surf;
            /* F6: HDR rides on every commit of the head, flips included, with 10 bpc and no output LUT */
            struct NvKmsHDRStaticMetadata md; memset(&md, 0, sizeof md); md.maxCLL = 300;
            CHECK(nvgfb_set_hdr(&D, &md) == NVGFB_OK && nvgfb_light(&D, di, nat) == NVGFB_OK);
            const struct NvKmsKapiHeadRequestedConfig *hh = &F.last_cfg.headRequestedConfig[0];
            CHECK(hh->modeSetConfig.hdrInfoFrame.enabled && hh->modeSetConfig.colorimetry == NVKMS_OUTPUT_COLORIMETRY_BT2100);
            CHECK(hh->modeSetConfig.colorBpc == 10 && !hh->modeSetConfig.postcompColorPassthrough && !hh->modeSetConfig.olut.enabled);
            CHECK(nvgfb_set_hdr(&D, NULL) == NVGFB_OK && nvgfb_light(&D, di, nat) == NVGFB_OK);
            CHECK(!hh->modeSetConfig.hdrInfoFrame.enabled && !hh->modeSetConfig.postcompColorPassthrough);
            D.hdr_touched = 0;
            surf0 = D.buf[0].surf;
            /* F13: the colour controls reach the modeset; a refused commit drops them */
            D.color_bpc = 10; D.color_format = 3; D.vibrance = 50;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK);
            const struct NvKmsKapiHeadRequestedConfig *ch = &F.last_cfg.headRequestedConfig[0];
            CHECK(ch->modeSetConfig.colorBpc == 10 && ch->modeSetConfig.colorFormat == 2);
            const struct NvKmsCscMatrix *m = &ch->layerRequestedConfig[0].config.csc;
            CHECK(m->m[0][0] > 0x10000 && m->m[0][1] < 0 && m->m[0][0] + m->m[0][1] + m->m[0][2] == 0x10000);
            F.refuse_commit = 1;
            CHECK(nvgfb_light(&D, di, nat) != NVGFB_OK && !D.color_bpc && !D.color_format && !D.vibrance);
            F.refuse_commit = 0;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK);
            /* a refused first light: again with the firmware's other heads off; never when something is already lit */
            F.need_heads = 0xfu;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_ERR_VALIDATE && F.last_cfg.headsMask == 1u);
            D.head_on = 0;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK && D.mode == nat && D.head_on);
            CHECK(F.last_cfg.headRequestedConfig[0].modeSetConfig.bActive && !F.last_cfg.headRequestedConfig[2].modeSetConfig.bActive &&
                  F.last_cfg.headRequestedConfig[2].flags.activeChanged && F.last_cfg.headRequestedConfig[2].modeSetConfig.numDisplays == 0);
            F.need_heads = 0;
            /* then another timing of the same raster */
            for (NvU32 i = 0; i < D.disp[di].nmodes; i++) {
                const struct nvgfb_mode *o = &D.disp[di].modes[i], *w0 = &D.disp[di].modes[nat];
                if (i == nat || o->width != w0->width || o->height != w0->height) continue;
                F.need_hz = o->kmode.timings.refreshRate;
                D.head_on = 0;
                CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK && D.disp[di].modes[D.mode].kmode.timings.refreshRate == F.need_hz);
                printf("first light: fell back to mode %u\n", D.mode);
                break;
            }
            F.need_hz = 999999u; D.head_on = 0;   /* nothing accepted: the error comes back, nothing is lit */
            CHECK(nvgfb_light(&D, di, nat) != NVGFB_OK && !D.head_on);
            F.need_hz = 0;
            CHECK(nvgfb_light(&D, di, nat) == NVGFB_OK);
        }
    }

    /* flips: second buffer, busy while pending, completion by FLIP_OCCURRED on (head 0, primary) only */
    {
        s = nvgfb_buffer_alloc(&D, &D.buf[1], 2560, 1440, NvKmsSurfaceMemoryFormatX8R8G8B8, NV_TRUE);
        CHECK(s == NVGFB_OK && F.surf_live == 2 && F.mem_live == 2);
        s = nvgfb_flip_to(&D, 1, NV_FALSE);
        CHECK(s == NVGFB_OK && nvgfb_flip_pending(&D) && D.flip.submitted == 1);
        const struct NvKmsKapiHeadRequestedConfig *h = &F.last_cfg.headRequestedConfig[0];
        CHECK(!h->flags.modeChanged && h->layerRequestedConfig[0].flags.surfaceChanged);
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_ERR_FLIP_BUSY);
        CHECK(nvgfb_flip_occurred(&D, 1, 0, 0) == 0);          /* other head */
        CHECK(nvgfb_flip_occurred(&D, 0, 1, 0) == 0);          /* other layer */
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 0) == 1 && D.flip.front == 1 && !nvgfb_flip_pending(&D));
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 0) == 0);          /* spurious: counted, nothing completed */
        F.refuse_commit = 1;
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_ERR_COMMIT && !nvgfb_flip_pending(&D));
        CHECK(D.last == NVGFB_ERR_COMMIT && D.last_step != NULL);
        F.refuse_commit = 0;
        CHECK(nvgfb_flip_to(&D, 0, NV_TRUE) == NVGFB_OK);
        CHECK(F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0].config.minPresentInterval == 0);
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 0) == 1 && D.flip.front == 0);
    }

    /* F3: external surfaces with display semaphores */
    {
        static int dones, last_status = 99; static NvU64 last_ns;
        struct done_ctx { int *n; int *st; NvU64 *ns; } dc = { &dones, &last_status, &last_ns };
        void (*done)(void *, NvU32, NvU64, int) = 0;
        struct NvKmsKapiAllocateMemoryParams mp; memset(&mp, 0, sizeof mp); mp.size = 10240ull * 1440;
        struct NvKmsKapiMemory *acc = f_amem(NULL, &mp);           /* "NVGAccelerator's" allocation */
        struct NvKmsKapiSemaphoreSurface *ss = (struct NvKmsKapiSemaphoreSurface *)&sem_cb_token;
        int surfs0 = F.surf_live;
        (void)dc; (void)done;
        S.init_ok[0] = 0; S.init_ok[1] = 1; S.init_ok[2] = 1;
        S.reg_result = NVKMS_KAPI_REG_WAITER_SUCCESS;
        D.next_sem = 0;
        /* wrong size, wrong layout, misaligned pitch are refused before anything is touched */
        CHECK(nvgfb_flip_ext(&D, acc, 1920, 1080, 7680, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             NULL, 0, 0, NULL, NULL, NV_FALSE) == NVGFB_ERR_SIZE);
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutBlockLinear,
                             NULL, 0, 0, NULL, NULL, NV_FALSE) == NVGFB_ERR_FORMAT);
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10250, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             NULL, 0, 0, NULL, NULL, NV_FALSE) == NVGFB_ERR_SIZE);
        CHECK(F.surf_live == surfs0);
        /* producer not done yet: the plane waits on display semaphore 1 (0 is busy) */
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 42, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        CHECK(F.surf_live == surfs0 + 1 && nvgfb_flip_pending(&D) && D.flip.queued == NVGFB_EXT_BUF);
        CHECK(nvgfb_head_power(&D, NV_FALSE) == NVGFB_ERR_FLIP_BUSY && D.head_on);
        const struct NvKmsKapiLayerConfig *l = &F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0].config;
        CHECK(l->syncParams.semaphoreSpecified && l->syncParams.u.semaphore.index == 1 && S.inited[1] == 1);
        CHECK(S.cb_index == 7 && S.cb_wait == 42 && S.cb_new == 0 && S.signalled[1] == 0);
        S.cb(S.cb_data);                                            /* producer reaches 42 */
        CHECK(S.signalled[1] == 1);
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 123456789ull) == 1);
        CHECK(dones == 1 && last_status == 0 && last_ns == 123456789ull && D.flip.front == NVGFB_EXT_BUF);
        CHECK(nvgfb_forget_memory(&D, acc) == NVGFB_ERR_SURFACE_BUSY);  /* it is on screen */
        /* same memory again: the cached surface is reused; producer already done -> signalled before commit */
        S.reg_result = NVKMS_KAPI_REG_WAITER_ALREADY_SIGNALLED;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 43, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        CHECK(F.surf_live == surfs0 + 1 && S.signalled[2] == 1);
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 5) == 1 && dones == 2);
        struct NvKmsKapiSurface *ext0 = D.ext_front;
        CHECK(ext0 && nvgfb_head_power(&D, NV_FALSE) == NVGFB_OK && !D.head_on);
        CHECK(D.flip.front == NVGFB_EXT_BUF && D.ext_front == ext0);
        F.refuse_commit = 1;
        CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_ERR_COMMIT && !D.head_on);
        CHECK(D.flip.front == NVGFB_EXT_BUF && D.ext_front == ext0);
        CHECK(nvgfb_forget_memory(&D, acc) == NVGFB_ERR_SURFACE_BUSY);
        F.refuse_commit = 0;
        CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_OK && D.head_on);
        CHECK(D.flip.front == 0 && D.ext_front == NULL);
        /* refused commit: waits undone, done() not called, error returned */
        S.reg_result = NVKMS_KAPI_REG_WAITER_SUCCESS; F.refuse_commit = 1;
        int unreg0 = S.unregistered;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 44, ext_done, &dc, NV_FALSE) == NVGFB_ERR_COMMIT);
        F.refuse_commit = 0;
        CHECK(S.unregistered == unreg0 + 1 && !nvgfb_flip_pending(&D) && dones == 2);
        int cancelled = S.cancelled[0] + S.cancelled[1] + S.cancelled[2];
        CHECK(cancelled == 1);
        /* display unplugged with an external flip pending: abandoned, producer told */
        S.init_ok[1] = 1;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 46, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        nvgfb_flip_abandon(&D);
        CHECK(!nvgfb_flip_pending(&D) && dones == 3 && last_status == -1);
        /* pool exhausted */
        S.init_ok[1] = 0; S.init_ok[2] = 0;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 45, ext_done, &dc, NV_FALSE) == NVGFB_ERR_SEMAPHORE);
        /* NVGAccelerator stops presenting (nvgfb_flip(head, NULL)): back to buffer 0, done() when it latches */
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             NULL, 0, 0, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        CHECK(nvgfb_flip_home(&D, ext_done, &dc, NV_FALSE) == NVGFB_ERR_FLIP_BUSY);   /* one flip in flight */
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 7) == 1 && dones == 4 && D.flip.front == NVGFB_EXT_BUF && D.ext_front);
        CHECK(nvgfb_flip_home(&D, ext_done, &dc, NV_FALSE) == NVGFB_OK && nvgfb_flip_pending(&D) && dones == 4);
        CHECK(F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0].config.surface == D.buf[0].surf);
        {   /* K1 boot 17: KmsFlip skips a head with no display / not active and still answers success */
            const struct NvKmsKapiHeadRequestedConfig *fh = &F.last_cfg.headRequestedConfig[0];
            CHECK(fh->modeSetConfig.bActive && fh->modeSetConfig.numDisplays == 1 && fh->modeSetConfig.displays[0] == D.disp[D.active_disp].handle);
            CHECK(fh->modeSetConfig.mode.timings.hVisible == D.disp[D.active_disp].modes[D.mode].kmode.timings.hVisible);
            CHECK(!fh->flags.activeChanged && !fh->flags.displaysChanged && !fh->flags.modeChanged
                  && !fh->flags.colorFormatChanged && !fh->flags.colorBpcChanged);
            CHECK(fh->modeSetConfig.olutFpNormScale == NVKMS_OLUT_FP_NORM_SCALE_DEFAULT);
        }
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 99) == 1 && dones == 5 && last_status == 0 && last_ns == 99);
        CHECK(D.flip.front == 0 && D.ext_front == NULL && D.home.done == NULL);
        CHECK(nvgfb_flip_home(&D, ext_done, &dc, NV_FALSE) == NVGFB_OK);   /* already home: no commit, done at a vblank */
        nvgfb_flip_abandon(&D);                                             /* display gone before it latched */
        CHECK(!nvgfb_flip_pending(&D) && dones == 6 && last_status == -1 && D.home.done == NULL);
        F.refuse_commit = 1;   /* already home: nothing is committed (K1 boot 16), so a refusal cannot happen */
        int c1 = F.commits;
        CHECK(nvgfb_flip_home(&D, NULL, NULL, NV_FALSE) == NVGFB_OK && D.flip.nocommit && F.commits == c1);
        CHECK(nvgfb_flip_vblank(&D, 0) == 1 && !nvgfb_flip_pending(&D) && dones == 6);
        F.refuse_commit = 0;
        /* K1 boot 15: a flip with no done. Notifier witness, stale events, cancel, hard abandon after a cancel */
        D.notif = f_notif; D.notif_ctx = NULL;
        S.init_ok[1] = 1; S.init_ok[2] = 1; S.init_ok[3] = 1; S.reg_result = NVKMS_KAPI_REG_WAITER_SUCCESS;
        int arms0 = nf_arms, unreg1 = S.unregistered;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 50, ext_done, &dc, NV_FALSE) == NVGFB_OK && nf_arms == arms0 + 1);
        NvU32 si = D.ext.sem_index;
        int sig0 = S.signalled[si];
        CHECK(D.flip.waited_vblanks == 0 && nvgfb_flip_pending(&D));
        /* an event before the first poll is held to that poll */
        CHECK(nvgfb_flip_event(&D, 11) == 0 && D.flip.stale_events == 1 && D.flip.ev_seen && nvgfb_flip_pending(&D) && dones == 6);
        CHECK(nvgfb_flip_cancel(&D) == NVGFB_OK && D.flip.cancelled && S.unregistered == unreg1 + 1 &&
              S.signalled[si] == sig0 + 1 && D.ext.sem_released);
        nvgfb_sem_deferred(&D, si);                                        /* the producer's callback lost the race */
        CHECK(S.signalled[si] == sig0 + 1 && D.flip.sem_stale == 1);
        nf_fin = 1;                                                         /* the display latched it */
        CHECK(nvgfb_flip_vblank(&D, 12) == 1 && dones == 7 && last_status == NVGFB_DONE_CANCELLED && last_ns == 4242);
        CHECK(D.flip.by_notifier == 1 && D.ext_front && !D.flip.cancelled && !nvgfb_flip_pending(&D));
        CHECK(nvgfb_flip_event(&D, 13) == 0 && D.flip.events == 2);        /* its late event completes nothing */
        /* producer callback on time: released once, then latched by the event with the notifier finished */
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 51, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        si = D.ext.sem_index; sig0 = S.signalled[si];
        nvgfb_sem_deferred(&D, si);
        nvgfb_sem_deferred(&D, si);
        CHECK(S.signalled[si] == sig0 + 1 && D.flip.sem_signals == 1 && D.flip.sem_stale == 2);
        nf_fin = 1;
        CHECK(nvgfb_flip_event(&D, 14) == 1 && dones == 8 && last_status == 0 && D.flip.by_event == 1);
        /* K1 boot 18: the notifier never reads finished; the event alone witnesses the flip */
        nf_fin = 0;
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 54, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        CHECK(nvgfb_flip_vblank(&D, 15) == 0 && nvgfb_flip_pending(&D));
        CHECK(nvgfb_flip_event(&D, 16) == 1 && dones == 9 && last_status == 0 && last_ns == 16 && D.flip.event_only == 1);
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 53, ext_done, &dc, NV_FALSE) == NVGFB_OK);
        CHECK(nvgfb_flip_event(&D, 17) == 0 && nvgfb_flip_pending(&D) && dones == 9);   /* before the first poll */
        CHECK(nvgfb_flip_vblank(&D, 18) == 1 && dones == 10 && last_status == 0 && D.flip.event_only == 2 && !D.flip.ev_seen);
        /* nothing ever witnesses it: cancel, then dropped after NVGFB_CANCEL_VBLANKS; the memory stays busy */
        CHECK(nvgfb_flip_ext(&D, acc, 2560, 1440, 10240, NvKmsSurfaceMemoryFormatX8R8G8B8, NvKmsSurfaceMemoryLayoutPitch,
                             ss, 7, 52, ext_done, &dc, NV_FALSE) == NVGFB_OK && nf_fin == 0);
        for (NvU32 v = 0; v < 2 * NVGFB_CANCEL_VBLANKS; v++) CHECK(nvgfb_flip_vblank(&D, v) == 0);   /* no cancel: waits */
        CHECK(nvgfb_flip_cancel(&D) == NVGFB_OK);
        int dropped = 0;
        for (NvU32 v = 0; v < NVGFB_CANCEL_VBLANKS && !dropped; v++) dropped = nvgfb_flip_vblank(&D, v);
        CHECK(dropped && dones == 11 && last_status == -1 && D.flip.hard_abandons == 1 && !nvgfb_flip_pending(&D));
        CHECK(D.ext_front && nvgfb_forget_memory(&D, acc) == NVGFB_ERR_SURFACE_BUSY);
        CHECK(nvgfb_flip_cancel(&D) == NVGFB_OK && D.flip.cancels == 2);   /* nothing pending: no-op */
        /* K1 boot 16: home while buffer 0 is already on screen sends nothing to NVKMS; done at the next vblank */
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_OK);
        nf_fin = 1;
        CHECK(nvgfb_flip_vblank(&D, 20) == 1 && D.flip.front == 0 && D.ext_front == NULL);
        int commits0 = F.commits;
        CHECK(nvgfb_flip_home(&D, ext_done, &dc, NV_FALSE) == NVGFB_OK && nvgfb_flip_pending(&D) && dones == 11);
        CHECK(F.commits == commits0 && D.flip.nocommits >= 2);              /* nothing committed */
        nf_fin = 0;                                                         /* no notifier, no event will come */
        CHECK(nvgfb_flip_event(&D, 21) == 0 && nvgfb_flip_pending(&D));
        CHECK(nvgfb_flip_vblank(&D, 22) == 1 && dones == 12 && last_status == 0 && last_ns == 22 && !D.flip.nocommit);
        CHECK(!nvgfb_flip_pending(&D) && D.flip.front == 0);
        D.notif = NULL;
        /* back to our own buffer; then the accelerator's memory can be forgotten */
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_OK && nvgfb_flip_occurred(&D, 0, 0, 0) == 1 && D.ext_front == NULL);
        CHECK(nvgfb_forget_memory(&D, acc) == NVGFB_OK && F.surf_live == surfs0);
        f_fmem(NULL, acc);
    }

    /* DPMS off / on */
    CHECK(nvgfb_head_power(&D, NV_FALSE) == NVGFB_OK && !D.head_on);
    CHECK(!F.last_cfg.headRequestedConfig[0].modeSetConfig.bActive && F.last_cfg.headRequestedConfig[0].modeSetConfig.numDisplays == 1);
    CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_OK && D.head_on);

    /* system sleep: dark before the RM's standby, nothing committed while asleep, lit again on buffer 0 at wake */
    {
        int commits0 = F.commits;
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_OK && nvgfb_flip_pending(&D));   /* a flip in flight */
        CHECK(nvgfb_sleep(&D) == NVGFB_OK && D.asleep && D.wake_lit && !D.head_on && !nvgfb_flip_pending(&D));
        CHECK(!F.last_cfg.headRequestedConfig[0].modeSetConfig.bActive);
        commits0 = F.commits;
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_ERR_ASLEEP && F.commits == commits0);
        CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_ERR_ASLEEP && !D.head_on);
        CHECK(nvgfb_sleep(&D) == NVGFB_OK && F.commits == commits0);                    /* twice: nothing */
        CHECK(nvgfb_wake(&D) == NVGFB_OK && !D.asleep && D.head_on && D.flip.front == 0 && D.ext_front == NULL);
        CHECK(F.last_cfg.headRequestedConfig[0].modeSetConfig.bActive && F.commits == commits0 + 1);
        CHECK(nvgfb_wake(&D) == NVGFB_OK && F.commits == commits0 + 1);                 /* twice: nothing */
        /* a head that was dark (display sleep) stays dark after the wake */
        CHECK(nvgfb_head_power(&D, NV_FALSE) == NVGFB_OK && !D.head_on);
        CHECK(nvgfb_sleep(&D) == NVGFB_OK && !D.wake_lit);
        commits0 = F.commits;
        CHECK(nvgfb_wake(&D) == NVGFB_OK && !D.head_on && F.commits == commits0);
        CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_OK && D.head_on);
        /* the wake commit refused: reported, the device usable again */
        CHECK(nvgfb_sleep(&D) == NVGFB_OK);
        F.refuse_commit = 1;
        CHECK(nvgfb_wake(&D) == NVGFB_ERR_COMMIT && !D.asleep && !D.head_on);
        F.refuse_commit = 0;
        CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_OK && D.head_on);
        CHECK(nvgfb_sleep(NULL) == NVGFB_ERR_ARGS && nvgfb_wake(NULL) == NVGFB_ERR_ARGS);
    }

    /* rotation, DSR and HDR10: decorations every commit carries */
    {
        const struct NvKmsKapiHeadRequestedConfig *hc = &F.last_cfg.headRequestedConfig[0];
        const struct NvKmsKapiLayerConfig *pl = &hc->layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX].config;
        const NvU32 di = D.active_disp, mi = D.mode;
        const struct nvgfb_mode *m = &D.disp[di].modes[mi];
        NvU32 sw, sh, pct[3] = { 150, 200, 90 }, n0 = D.disp[di].nmodes;

        CHECK(D.caps.primary_rr == 0x7);
        CHECK(nvgfb_set_rotation(&D, NVKMS_ROTATION_270) == NVGFB_ERR_UNSUPPORTED && D.rot == 0);
        CHECK(nvgfb_set_rotation(&D, 7) == NVGFB_ERR_ARGS);
        CHECK(nvgfb_set_rotation(&D, NVKMS_ROTATION_90) == NVGFB_ERR_UNSUPPORTED && D.rot == 0);   /* window hw: no quarter turns */
        CHECK(nvgfb_set_rotation(&D, NVKMS_ROTATION_180) == NVGFB_OK && D.rot == NVKMS_ROTATION_180);
        nvgfb_src_dims(&D, m, &sw, &sh);
        CHECK(sw == m->width && sh == m->height);
        CHECK(nvgfb_light(&D, di, mi) == NVGFB_OK);
        CHECK(pl->rrParams.rotation == NVKMS_ROTATION_180 && pl->srcWidth == m->width && pl->srcHeight == m->height);
        CHECK(pl->dstWidth == m->kmode.timings.hVisible && pl->dstHeight == m->kmode.timings.vVisible);
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_OK && pl->rrParams.rotation == NVKMS_ROTATION_180);   /* flips carry it too */
        CHECK(nvgfb_flip_occurred(&D, 0, 0, 1) == 1);
        CHECK(nvgfb_set_rotation(&D, NVKMS_ROTATION_0) == NVGFB_OK && nvgfb_light(&D, di, mi) == NVGFB_OK);
        CHECK(pl->rrParams.rotation == NVKMS_ROTATION_0 && pl->srcWidth == m->width);

        /* HDR10: the infoframe and BT.2100 on the next modeset, SDR again after */
        struct NvKmsHDRStaticMetadata md;
        memset(&md, 0, sizeof md);
        md.maxDisplayMasteringLuminance = 1000; md.maxCLL = 1000; md.maxFALL = 400;
        CHECK(nvgfb_set_hdr(&D, &md) == NVGFB_OK && D.hdr_on);
        D.mode = NVGFB_NO_INDEX;   /* force a full modeset */
        CHECK(nvgfb_light(&D, di, mi) == NVGFB_OK);
        CHECK(hc->modeSetConfig.hdrInfoFrame.enabled && hc->modeSetConfig.hdrInfoFrame.eotf == NVKMS_INFOFRAME_EOTF_ST2084);
        CHECK(hc->modeSetConfig.hdrInfoFrame.staticMetadata.maxCLL == 1000 &&
              hc->modeSetConfig.colorimetry == NVKMS_OUTPUT_COLORIMETRY_BT2100 && hc->flags.hdrInfoFrameChanged);
        CHECK(nvgfb_set_hdr(&D, NULL) == NVGFB_OK && !D.hdr_on && nvgfb_light(&D, di, mi) == NVGFB_OK);
        CHECK(!hc->modeSetConfig.hdrInfoFrame.enabled && hc->modeSetConfig.colorimetry == NVKMS_OUTPUT_COLORIMETRY_DEFAULT);

        /* DSR: 1.5x and 2x of the native timing, rendered larger and scaled down by the head */
        CHECK(nvgfb_add_dsr(&D.disp[di], pct, 3, 32768, 32768) == 2 && D.disp[di].nmodes == n0 + 2);
        CHECK(nvgfb_add_dsr(&D.disp[di], pct, 3, 32768, 32768) == 0);       /* no duplicates */
        {
            const NvU32 nat = D.disp[di].native, big = n0 + 1;
            const struct nvgfb_mode *b2 = &D.disp[di].modes[big];
            CHECK(b2->scaled && !b2->native && b2->width == (D.disp[di].modes[nat].width * 2 & ~7u));
            CHECK(memcmp(&b2->kmode, &D.disp[di].modes[nat].kmode, sizeof b2->kmode) == 0);
            CHECK(nvgfb_light(&D, di, big) == NVGFB_OK && D.buf[0].width >= b2->width);
            CHECK(pl->srcWidth == b2->width && pl->dstWidth == b2->kmode.timings.hVisible && pl->srcWidth > pl->dstWidth);
            CHECK(nvgfb_light(&D, di, mi) == NVGFB_OK);
        }
        /* with factors set, every enumeration adds them: a re-enumeration finds the same list */
        D.dsr_pct[0] = 150; D.dsr_pct[1] = 200; D.dsr_n = 2;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == 0 && D.disp[di].nmodes == n0 + 2);
        D.dsr_n = 0;
        D.disp[di].nmodes = n0;
        memset(&D.disp[di].modes[n0], 0, 2 * sizeof D.disp[di].modes[0]);
        CHECK(nvgfb_add_dsr(NULL, pct, 3, 0, 0) == 0);
    }

    /* K1-32: a transient disconnect must not erase published modes, even
     * if the direct query reports offline. Failed queries cannot confirm. */
    NvU32 old_mode = D.mode, old_count = D.disp[0].nmodes;
    F.connected[0] = 0;
    CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK);
    CHECK(changed == NVGFB_CHANGED_PENDING && D.active_disp == 0 && D.mode == old_mode &&
          D.disp[0].nmodes == old_count && D.disp[0].connected);
    F.dynamic_fail = 1;
    CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_TRUE) == NVGFB_OK);
    CHECK(changed == NVGFB_CHANGED_PENDING && D.active_disp == 0 && D.disp[0].nmodes == old_count);
    F.dynamic_fail = 0; F.connected[0] = 1;
    CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == 0);
    CHECK(D.active_disp == 0 && D.mode == old_mode && D.disp[0].nmodes == old_count);
    /* Finite uncertainty policy: no invented offline, no repeated 2s deadline. */
    {
        struct nvgfb_hp hp = {0};
        CHECK(nvgfb_hp_can_flip(&hp));
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_FALSE) == NVGFB_HP_DEBOUNCE_MS);
        CHECK(!nvgfb_hp_can_flip(&hp) && hp.state == NVGFB_HP_DEBOUNCE);
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_FALSE) == NVGFB_HP_DEBOUNCE_MS && hp.retries == 0);
        for (NvU32 i = 0; i < NVGFB_HP_RETRIES; i++)
            CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_TRUE) == NVGFB_HP_RETRY_MS);
        CHECK(hp.state == NVGFB_HP_DEGRADED && !nvgfb_hp_can_flip(&hp));
        /* past the fast retries the probe goes on, slowly (22-dic: it stopped and a reconnect was never seen) */
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_TRUE) == NVGFB_HP_SLOW_MS);
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_TRUE) == NVGFB_HP_SLOW_MS);
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_STALE, NV_TRUE) == NVGFB_HP_SLOW_MS && nvgfb_hp_can_flip(&hp));
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_PENDING, NV_TRUE) == NVGFB_HP_SLOW_MS && !nvgfb_hp_can_flip(&hp));
        CHECK(nvgfb_hp_step(&hp, NVGFB_CHANGED_STALE, NV_TRUE) == NVGFB_HP_SLOW_MS && nvgfb_hp_can_flip(&hp));
        CHECK(nvgfb_hp_step(&hp, 0, NV_TRUE) == 0 && hp.state == NVGFB_HP_READY && !hp.retries);
    }
    /* Real active timing remains, another advertised mode is absent. */
    {
        int saved = F.nmodes;
        NvBool valid[8]; memcpy(valid, F.valid, sizeof valid);
        for (int i = 0; i < F.nmodes; i++)
            if (memcmp(&F.modes[i].timings, &D.disp[0].modes[old_mode].kmode.timings,
                       sizeof F.modes[i].timings)) F.valid[i] = NV_FALSE;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_TRUE) == NVGFB_OK);
        CHECK(changed == NVGFB_CHANGED_STALE && D.mode == old_mode && D.disp[0].nmodes == old_count);
        memcpy(F.valid, valid, sizeof valid); F.nmodes = saved;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_TRUE) == NVGFB_OK && changed == 0);
    }
    /* Sustained disconnect: caller has reached its confirmation deadline. */
    F.connected[0] = 0;
    CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_TRUE) == NVGFB_OK);
    CHECK((changed & NVGFB_CHANGED_ACTIVE) && (changed & NVGFB_CHANGED_CONNECTION) && D.active_disp == NVGFB_NO_INDEX);
    F.connected[0] = 1;
    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
    CHECK((changed & NVGFB_CHANGED_CONNECTION) && !(changed & NVGFB_CHANGED_ACTIVE));
    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK && changed == 0);

    /* no_kernel_map (target on NVGRM): the scanout gets no KAPI kernel mapping, only the aperture's */
    {
        int maps0 = F.maps_live;
        NvU32 di = 0, mi = D.disp[0].native;   /* the hotplug test above left no display active */
        nvgfb_buffer_free(&D, &D.buf[0]);
        CHECK(F.maps_live == maps0 - 1);
        D.no_kernel_map = NV_TRUE;
        CHECK(nvgfb_light(&D, di, mi) == NVGFB_OK && D.buf[0].surf && D.buf[0].kva == NULL && F.maps_live == maps0 - 1);
        nvgfb_buffer_free(&D, &D.buf[0]);
        D.no_kernel_map = NV_FALSE;
        CHECK(nvgfb_light(&D, di, mi) == NVGFB_OK && D.buf[0].kva != NULL && F.maps_live == maps0);
    }

    /* C-154: another monitor on the same port without a disconnect seen in between (another EDID identity, another
     * mode list): the new EDID and modes are taken and the head is to be lit again for it, not the old ones kept */
    {
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == 0 && D.active_disp == 0);
        const NvU8 old8 = D.disp[0].edid[8];
        int saved = F.nmodes;
        F.edid_alt = 1; F.edid_real = 1; F.nmodes = saved - 1;   /* the other monitor's EDID is a valid one */
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK);
        CHECK((changed & NVGFB_CHANGED_ACTIVE) && (changed & NVGFB_CHANGED_EDID));
        CHECK(D.disp[0].edid[8] == (NvU8)(old8 ^ 0x55) && D.active_disp == NVGFB_NO_INDEX);
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == 0);
        /* the same monitor whose EDID changes in place (same identity) keeps the guarded path */
        F.edid_alt = 0; F.edid_real = 0; F.nmodes = saved;
        CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
    }

    /* 22-dic: an HDMI plug read mid-insertion gives a malformed EDID and fallback modes; the next good read (same
     * monitor, other mode list) is taken and the head lit again, instead of STALE forever */
    {
        CHECK(nvgfb_edid_valid(NULL, 0) == NV_FALSE);
        int saved = F.nmodes;
        F.edid_real = 2; F.nmodes = saved - 1;
        CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
        NvU32 di = 0;   /* the port the plug went into */
        CHECK(!nvgfb_edid_valid(D.disp[0].edid, D.disp[0].edid_len));
        CHECK(nvgfb_light(&D, di, D.disp[0].native) == NVGFB_OK && D.active_disp == 0);
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == 0);   /* still bad: nothing */
        F.edid_real = 1; F.nmodes = saved;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK);
        CHECK((changed & NVGFB_CHANGED_ACTIVE) && (changed & NVGFB_CHANGED_EDID) && D.active_disp == NVGFB_NO_INDEX);
        CHECK(nvgfb_edid_valid(D.disp[0].edid, D.disp[0].edid_len));
        CHECK(nvgfb_light(&D, 0, D.disp[0].native) == NVGFB_OK && D.active_disp == 0);
        /* valid to valid on the same monitor keeps the guarded path (a mode list change alone is STALE, not a relight) */
        F.nmodes = saved - 1;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && !(changed & NVGFB_CHANGED_ACTIVE));
        /* a malformed read whose identity bytes differ does not replace the good display (it is not another monitor) */
        F.nmodes = saved; F.edid_real = 2; F.edid_alt = 1;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && changed == NVGFB_CHANGED_STALE &&
              D.active_disp == 0 && nvgfb_edid_valid(D.disp[0].edid, D.disp[0].edid_len));
        F.edid_alt = 0; F.edid_real = 1;
        CHECK(nvgfb_enumerate_guarded(&D, &changed, NV_FALSE) == NVGFB_OK && D.active_disp == 0);
        F.nmodes = saved; F.edid_real = 0;
        CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
    }

    /* teardown releases everything */
    nvgfb_close(&D);
    CHECK(F.mem_live == 0 && F.surf_live == 0 && F.maps_live == 0 && F.owner == 0 && F.dev_frees == 1);

    /* diagnostic pattern: border, bars, ramp; the pitch padding is left alone */
    {
        enum { W = 64, H = 30, P = W * 4 + 32 };
        static NvU32 px[H * (P / 4)];
        for (unsigned i = 0; i < sizeof px / 4; i++) px[i] = 0x12345678u;
        nvgfb_pattern(px, P, W, H);
        CHECK(px[0] == 0xffffffffu && px[(H - 1) * (P / 4) + W - 1] == 0xffffffffu);
        CHECK(px[W] == 0x12345678u);                                     /* padding untouched */
        CHECK(px[5 * (P / 4) + 5] == 0xffffffffu);                       /* bar 0 white */
        CHECK(px[5 * (P / 4) + 8] == 0xffffff00u);                       /* bar 1 yellow */
        CHECK(px[5 * (P / 4) + 50] == 0xff0000ffu);                      /* bar 6 blue */
        CHECK(px[25 * (P / 4) + 5] == nvgfb_pattern_pixel(5, 25, W, H) && (px[25 * (P / 4) + 5] & 0xff) < 0x20);
        nvgfb_pattern(px, W * 4 - 4, W, H);                              /* pitch too small: nothing written */
    }

    printf("nvgfb core: %d/%d checks passed\n", checks - fails, checks);
    printf("storage: sizeof nvgfb_dev=%zu display=%zu scratch=%zu bytes\n", sizeof D, sizeof Pending[0], sizeof Pending);
    printf("abi: sizeof RequestedModeSetConfig=%zu HeadModeSetConfig=%zu LayerConfig=%zu ResourcesInfo=%zu\n",
           sizeof(struct NvKmsKapiRequestedModeSetConfig), sizeof(struct NvKmsKapiHeadModeSetConfig),
           sizeof(struct NvKmsKapiLayerConfig), sizeof(struct NvKmsKapiDeviceResourcesInfo));
    return fails ? 1 : 0;
}
