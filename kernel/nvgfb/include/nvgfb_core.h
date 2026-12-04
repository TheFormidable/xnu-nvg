/*
 * NVGFramebuffer: portable core (no IOKit).
 * SPDX-License-Identifier: Apache-2.0
 *
 * NVGFramebuffer is to macOS what nvidia-drm is to Linux: a client of NVIDIA's NVKMS through the official
 * nvkms-kapi.h of 620.70.06, unmodified. NVKMS (ported by NVGDisplay) owns the display engine: DCB connectors,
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

#define NVGFB_KAPI_VERSION   "620.70.06"
#define NVGFB_MAX_DISPLAYS   (NVKMS_KAPI_MAX_CONNECTORS * 2)
#define NVGFB_MAX_MODES      64
#define NVGFB_MAX_MODE_SCAN  4096      /* getDisplayMode indices tried before giving up (NVKMS lists < 1000) */
#define NVGFB_NUM_BUFFERS    2
#define NVGFB_NO_INDEX       0xffffffffu

/* Result codes. Every failure keeps the step that failed so the log says where bring-up stopped. */
enum nvgfb_status {
    NVGFB_OK = 0,
    NVGFB_ERR_ARGS,
    NVGFB_ERR_VERSION,          /* KAPI table versionString is not 620.70.06 */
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
};

const char *nvgfb_status_name(enum nvgfb_status s);

/* One mode as IOFramebuffer will list it. kmode is the exact NVKMS timing: it is what goes back to NVKMS. */
struct nvgfb_mode {
    struct NvKmsKapiDisplayMode kmode;
    NvU32  width, height;
    NvU32  refresh_mhz;          /* NVKMS RRx1k: refresh rate in millihertz */
    NvU8   preferred;            /* EDID preferred (NVKMS getDisplayMode preferredMode) */
    NvU8   native;               /* the mode NVGFramebuffer starts with */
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
    NvU64 vtfb_base, vtfb_size;  /* firmware console framebuffer as NVKMS sees it (GOP) */
    NvU8  generic_page_kind;
    NvBool contiguous_mappings;
};

/* Flip bookkeeping for one head and its primary layer. Pure state, driven by the IOKit side. */
struct nvgfb_flip {
    NvU64 submitted;             /* flips NVKMS accepted */
    NvU64 completed;             /* FLIP_OCCURRED events seen for (head, primary) */
    NvU32 front;                 /* buffer index on screen after the last completed flip */
    NvU32 queued;                /* buffer index of the pending flip, NVGFB_NO_INDEX if none */
};

struct nvgfb_dev {
    const struct NvKmsKapiFunctionsTable *k;
    struct NvKmsKapiDevice *dev;
    NvU32  gpu_id;
    NvU8   owner;                /* grabOwnership succeeded */
    struct nvgfb_caps caps;
    NvU32  ndisplays;            /* handles from getDisplays */
    struct nvgfb_display disp[NVGFB_MAX_DISPLAYS];
    /* the one pipe this phase drives */
    NvU32  active_disp;          /* index into disp, NVGFB_NO_INDEX if none */
    NvU32  head;
    NvU32  mode;                 /* index into disp[active_disp].modes */
    NvU8   head_on;
    struct nvgfb_buffer buf[NVGFB_NUM_BUFFERS];
    struct nvgfb_flip flip;
    enum nvgfb_status last;
    const char *last_step;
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

/* First phase policy: one display. Internal panel first, then the lowest physical connector index; MST last. */
NvU32 nvgfb_pick_display(const struct nvgfb_dev *d);
NvU32 nvgfb_pick_head(NvU32 head_mask, NvU32 num_heads);

/* ---- modes (pure) ------------------------------------------------------------------------------------------ */

/* Adds a mode NVKMS reported valid; drops duplicates and interlaced/doublescan modes. Returns 1 if kept. */
int  nvgfb_mode_add(struct nvgfb_display *p, const struct NvKmsKapiDisplayMode *m, NvBool preferred);
/* Sorts (area, then refresh, descending) and marks the native mode: EDID preferred, else the largest. */
void nvgfb_modes_finish(struct nvgfb_display *p);
NvU32 nvgfb_refresh_mhz(const struct NvKmsKapiDisplayModeTimings *t);

/* ---- surfaces (pure helpers) ------------------------------------------------------------------------------- */

NvU32 nvgfb_bytes_per_pixel(enum NvKmsSurfaceMemoryFormat f);
NvU32 nvgfb_pitch(NvU32 width, NvU32 bpp, NvU32 align);
NvU64 nvgfb_surface_bytes(NvU32 pitch, NvU32 height);

enum nvgfb_status nvgfb_buffer_alloc(struct nvgfb_dev *d, struct nvgfb_buffer *b, NvU32 w, NvU32 h,
                                     enum NvKmsSurfaceMemoryFormat fmt, NvBool map_kernel);
void nvgfb_buffer_free(struct nvgfb_dev *d, struct nvgfb_buffer *b);

/* ---- mode set and flip ------------------------------------------------------------------------------------- */

/* Fills a request the way nvidia-drm does: identity CSC, opaque primary layer at 1:1, all flags explicit. */
void nvgfb_build_modeset(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                         const struct NvKmsKapiDisplayMode *mode, struct NvKmsKapiSurface *surf,
                         NvU32 src_w, NvU32 src_h, NvBool active);
/* Primary layer surface change only; vsync'd (minPresentInterval 1) unless tearing is asked for. */
void nvgfb_build_flip(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, struct NvKmsKapiSurface *surf,
                      NvU32 src_w, NvU32 src_h, NvBool tearing);
/* Head off (DPMS off keeps the display list: enabled, not active). */
void nvgfb_build_head_off(struct NvKmsKapiRequestedModeSetConfig *cfg, NvU32 head, NvKmsKapiDisplay display,
                          const struct NvKmsKapiDisplayMode *mode);

/* validate (commit = FALSE) then commit. */
enum nvgfb_status nvgfb_apply(struct nvgfb_dev *d, const struct NvKmsKapiRequestedModeSetConfig *cfg,
                              enum NvKmsFlipResult *flip_result);

/* Light up disp[di] on a head with modes[mi], scanning out buffer 0 (allocated to the mode's size). */
enum nvgfb_status nvgfb_light(struct nvgfb_dev *d, NvU32 di, NvU32 mi);
/* Flip the primary layer to buffer bi. NVGFB_ERR_FLIP_BUSY if a flip is pending. */
enum nvgfb_status nvgfb_flip_to(struct nvgfb_dev *d, NvU32 bi, NvBool tearing);
/* FLIP_OCCURRED for (head, layer). Returns 1 if it completed this core's pending flip. */
int  nvgfb_flip_occurred(struct nvgfb_dev *d, NvU32 head, NvU32 layer);
static inline int nvgfb_flip_pending(const struct nvgfb_dev *d) { return d->flip.queued != NVGFB_NO_INDEX; }
enum nvgfb_status nvgfb_head_power(struct nvgfb_dev *d, NvBool on);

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

/* ---- EDID for IODisplay (getDDCBlock) ---------------------------------------------------------------------- */

/* Block n (1-based, 128 bytes) of the EDID NVKMS read. Returns bytes copied (0 if the block does not exist). */
NvU32 nvgfb_edid_block(const struct nvgfb_display *p, NvU32 block, NvU8 *out, NvU32 out_len);

#ifdef __cplusplus
}
#endif
#endif
