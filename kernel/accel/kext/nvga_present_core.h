/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator A5 (2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md): the display side of the nvga core's backend, in plain C so that the
 * host test runs it (host/test_nvga_present.c). No Apple or NVIDIA header: NVKMS KAPI objects are opaque pointers,
 * and the NVKMS surface formats are their numeric values (nvga_present.cpp checks them against nvkms-format.h).
 *
 * It wraps the RM backend (rm/nvga_rm.c) without changing it:
 *  - vram_alloc_plane: a plane that can be scanned out (exactly the active mode, a scan-out format, pitch-aligned) gets
 *    NVKMS scan-out memory (KAPI allocateMemory SCANOUT on NVGFramebuffer's device), duplicated into NVGA's own RM
 *    client (nvga_rm_adopt), so that grants, exports and copies work on it as on any other plane. Any other plane, or
 *    a failure on the way, takes the RM's own vram_alloc (it can then not be scanned out without a copy).
 *  - vram_free: NVGA's duplicate is freed first, then nvgfb_forget, then KAPI freeMemory. While nvgfb_forget says the
 *    memory is on screen or pending, the free waits on a list and is retried (pres_reap) from the work loop.
 *  - flip / flip_wait: nvgfb_flip of the plane's NVKMS memory; flip_wait with the writer's semaphore surface, imported
 *    into NVKMS (KAPI importSemaphoreSurface) ahead of time on a kernel thread and kept while NVGA's reference lives.
 *  - sem_ref / sem_ref_fd / sem_unref: the RM's own, plus the index of each reference (nvgfb_flip needs it) and the
 *    release of its NVKMS import before the RM reference goes.
 * The caller (nvga_present.cpp) serialises every call with the family's lock, as for the core.
 */
#ifndef NVGA_PRESENT_CORE_H
#define NVGA_PRESENT_CORE_H
#include <stdint.h>
#include "nvga_core.h"

#ifdef __cplusplus
extern "C" {
#endif

/* enum NvKmsSurfaceMemoryFormat (nvkms-format.h, 620.70.06) values NVGA scans out */
#define NVGA_NVKMS_A8R8G8B8          4u
#define NVGA_NVKMS_X8R8G8B8          5u
#define NVGA_NVKMS_A2B10G10R10       6u
#define NVGA_NVKMS_X2B10G10R10       7u
#define NVGA_NVKMS_A8B8G8R8          8u
#define NVGA_NVKMS_X8B8G8R8          9u
#define NVGA_NVKMS_RF16GF16BF16AF16 10u
#define NVGA_NVKMS_RF16GF16BF16XF16 35u

/* IOSurface pixel formats (FourCC, big-endian character order as IOSurface reports them) */
#define NVGA_FOURCC_BGRA 0x42475241u   /* 'BGRA': 8-bit, bytes B G R A (Metal BGRA8Unorm)                       */
#define NVGA_FOURCC_RGBA 0x52474241u   /* 'RGBA': 8-bit, bytes R G B A (Metal RGBA8Unorm)                       */
#define NVGA_FOURCC_RGHA 0x52476841u   /* 'RGhA': half float R G B A (Metal RGBA16Float)                        */
#define NVGA_FOURCC_L10R 0x6c313072u   /* 'l10r': ARGB2101010 LE, red in the high bits: no NVKMS format (A5 §3) */

/* scan-out allocations alive at once: every plane of the mode's size is one (WindowServer's flip chain, its full-screen
 * layers and every app's drawables). 32 filled on K1 13-dic (63 made, 31 freed) and a full-screen game's drawables then
 * got ordinary video memory, so WindowServer's direct flip of them was refused 240 times in 44 s (Angry Birds: black,
 * seen only during Cmd+Tab, when WindowServer composites). The memory is the same either way: only the kind changes. */
#define NVGA_PRES_SCANS 128u
#define NVGA_PRES_SEMS  64u   /* writer semaphore references NVGA knows the index of                           */

/* What a scan-out surface must match: the driven head and its mode (nvgfb head_info). */
struct nvga_pres_head {
    uint32_t head, width, height, pitch_align;
    uint64_t formats;   /* bit n: enum NvKmsSurfaceMemoryFormat n is accepted on the primary layer */
};

/* What the display side calls; the kext fills it with NVGFramebuffer's table, the NVKMS KAPI and nvga_rm, the host
 * test with a double. Every int is 0 on success; NVGFramebuffer's statuses are passed through as they are. */
struct nvga_pres_ops {
    void *ctx;
    int      (*head_info)(void *ctx, struct nvga_pres_head *out);
    /* KAPI allocateMemory(SCANOUT, pitch, video memory, no compression) of bytes; NULL on failure */
    void    *(*kalloc)(void *ctx, uint64_t bytes);
    void     (*kfree)(void *ctx, void *kmem);                       /* KAPI freeMemory                         */
    int      (*memory_rm)(void *ctx, void *kmem, uint32_t *h_client, uint32_t *h_memory);   /* nvgfb memory_rm */
    uint32_t (*adopt)(void *ctx, uint32_t h_client, uint32_t h_memory, uint64_t bytes, uint32_t *handle);
    int      (*forget)(void *ctx, void *kmem);                      /* nvgfb_forget: 0, or busy (nonzero)      */
    /* nvgfb_flip; ss NULL: no wait. Done arrives through nvga_pres_done from NVGFramebuffer's work loop. */
    int      (*flip)(void *ctx, uint32_t head, void *kmem, uint32_t w, uint32_t h, uint32_t pitch, uint32_t format,
                     void *ss, uint64_t index, uint64_t value);
    void     (*sem_free)(void *ctx, void *ss);                      /* KAPI freeSemaphoreSurface               */
    void     (*kick)(void *ctx);   /* ask for nvga_pres_work soon (imports to do, frees to retry); never waits */
};

enum nvga_pres_scan_state { NVGA_PRES_FREE = 0, NVGA_PRES_LIVE = 1, NVGA_PRES_FORGETTING = 2 };
struct nvga_pres_scan {
    uint32_t state;
    uint32_t rm_memory;   /* LIVE: the handle the core knows (NVGA's duplicate)                             */
    void *kmem;           /* NVKMS's memory: NULL after the device went away (nothing left to free)          */
    uint64_t bytes;
};

enum nvga_pres_sem_state { NVGA_PRES_SEM_FREE = 0, NVGA_PRES_SEM_KNOWN = 1, NVGA_PRES_SEM_WANTED = 2,
                           NVGA_PRES_SEM_IMPORTING = 3, NVGA_PRES_SEM_READY = 4, NVGA_PRES_SEM_FAILED = 5 };
struct nvga_pres_sem {
    uint32_t state;
    uint32_t sem_ref;     /* the RM backend's reference                                                       */
    uint32_t index;       /* semaphore index inside its surface                                               */
    void *ss;             /* READY: the NVKMS import                                                          */
    uint32_t refs;        /* the RM gave this reference that many times (it may hand one timeline's back)       */
};

struct nvga_pres_stats {
    uint64_t scan_allocs, scan_alloc_failed, plain_allocs, frees, forget_busy, forget_retried;
    uint64_t scan_table_full;   /* a plane of the mode's size got ordinary memory: no free scan-out slot */
    uint64_t flips, flip_waits, flip_refused, flip_not_scanout, flip_wrong_size, flip_wait_not_ready;
    uint64_t sem_imports, sem_import_failed, done_ok, done_abandoned, invalidated;
    uint32_t last_flip_status, last_head;
};

struct nvga_pres {
    struct nvga_pres_ops ops;
    struct nvga_backend rm;           /* the RM backend as nvga_rm_backend filled it (its own functions)    */
    int enabled;                      /* a device to scan out on (NVGFramebuffer's table, device open)      */
    struct nvga_pres_scan scans[NVGA_PRES_SCANS];
    struct nvga_pres_sem sems[NVGA_PRES_SEMS];
    struct nvga_pres_stats stats;
};

/* IOSurface FourCC -> NVKMS format accepted by the head (formats mask), and its bytes per pixel. 0 or
 * NVGA_ST_UNSUPPORTED. Opaque formats are preferred where NVKMS offers them (the primary layer is not blended). */
uint32_t nvga_pres_format(uint32_t fourcc, uint64_t formats, uint32_t *nvkms_format, uint32_t *bpp);
/* P8: RGB10A2 (Metal RGB10A2Unorm: one little-endian 32-bit word, red in bits 0-9, then green, blue, alpha in 30-31) is
 * NVKMS's A2B10G10R10/X2B10G10R10. Which IOSurface FourCC CoreAnimation gives it on this system is not known yet
 * (NVGMetal's probe prints it): until it is, root names it (setProperties {"nvga-present": {"rgb10a2-fourcc": n}}).
 * 0 forgets it. NVGA_ST_INVALID for a FourCC this table already maps or knows to be another layout ('l10r'). */
uint32_t nvga_pres_set_rgb10a2(uint32_t fourcc);
uint32_t nvga_pres_rgb10a2(void);
/* P8: the FourCCs the head can scan out now (formats mask), in the order nvga_pres_format tries them; at most n. */
uint32_t nvga_pres_fourccs(uint64_t formats, uint32_t *out, uint32_t n);

/* P8: the display side's arming ({"nvga-present": true|false}, root; present_stop disarms). It stays as set until
 * the next change: no process's exit disarms it (`nvga_ctl present on` for WindowServer's next login). */
struct nvga_pres_arming {
    uint32_t armed;
    int32_t pid;          /* the last change's process; -1: the kernel (present_stop)                          */
    char by[32];          /* its name                                                                            */
    uint64_t arms, disarms;
};
/* 1 when it changed (pid and name then recorded); 0 when it already was so (the record kept). */
int nvga_pres_set_armed(struct nvga_pres_arming *s, int on, int32_t pid, const char *by);
/* 1 when the plane can be scanned out on that head as it is: pitch layout, exactly the mode, mapped format, pitch a
 * multiple of the head's alignment and at least width * bpp, the allocation covering pitch * height. */
int      nvga_pres_scanout_plane(const struct nvga_plane_desc *d, const struct nvga_pres_head *hd, uint32_t *nvkms_format);

/* be: the backend nvga_rm_backend filled. Copies it into p->rm and rewrites be to go through p (be->ctx = p):
 * vram_alloc_plane, vram_free, flip, flip_wait, sem_ref, sem_ref_fd, sem_unref. The rest stays the RM's. */
void     nvga_pres_attach(struct nvga_pres *p, const struct nvga_pres_ops *ops, struct nvga_backend *be);

/* The work-loop half (under the family's lock): retries frees nvgfb_forget refused. Returns how many still wait. */
uint32_t nvga_pres_reap(struct nvga_pres *p);
/* Semaphore imports: take the references that need an NVKMS import (state WANTED -> IMPORTING), up to n of them,
 * with their index; the caller imports them without the family's lock and reports each with nvga_pres_imported. */
/* Before the RM goes away (present_finish): every imported semaphore surface is freed and its entry emptied. */
void     nvga_pres_release_all(struct nvga_pres *p);
uint32_t nvga_pres_imports_to_do(struct nvga_pres *p, uint32_t *sem_refs, uint32_t *indexes, uint32_t n);
/* ss NULL: the import failed (flip_wait then keeps falling back to waiting for ready). If the reference went away
 * meanwhile, the import is freed here. */
void     nvga_pres_imported(struct nvga_pres *p, uint32_t sem_ref, void *ss);

/* NVGFramebuffer's done for head, queued to the work loop: 1 when the flip latched (call nvga_present_vblank), 0 when
 * it was abandoned (call nvga_present_flip_failed). Only counts. */
int      nvga_pres_done(struct nvga_pres *p, uint32_t head, int status);

/* NVGFramebuffer's invalidate: the device and every NVKMS object made on it are about to go. Every scan-out memory
 * forgets its NVKMS side (NVGA's duplicate keeps the video memory alive for the planes that use it, which can no
 * longer be flipped), and every semaphore import is dropped. After it, enabled is 0. */
void     nvga_pres_invalidate(struct nvga_pres *p);

/* Is rm_memory scan-out memory this layer can flip? */
int      nvga_pres_is_scanout(const struct nvga_pres *p, uint32_t rm_memory);
/* P8: 1 when every head whose next frame waits (NVGA_TX_WAITING) waits only for holds the backend will wake the
 * present worker for (armed, and sem_arm took them: nvga_hold.waiting), so the worker may sleep until that wake-up;
 * 0 when a waiting frame has to be looked at again (an unarmed or polled hold, or no hold at all). 1 with nothing
 * waiting. Under the family's lock. */
int      nvga_pres_waits_woken(const struct nvga *g);

#ifdef __cplusplus
}
#endif
#endif
