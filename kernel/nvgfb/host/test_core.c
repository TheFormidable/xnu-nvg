/*
 * Host unit tests for the NVGFramebuffer core.
 * SPDX-License-Identifier: Apache-2.0
 *
 * What this proves: that the core calls the official 620.70.06 KAPI the way nvkms-kapi.h documents it (order of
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
    struct NvKmsKapiDisplayMode modes[8]; NvBool pref[8]; NvBool valid[8]; int nmodes;
    int applies, commits, last_commit_flag;
    struct NvKmsKapiRequestedModeSetConfig last_cfg;
    int refuse_commit;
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
    ri->vtFbBaseAddress = 0xe0000000ull; ri->vtFbSize = 8u << 20;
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
    (void)d; int i = idx_of(p->handle); if (i < 0) return NV_FALSE;
    p->connected = (NvU32)F.connected[i];
    if (p->connected) {
        p->edid.bufferSize = 256;
        for (int b = 0; b < 256; b++) p->edid.buffer[b] = (NvU8)(b ^ i);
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
    if (commit) { F.commits++; if (F.refuse_commit) { r->flipResult = NV_KMS_FLIP_RESULT_IN_PROGRESS; return NV_FALSE; } }
    r->flipResult = NV_KMS_FLIP_RESULT_SUCCESS;
    return NV_TRUE;
}

static struct NvKmsKapiFunctionsTable T = {
    .versionString = "620.70.06",
    .allocateDevice = f_alloc, .freeDevice = f_free, .grabOwnership = f_grab, .releaseOwnership = f_release,
    .declareEventInterest = f_interest, .getDeviceResourcesInfo = f_res, .getDisplays = f_displays,
    .getConnectorInfo = f_conn, .getStaticDisplayInfo = f_static, .getDynamicDisplayInfo = f_dynamic,
    .getDisplayMode = f_mode, .allocateMemory = f_amem, .freeMemory = f_fmem, .mapMemory = f_map,
    .unmapMemory = f_unmap, .createSurface = f_csurf, .destroySurface = f_dsurf, .applyModeSetConfig = f_apply,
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
static int events_seen;
static void on_event(const struct NvKmsKapiEvent *e) { (void)e; events_seen++; }

int main(void)
{
    enum nvgfb_status s;
    NvU32 changed = 0;

    /* table checks */
    {
        struct NvKmsKapiFunctionsTable bad = T;
        bad.versionString = "620.70.10";
        CHECK(nvgfb_check_table(&bad) == NVGFB_ERR_VERSION);
        bad = T; bad.applyModeSetConfig = NULL;
        CHECK(nvgfb_check_table(&bad) == NVGFB_ERR_TABLE);
        CHECK(nvgfb_check_table(&T) == NVGFB_OK);
        CHECK(T.getFlipPendingStatus == NULL);   /* 620.70.06 does not put it in the table: the core never needs it */
    }

    /* open */
    s = nvgfb_open(&D, &T, 0x100, &D, on_event);
    CHECK(s == NVGFB_OK);
    CHECK(F.owner == 1 && F.dev_allocs == 1);
    CHECK(F.events_mask == ((1 << NVKMS_EVENT_TYPE_DPY_CHANGED) | (1 << NVKMS_EVENT_TYPE_DYNAMIC_DPY_CONNECTED) |
                            (1 << NVKMS_EVENT_TYPE_FLIP_OCCURRED)));
    CHECK(D.caps.num_heads == 4 && D.caps.pitch_align == 256 && D.caps.vtfb_size == (8u << 20));
    CHECK(F.cb == on_event && F.priv == &D);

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
    CHECK(D.disp[0].modes[1].refresh_mhz > 59000 && D.disp[0].modes[1].refresh_mhz < 61000);
    CHECK(D.disp[0].modes[0].refresh_mhz > 164000 && D.disp[0].modes[0].refresh_mhz < 166000);
    CHECK(D.disp[0].connector_type == NVKMS_CONNECTOR_TYPE_DP && D.disp[0].physical_index == 1);
    CHECK(D.disp[0].edid_len == 256);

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
    CHECK(nvgfb_surface_bytes(10240, 1440) % 65536 == 0 && nvgfb_surface_bytes(10240, 1440) >= 10240ull * 1440);
    CHECK(nvgfb_bytes_per_pixel(NvKmsSurfaceMemoryFormatR16G16B16A16) == 8);

    /* light display 0x100 at its native mode */
    {
        NvU32 di = 0, mi = D.disp[0].native;
        int applies0 = F.applies;
        s = nvgfb_light(&D, di, mi);
        CHECK(s == NVGFB_OK);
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
        const struct NvKmsKapiLayerRequestedConfig *pl = &h->layerRequestedConfig[0];
        CHECK(pl->config.surface == (struct NvKmsKapiSurface *)F.last_surf && pl->flags.surfaceChanged);
        CHECK(pl->config.srcWidth == 2560 && pl->config.dstWidth == 2560 && pl->config.srcHeight == 1440);
        CHECK(pl->config.compParams.compMode == NVKMS_COMPOSITION_BLENDING_MODE_OPAQUE);
        CHECK(pl->config.csc.m[0][0] == 0x10000 && pl->config.csc.m[1][1] == 0x10000 && pl->config.csc.m[2][2] == 0x10000);
        CHECK(pl->config.minPresentInterval == 1 && !pl->config.tearing);
        for (int l = 1; l < NVKMS_KAPI_LAYER_MAX; l++)
            CHECK(h->layerRequestedConfig[l].config.surface == NULL && h->layerRequestedConfig[l].flags.surfaceChanged);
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
        CHECK(nvgfb_flip_occurred(&D, 1, 0) == 0);          /* other head */
        CHECK(nvgfb_flip_occurred(&D, 0, 1) == 0);          /* other layer */
        CHECK(nvgfb_flip_occurred(&D, 0, 0) == 1 && D.flip.front == 1 && !nvgfb_flip_pending(&D));
        CHECK(nvgfb_flip_occurred(&D, 0, 0) == 0);          /* spurious: counted, nothing completed */
        F.refuse_commit = 1;
        CHECK(nvgfb_flip_to(&D, 0, NV_FALSE) == NVGFB_ERR_COMMIT && !nvgfb_flip_pending(&D));
        CHECK(D.last == NVGFB_ERR_COMMIT && D.last_step != NULL);
        F.refuse_commit = 0;
        CHECK(nvgfb_flip_to(&D, 0, NV_TRUE) == NVGFB_OK);
        CHECK(F.last_cfg.headRequestedConfig[0].layerRequestedConfig[0].config.minPresentInterval == 0);
        CHECK(nvgfb_flip_occurred(&D, 0, 0) == 1 && D.flip.front == 0);
    }

    /* DPMS off / on */
    CHECK(nvgfb_head_power(&D, NV_FALSE) == NVGFB_OK && !D.head_on);
    CHECK(!F.last_cfg.headRequestedConfig[0].modeSetConfig.bActive && F.last_cfg.headRequestedConfig[0].modeSetConfig.numDisplays == 1);
    CHECK(nvgfb_head_power(&D, NV_TRUE) == NVGFB_OK && D.head_on);

    /* hotplug: the driven display goes away; a re-plug with the same EDID is a connection change only */
    F.connected[0] = 0;
    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
    CHECK((changed & NVGFB_CHANGED_ACTIVE) && (changed & NVGFB_CHANGED_CONNECTION) && D.active_disp == NVGFB_NO_INDEX);
    F.connected[0] = 1;
    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK);
    CHECK((changed & NVGFB_CHANGED_CONNECTION) && !(changed & NVGFB_CHANGED_ACTIVE));
    CHECK(nvgfb_enumerate(&D, &changed) == NVGFB_OK && changed == 0);

    /* teardown releases everything */
    nvgfb_close(&D);
    CHECK(F.mem_live == 0 && F.surf_live == 0 && F.maps_live == 0 && F.owner == 0 && F.dev_frees == 1);

    printf("nvgfb core: %d/%d checks passed\n", checks - fails, checks);
    printf("abi: sizeof RequestedModeSetConfig=%zu HeadModeSetConfig=%zu LayerConfig=%zu ResourcesInfo=%zu\n",
           sizeof(struct NvKmsKapiRequestedModeSetConfig), sizeof(struct NvKmsKapiHeadModeSetConfig),
           sizeof(struct NvKmsKapiLayerConfig), sizeof(struct NvKmsKapiDeviceResourcesInfo));
    return fails ? 1 : 0;
}
