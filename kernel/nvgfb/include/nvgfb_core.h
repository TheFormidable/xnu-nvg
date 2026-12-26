/*
 * NVGFramebuffer: portable core (no IOKit).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGFramebuffer is to macOS what nvidia-drm is to Linux: a client of NVIDIA's NVKMS through the official
 * nvkms-kapi.h from the selected, unmodified OGKM release. NVKMS (ported by NVGDisplay) owns the display engine: DCB connectors,
 * link training, EDID parsing, mode validation, HDMI/DP, vblank. This core only decides WHAT to ask for (which
 * display, head, mode, scanout surface, flip) and turns NVKMS answers into the shapes IOFramebuffer needs.
 *
 * Threading: nothing here is thread safe. The IOKit side calls every nvgfb_* function from its work loop
 * (command gate). The only entry points that may run elsewhere are the KAPI event and vblank callbacks, and those
 * live in the IOKit side: they count atomically and schedule the work loop, and never call into this core.
 */
#ifndef NVGFB_CORE_H
#define NVGFB_CORE_H

#ifdef __cplusplus
extern "C" {   /* NVIDIA's headers have no C++ guards; NVGDisplay defines these symbols in C */
#endif
#include "nvkms-kapi.h"

#ifndef NVGFB_KAPI_VERSION
#error "NVGFB_KAPI_VERSION must be set from the selected OGKM version.mk"
#endif
#define NVGFB_MAX_DISPLAYS   (NVKMS_KAPI_MAX_CONNECTORS * 2)
#define NVGFB_MAX_MODES      64
#define NVGFB_MAX_MODE_SCAN  4096      /* getDisplayMode indices tried before giving up (NVKMS lists < 1000) */
#define NVGFB_NUM_BUFFERS    2
#define NVGFB_NO_INDEX       0xffffffffu

/* Result codes. Every failure keeps the step that failed so the log says where bring-up stopped. */
enum nvgfb_status {
    NVGFB_OK = 0,
    NVGFB_ERR_ARGS,
    NVGFB_ERR_VERSION,          /* KAPI table versionString differs from the selected OGKM release */
    NVGFB_ERR_TABLE,            /* a KAPI entry this core needs is NULL */
    NVGFB_ERR_ALLOC_DEVICE,
    NVGFB_ERR_OWNERSHIP,
    NVGFB_ERR_RESOURCES,
    NVGFB_ERR_EVENTS,
    NVGFB_ERR_DISPLAYS,
    NVGFB_ERR_NO_DISPLAY,       /* nothing connected */
    NVGFB_ERR_NO_MODE,
    NVGFB_ERR_FORMAT,           /* primary layer cannot scan out the format */
    NVGFB_ERR_SIZE,             /* mode larger than the device or the surface */
    NVGFB_ERR_MEMORY,
    NVGFB_ERR_SURFACE,
    NVGFB_ERR_MAP,
    NVGFB_ERR_VALIDATE,         /* applyModeSetConfig(commit = FALSE) refused */
    NVGFB_ERR_COMMIT,           /* applyModeSetConfig(commit = TRUE) refused */
    NVGFB_ERR_FLIP_BUSY,        /* a flip is still pending on the head */
    NVGFB_ERR_SEMAPHORE,        /* no display semaphore free, or the producer's semaphore could not be watched */
    NVGFB_ERR_SURFACE_BUSY,     /* the memory is on screen or in the pending flip */
    NVGFB_ERR_UNSUPPORTED,      /* the display layer does not offer it (bridge build, older NVGDisplay) */
    NVGFB_ERR_ASLEEP,           /* the GPU is suspended for system sleep (nvgfb_sleep .. nvgfb_wake) */
};

const char *nvgfb_status_name(enum nvgfb_status s);

/* One mode as IOFramebuffer will list it. kmode is the exact NVKMS timing: it is what goes back to NVKMS. */
struct nvgfb_mode {
    struct NvKmsKapiDisplayMode kmode;
    NvU32  width, height;
    NvU32  refresh_mhz;          /* NVKMS RRx1k: refresh rate in millihertz */
    NvU8   preferred;            /* EDID preferred (NVKMS getDisplayMode preferredMode) */
    NvU8   native;               /* the mode NVGFramebuffer starts with */
    NvU8   scaled;               /* DSR: width x height is rendered and the head scales it to kmode (nvgfb_add_dsr) */
};

struct nvgfb_display {
    NvKmsKapiDisplay    handle;
    NvKmsKapiConnector  connector;
    NvKmsConnectorType  connector_type;
    NvKmsConnectorSignalFormat signal;
    NvU32  physical_index;
    NvU32  head_mask;
    NvU8   connected, internal, mst, vrr;
    NvU16  edid_len;
    NvU8   edid[NVKMS_KAPI_EDID_BUFFER_SIZE];
    NvU32  max_w, max_h;         /* NVKMS limit for this display's mode list (0 = none given) */
    NvU32  nmodes;
    NvU32  native;               /* index into modes, NVGFB_NO_INDEX if none */
    struct nvgfb_mode modes[NVGFB_MAX_MODES];
};

struct nvgfb_buffer {
    struct NvKmsKapiMemory  *mem;
    struct NvKmsKapiSurface *surf;
    void  *kva;                  /* kernel mapping (MAPPING_TYPE_KERNEL), for clearing; NULL if not mapped */
    NvU64  size;
    NvU32  width, height, pitch;
    enum NvKmsSurfaceMemoryFormat format;
};

struct nvgfb_caps {
    NvU32 num_heads, num_connectors;
    NvU32 pitch_align;
    NvU32 min_w, min_h, max_w, max_h;
    NvU32 max_cursor;
    NvU32 has_vidmem;
    NvU64 primary_formats;
    NvU32 primary_comp_modes;
    NvU16 primary_rr;            /* NvKmsRRParamsToCapBit mask the primary layer accepts (validRRTransforms) */
    NvU64 vtfb_base, vtfb_size;  /* firmware console framebuffer as NVKMS sees it (GOP) */
    NvU8  generic_page_kind;
    NvBool contiguous_mappings;
    NvU32 cursor_comp_modes;     /* validCursorCompositionModes */
    NvU64 cursor_formats;        /* supportedCursorSurfaceMemoryFormats */
};

#define NVGFB_EXT_BUF        0xfffffffeu  /* buffer index meaning "an external (NVGAccelerator) surface" */
#define NVGFB_SURF_CACHE     8

/* F3: called on the work loop when an external flip is on screen (status 0) or abandoned (status < 0). */
typedef void (*nvgfb_flip_done_fn)(void *ctx, NvU32 head, NvU64 vblank_ns, int status);
/* Moves signalDisplaySemaphore out of the semaphore-surface callback's context (the IOKit side schedules it on
 * the work loop, which then calls nvgfb_sem_signal). NULL signals in place (host tests). */
typedef void (*nvgfb_defer_fn)(void *defer_ctx, NvU32 sem_index);

struct nvgfb_scache {                     /* KAPI surfaces made for external memory, reused across flips */
    struct NvKmsKapiMemory  *mem;
    struct NvKmsKapiSurface *surf;
    NvU32  w, h, pitch;
    enum NvKmsSurfaceMemoryFormat fmt;
    NvU64  tick;
};

struct nvgfb_ext {                        /* the external flip in flight (one per head) */
    NvU8   sem_used;
    NvU8   sem_released;                  /* signalDisplaySemaphore done for sem_index */
    NvU32  sem_index;                     /* NVKMS display semaphore the plane waits on */
    struct NvKmsKapiSemaphoreSurface *ss; /* producer's semaphore surface (0x00da) */
    NvU64  ss_index, wait_value;
    struct NvKmsKapiSemaphoreSurfaceCallback *cbh;
    struct NvKmsKapiSurface *surf;
    nvgfb_flip_done_fn done;
    void  *ctx;
};

/* Flip bookkeeping for one head and its primary layer. Pure state, driven by the IOKit side. */
struct nvgfb_flip {
    NvU64 submitted;             /* flips NVKMS accepted */
    NvU64 completed;             /* flips seen latched (event or notifier) for (head, primary) */
    NvU32 front;                 /* buffer index on screen after the last completed flip */
    NvU32 queued;                /* buffer index of the pending flip, NVGFB_NO_INDEX if none */
    /* K1 boot 15: an accepted flip never reported done. Completion has two witnesses: NVKMS's FLIP_OCCURRED event
     * (the window channel's awaken interrupt through the RM) and the flip's completion notifier, which the display
     * writes itself and NVGDisplay reads (nvgfb_notif_fn), polled on every vblank while a flip is pending. */
    NvU64 events;                /* FLIP_OCCURRED events delivered */
    NvU64 by_event, by_notifier; /* completions credited to each witness */
    NvU64 stale_events;          /* events while the pending flip's notifier did not read finished */
    NvU64 event_only;            /* K1 boot 18: completions witnessed by the event alone, the notifier never reading
                                    finished (the CPU view of KAPI's sysmem notifier surface stays at "not begun") */
    NvU64 sem_signals, sem_stale;/* producer callbacks that released the display semaphore / that came too late */
    NvU64 cancels, hard_abandons;
    NvU32 waited_vblanks;        /* vblanks seen with the current flip pending */
    NvU8  ev_seen;               /* an event came before the first vblank poll of this flip: complete at that poll */
    NvU8  cancelled;             /* nvgfb_flip_cancel ran on the pending flip: done() reports NVGFB_DONE_CANCELLED */
    NvU8  nocommit;              /* K1 boot 16: the pending "flip" asked for what is already on screen. NVKMS sends
                                    no update then (no notifier write, no event), so none was committed: it completes
                                    at the next vblank */
    NvU64 nocommits;
    NvU32 last_flip_result;      /* reply.flipResult of the last flip commit (enum NvKmsFlipResult) */
};

/* done() status of a flip that latched after nvgfb_flip_cancel released its waits. */
#define NVGFB_DONE_CANCELLED  (-2)
/* After a cancel, vblanks to wait for a witness before the flip is dropped in software (its surface kept busy). */
#define NVGFB_CANCEL_VBLANKS  120u

/* NVGDisplay's reading of KAPI's per-layer completion notifiers. This port uses these notifiers rather than relying
 * on getFlipPendingStatus, which is not part of the current completion path.
 * op NVGFB_NOTIF_ARM: reset the slot the next commit on (head, layer) will use, before that commit.
 * op NVGFB_NOTIF_QUERY: 1 when the slot of the last commit says finished (*ts: its timestamp, 0 if none), 0 when
 * not yet, -1 when it cannot be read. */
enum { NVGFB_NOTIF_ARM = 0, NVGFB_NOTIF_QUERY = 1 };
typedef int (*nvgfb_notif_fn)(void *ctx, struct NvKmsKapiDevice *dev, NvU32 head, NvU32 layer, int op, NvU64 *ts);

struct nvgfb_gc;
struct nvgfb_dev {
    struct nvgfb_gc *gc;                  /* gamma and cursor (nvgfb_gc.h), NULL until attached */
    const struct NvKmsKapiFunctionsTable *k;
    struct NvKmsKapiDevice *dev;
    NvU32  gpu_id;
    NvU8   owner;                /* grabOwnership succeeded */
    struct nvgfb_caps caps;
    NvU32  ndisplays;            /* handles from getDisplays */
    struct nvgfb_display disp[NVGFB_MAX_DISPLAYS];
    /* Scratch enumeration: never erase the published modes on a transient HPD. */
    struct nvgfb_display *pending_disp; /* caller-owned NVGFB_MAX_DISPLAYS entries; set after open */
    /* F13 output colour controls (all 0 = NVKMS decides); set after open. bpc 6/8/10/12, format: 1 RGB, 2 YCbCr 4:2:2,
     * 3 YCbCr 4:4:4, vibrance -100..100 */
    NvU8   color_bpc, color_format;
    int    vibrance;
    /* F7 HiDPI: the desktop WindowServer draws when it is larger than the mode's raster (the head scales it down, needs
     * kernel/display/patches/615-viewport-scaling.patch). 0: the raster itself. Set before nvgfb_light. */
    NvU32  desk_w, desk_h;
    /* the one pipe this phase drives */
    NvU32  active_disp;          /* index into disp, NVGFB_NO_INDEX if none */
    NvU32  head;
    NvU32  mode;                 /* index into disp[active_disp].modes */
    NvU8   head_on;
    struct nvgfb_buffer buf[NVGFB_NUM_BUFFERS];
    struct nvgfb_flip flip;
    /* F3 */
    struct nvgfb_scache scache[NVGFB_SURF_CACHE];
    NvU64  stick;
    struct nvgfb_ext ext;                 /* pending external flip (flip.queued == NVGFB_EXT_BUF) */
    struct {                              /* NVGAccelerator's return to buffer 0 (nvgfb_flip_home) in flight */
        nvgfb_flip_done_fn done;
        void  *ctx;
    } home;
    NvBool no_kernel_map;                 /* scanout not mapped through KAPI KERNEL: on NVGRM a KERNEL mapping is a
                                             second BAR1 mapping beside the aperture's, and BAR1 may be only 64 MiB
                                             (RTX 5050 under K1, 2026-12-04); the caller clears through the aperture */
    struct NvKmsKapiSurface *ext_front;   /* external surface on screen (flip.front == NVGFB_EXT_BUF) */
    NvU32  num_disp_sems, next_sem;
    nvgfb_defer_fn defer;
    void  *defer_ctx;
    nvgfb_notif_fn notif;                 /* NULL: FLIP_OCCURRED events are the only witness */
    void  *notif_ctx;
    enum nvgfb_status last;
    const char *last_step;
    /* system sleep (nvgfb_sleep / nvgfb_wake) */
    NvU8   asleep;               /* no commit reaches NVKMS while set */
    NvU8   wake_lit;             /* the head was lit when the sleep began: light it again at wake */
    /* presentation transforms (nvgfb_set_rotation, nvgfb_set_hdr), applied to every commit by nvgfb_apply */
    NvU8   rot;                  /* enum NvKmsRotation of the primary layer */
    NvU8   hdr_touched;          /* nvgfb_set_hdr was called once: only then does a modeset carry our infoframe/colorimetry */
    NvU8   hdr_on;               /* HDR10: ST 2084 infoframe and BT.2100 colorimetry on every modeset */
    struct NvKmsHDRStaticMetadata hdr_md;
    NvU32  dsr_pct[4], dsr_n;    /* DSR factors every enumeration adds over each display's native mode (0: none) */
    /* KAPI request/answer buffers (tens of KB): never on a kernel stack. One set per device; the work loop
     * serialises every user of them. */
    union {
        struct NvKmsKapiDeviceResourcesInfo ri;
        struct NvKmsKapiDynamicDisplayParams dd;
    } scratch;
    struct NvKmsKapiRequestedModeSetConfig cfg;
    struct NvKmsKapiModeSetReplyConfig reply;
};

/* ---- KAPI table -------------------------------------------------------------------------------------------- */

/* Checks versionString and every entry this core calls. Does not touch the device. */
enum nvgfb_status nvgfb_check_table(const struct NvKmsKapiFunctionsTable *k);

/* ---- device ------------------------------------------------------------------------------------------------ */

enum nvgfb_status nvgfb_open(struct nvgfb_dev *d, const struct NvKmsKapiFunctionsTable *k, NvU32 gpu_id,
                             void *priv, void (*event_cb)(const struct NvKmsKapiEvent *));
void nvgfb_close(struct nvgfb_dev *d);

/* getDisplays + static/dynamic info + mode list for every display. Keeps the active pipe if its display is
 * still connected. Returns a bitmask of what changed since the previous call (NVGFB_CHANGED_*). */
#define NVGFB_CHANGED_CONNECTION 1u
#define NVGFB_CHANGED_EDID       2u
#define NVGFB_CHANGED_ACTIVE     4u   /* the display being driven went away */
enum nvgfb_status nvgfb_enumerate(struct nvgfb_dev *d, NvU32 *changed);
/* A hotplug caller may commit a confirmed offline answer only after its
 * debounce deadline. PENDING means the existing published list is untouched.
 * Failed queries, or a connected handle absent from the list, never prove
 * disconnection. The caller schedules another probe without holding the gate. */
#define NVGFB_CHANGED_PENDING 8u
#define NVGFB_CHANGED_STALE 16u /* current timing verified, other published mode IDs retained */

/* Bounded retry policy, independent of IOKit and clocks. An unknown link
 * never becomes offline by timeout alone. STALE permits only the verified
 * existing scanout, not arbitrary modesets. */
enum nvgfb_hp_state { NVGFB_HP_READY, NVGFB_HP_DEBOUNCE, NVGFB_HP_DEGRADED, NVGFB_HP_STALE };
#define NVGFB_HP_RETRIES 3u
#define NVGFB_HP_DEBOUNCE_MS 2000u
#define NVGFB_HP_RETRY_MS 5000u
#define NVGFB_HP_SLOW_MS 30000u   /* after the fast retries: keep probing, slowly, until the link is settled */
struct nvgfb_hp { enum nvgfb_hp_state state; NvU32 retries; };
NvU32 nvgfb_hp_step(struct nvgfb_hp *hp, NvU32 changed, NvBool expired); /* delay ms; 0 = event only */
NvBool nvgfb_hp_can_flip(const struct nvgfb_hp *hp);
/* EDID 1.x as a sink sends it: the 8-byte header, base block byte 126 matching the extension count, every 128-byte
 * block summing to 0. An HDMI plug read mid-insertion gives NVKMS a malformed one; NVKMS then validates only its
 * fallback modes (640x480, 800x600, 1024x768). */
NvBool nvgfb_edid_valid(const NvU8 *e, NvU32 n);
enum nvgfb_status nvgfb_enumerate_guarded(struct nvgfb_dev *d, NvU32 *changed, NvBool confirm_offline);

/* First phase policy: one display. Internal panel first, then the lowest physical connector index; MST last. */
NvU32 nvgfb_pick_display(const struct nvgfb_dev *d);
NvU32 nvgfb_pick_head(NvU32 head_mask, NvU32 num_heads);

/* ---- modes (pure) ------------------------------------------------------------------------------------------ */

/* Adds a mode NVKMS reported valid; drops duplicates and interlaced/doublescan modes. Returns 1 if kept. */
int  nvgfb_mode_add(struct nvgfb_display *p, const struct NvKmsKapiDisplayMode *m, NvBool preferred);
/* Sorts (area, then refresh, descending) and marks the native mode: EDID preferred, else the largest. */
void nvgfb_modes_finish(struct nvgfb_display *p);
/* The mode a display is lit with at boot and on a reconnect: the native one, or with hz (boot-arg nvgfbhz) 1 the
 * fastest refresh NVKMS validated at the native raster, N the fastest at most N Hz there. */
NvU32 nvgfb_start_mode(const struct nvgfb_display *p, NvU32 hz);
NvU32 nvgfb_refresh_mhz(const struct NvKmsKapiDisplayModeTimings *t);
/* C-047: the largest pixel clock (Hz) and refresh (whole Hz, rounded up) among the modes of every connected display,
 * for the timing range macOS checks its modes against (kIOFBTimingRange). 0 and 0 with no mode. */
void nvgfb_timing_limits(const struct nvgfb_dev *d, NvU64 *max_clk_hz, NvU32 *max_hz);

/* ---- surfaces (pure helpers) ------------------------------------------------------------------------------- */

NvU32 nvgfb_bytes_per_pixel(enum NvKmsSurfaceMemoryFormat f);
NvU32 nvgfb_pitch(NvU32 width, NvU32 bpp, NvU32 align);
NvU64 nvgfb_surface_bytes(NvU32 pitch, NvU32 height);
NvBool nvgfb_scanout_span(NvU32 pitch, NvU32 w, NvU32 h, NvU64 size, NvU64 mapped);

enum nvgfb_status nvgfb_buffer_alloc(struct nvgfb_dev *d, struct nvgfb_buffer *b, NvU32 w, NvU32 h,
                                     enum NvKmsSurfaceMemoryFormat fmt, NvBool map_kernel);
void nvgfb_buffer_free(struct nvgfb_dev *d, struct nvgfb_buffer *b);

/* ---- mode set and flip ------------------------------------------------------------------------------------- */

/* Fills a request the way nvidia-drm does: identity CSC, opaque primary layer at 1:1, all flags explicit. */
void nvgfb_build_modeset(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                         const struct NvKmsKapiDisplayMode *mode, struct NvKmsKapiSurface *surf,
                         NvU32 src_w, NvU32 src_h, NvBool active);
/* Primary layer surface change only; vsync'd (minPresentInterval 1) unless tearing is asked for. The head's current
 * state (display, mode, active) goes along without any head "changed" flag: KAPI's KmsFlip skips a head whose
 * modeSetConfig has no display or is not active, and still answers success (K1 boots 15-17: every flip accepted,
 * none ever programmed), as nvidia-drm always passes the CRTC's whole state. */
void nvgfb_build_flip(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                      const struct NvKmsKapiDisplayMode *mode, struct NvKmsKapiSurface *surf,
                      NvU32 src_w, NvU32 src_h, NvBool tearing);
/* Head off (DPMS off keeps the display list: enabled, not active). */
void nvgfb_build_head_off(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                          const struct NvKmsKapiDisplayMode *mode);

/* validate (commit = FALSE) then commit. */
enum nvgfb_status nvgfb_apply(struct nvgfb_dev *d, const struct NvKmsKapiRequestedModeSetConfig *cfg,
                              enum NvKmsFlipResult *flip_result);

/* Light up disp[di] on a head with modes[mi], scanning out buffer 0 (allocated to the mode's size). */
enum nvgfb_status nvgfb_light(struct nvgfb_dev *d, NvU32 di, NvU32 mi);
/* The scanout buffer's size for a display: the largest width and height among its modes. Every mode scans out of
 * the same buffer (top-left rectangle, same pitch), so WindowServer's BAR1 range does not move on a mode change. */
void nvgfb_scanout_dims(const struct nvgfb_display *p, NvU32 *w, NvU32 *h);
/* the same with the rotation applied (90/270 swap the sides): the shared buffer's real size */
struct nvgfb_dev;
void nvgfb_scanout_dims_rot(const struct nvgfb_dev *d, const struct nvgfb_display *p, NvU32 *w, NvU32 *h);
/* 1 when nvgfb_light(d, di, mi) would free and reallocate the scanout buffer (new display size, or none yet) */
int nvgfb_light_reallocates(const struct nvgfb_dev *d, NvU32 di, NvU32 mi);
/* Flip the primary layer to buffer bi. NVGFB_ERR_FLIP_BUSY if a flip is pending. */
enum nvgfb_status nvgfb_flip_to(struct nvgfb_dev *d, NvU32 bi, NvBool tearing);
/* FLIP_OCCURRED for (head, layer). Returns 1 if it completed this core's pending flip (and, for an external
 * flip, has called its done callback with vblank_ns). */
int  nvgfb_flip_occurred(struct nvgfb_dev *d, NvU32 head, NvU32 layer, NvU64 vblank_ns);
/* A FLIP_OCCURRED event for the driven head's primary layer. With a notifier it is checked first: an event whose
 * flip is not the pending one (its notifier not finished) is counted stale and completes nothing. */
int  nvgfb_flip_event(struct nvgfb_dev *d, NvU64 vblank_ns);
/* Every vblank while a flip is pending: completes it when its notifier says finished. After a cancel, drops it
 * in software once NVGFB_CANCEL_VBLANKS pass with no witness (done(-1); an external surface stays on ext_front, so
 * nvgfb_forget_memory keeps answering busy until a later flip latches). 1 when something completed or dropped. */
int  nvgfb_flip_vblank(struct nvgfb_dev *d, NvU64 vblank_ns);
/* Stop waiting for the pending flip's producer: unregister its callback and release the display semaphore, so the
 * display latches the surface at the next vblank (it may show unfinished pixels; it never shows freed memory).
 * done() then reports NVGFB_DONE_CANCELLED. NVGFB_OK also when nothing is pending. */
enum nvgfb_status nvgfb_flip_cancel(struct nvgfb_dev *d);
/* The work-loop half of a producer callback: releases the display semaphore only if it still belongs to the
 * pending external flip (a callback that lost the race with cancel or completion is counted in sem_stale). */
void nvgfb_sem_deferred(struct nvgfb_dev *d, NvU32 sem_index);
static inline int nvgfb_flip_pending(const struct nvgfb_dev *d) { return d->flip.queued != NVGFB_NO_INDEX; }
enum nvgfb_status nvgfb_head_power(struct nvgfb_dev *d, NvBool on);
/* Rotation of the primary layer (enum NvKmsRotation). Refused (NVGFB_ERR_UNSUPPORTED) when the layer's
 * validRRTransforms lacks it. 90 and 270 swap the scanout's sides (nvgfb_src_dims); the caller re-lights the mode. */
enum nvgfb_status nvgfb_set_rotation(struct nvgfb_dev *d, NvU32 rot);
/* HDR10 output: md != NULL turns the ST 2084 infoframe (with md) and BT.2100 colorimetry on, NULL back to SDR.
 * Taken by the next modeset (the caller re-lights the mode). */
enum nvgfb_status nvgfb_set_hdr(struct nvgfb_dev *d, const struct NvKmsHDRStaticMetadata *md);
/* The scanout size of mode m as the compositor draws it: its width x height, sides swapped at 90/270. */
void nvgfb_desk_dims(const struct nvgfb_dev *d, const struct nvgfb_mode *m, NvU32 *w, NvU32 *h);
void nvgfb_src_dims(const struct nvgfb_dev *d, const struct nvgfb_mode *m, NvU32 *w, NvU32 *h);
/* DSR: adds rendered-larger modes over the native timing (factors in percent, e.g. 150 and 200), each scaled down
 * by the head to the panel. Only sizes within max_w x max_h (0: no limit). Returns how many were added. NVKMS
 * still validates each one when it is lit. */
NvU32 nvgfb_add_dsr(struct nvgfb_display *p, const NvU32 *pct, NvU32 n, NvU32 max_w, NvU32 max_h);

/* System sleep, before the RM's standby: the flip in flight is given up (its producer told), the head goes dark,
 * whether it was lit is kept, and every later commit is refused (NVGFB_ERR_ASLEEP) until nvgfb_wake. */
enum nvgfb_status nvgfb_sleep(struct nvgfb_dev *d);
/* After the RM's resume and NVKMS's: the mode is committed again on buffer 0 with its gamma and cursor (an external
 * surface on screen before the sleep is not trusted; the compositor flips its next one). */
enum nvgfb_status nvgfb_wake(struct nvgfb_dev *d);

/* ---- IOKit detailed timing (the fields of IODetailedTimingInformationV2 this driver fills) ------------------ */

struct nvgfb_dt {
    NvU64 pixel_clock_hz;
    NvU32 h_active, h_blank, h_sync_offset, h_sync_width;
    NvU32 v_active, v_blank, v_sync_offset, v_sync_width;
    NvU8  h_sync_positive, v_sync_positive;
};
void nvgfb_dt_from_kapi(const struct NvKmsKapiDisplayModeTimings *t, struct nvgfb_dt *o);
/* Inverse, for timings macOS proposes (setDetailedTimings). Returns 0 if they cannot be a KAPI timing. NVKMS
 * still validates the result (validateDisplayMode) before it is ever used. */
int  nvgfb_dt_to_kapi(const struct nvgfb_dt *i, struct NvKmsKapiDisplayModeTimings *t);

/* ---- F3: external surfaces (NVGAccelerator) ---------------------------------------------------------------- */

/* Flips the primary layer to memory NVGAccelerator allocated on this device. Pitch-linear only (NVGA D-A6).
 * With ss != NULL the display engine waits in hardware on an NVKMS display semaphore, released when the
 * producer's semaphore surface reaches wait_value at ss_index (the nvidia-drm scheme, without CPU waits).
 * One flip in flight per head. */
enum nvgfb_status nvgfb_flip_ext(struct nvgfb_dev *d, struct NvKmsKapiMemory *mem, NvU32 w, NvU32 h, NvU32 pitch,
                                 enum NvKmsSurfaceMemoryFormat fmt, enum NvKmsSurfaceMemoryLayout layout,
                                 struct NvKmsKapiSemaphoreSurface *ss, NvU64 ss_index, NvU64 wait_value,
                                 nvgfb_flip_done_fn done, void *ctx, NvBool tearing);
/* NVGAccelerator stops presenting: flip the primary layer back to buffer 0 (the framebuffer WindowServer draws
 * into) in the current mode. done(ctx, head, vblank_ns, 0) when it latches, done(..., -1) if abandoned; not called
 * when an error is returned; never from inside this call. When buffer 0 is already on screen nothing is committed
 * (NVKMS would send no update, so neither notifier nor event would ever come: K1 boot 16) and done follows at the
 * next vblank. */
enum nvgfb_status nvgfb_flip_home(struct nvgfb_dev *d, nvgfb_flip_done_fn done, void *ctx, NvBool tearing);
/* The work-loop half of the producer callback: releases the display semaphore. */
void nvgfb_sem_signal(struct nvgfb_dev *d, NvU32 sem_index);
/* The driven display went away: a pending flip will never latch. Abandons it (external: done(status -1)). */
void nvgfb_flip_abandon(struct nvgfb_dev *d);
/* NVGAccelerator frees memory: drop its cached surfaces. NVGFB_ERR_SURFACE_BUSY if it is on screen or pending. */
enum nvgfb_status nvgfb_forget_memory(struct nvgfb_dev *d, struct NvKmsKapiMemory *mem);

/* ---- EDID for IODisplay (getDDCBlock) ---------------------------------------------------------------------- */

/* Block n (1-based, 128 bytes) of the EDID NVKMS read. Returns bytes copied (0 if the block does not exist). */
/* Diagnostic test pattern (boot-arg nvgfbpattern=1) in X8R8G8B8: a white 4-pixel border, eight colour bars over the top
 * two thirds (white, yellow, cyan, green, magenta, red, blue, black) and a left-to-right grey ramp below. Visible proof
 * that this scanout is on screen, with no SSH; WindowServer's first frame replaces it. */
void nvgfb_pattern(void *dst, NvU32 pitch, NvU32 w, NvU32 h);
NvU32 nvgfb_pattern_pixel(NvU32 x, NvU32 y, NvU32 w, NvU32 h);

NvU32 nvgfb_edid_block(const struct nvgfb_display *p, NvU32 block, NvU8 *out, NvU32 out_len);

#ifdef __cplusplus
}
#endif
#endif
