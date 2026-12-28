/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGAccelerator core (phase A0): the state of IOSurface planes in video memory, their grants to processes, write
 * holds, CPU coherence and the display pipe's flip queue. Plain C, no Apple or NVIDIA header, no locking of its own:
 * the IOKit side (the accelerator's family lock, see NVGA-0 §6) serialises every call. Everything that touches the
 * RM, the GPU or the display goes through struct nvga_backend, so the same code runs in the kext and in the host
 * test (kernel/accel/host/test_nvga_core.c).
 *
 * Design: 2508c38b:docs/historico/diseno/NVGA-0-contrato-y-diseno.md.
 */
#ifndef NVGA_CORE_H
#define NVGA_CORE_H
#include <stdint.h>
#include "nvga_abi.h"

#define NVGA_MAX_GRANTS 16  /* processes that may hold one plane's video memory at once (WindowServer, app, captures)   */
#define NVGA_MAX_HOLDS  32  /* writers in flight on one plane: 8 refused command buffers (17-dic); no such count in the reference */
#define NVGA_MAX_HEADS  4
#define NVGA_PRESENT_Q  4   /* display pipe transactions queued per head                                               */

enum nvga_layout { NVGA_LAYOUT_PITCH = 1, NVGA_LAYOUT_BLOCK_LINEAR = 2 };

/* What the IOSurface says about one plane (IOSurface properties, read by the IOKit side). */
struct nvga_plane_desc {
    uint32_t width, height, bytes_per_row, format; /* format: the IOSurface pixel format FourCC                        */
    uint64_t bytes;                                /* the plane's allocation, page rounded                              */
    uint32_t layout;                               /* enum nvga_layout; v1 shares NVGA_LAYOUT_PITCH only (NVGA-D6)      */
    uint32_t cpu_cacheable;                        /* the IOSurface asked for a cacheable CPU mapping                   */
    uint64_t vram_min;                             /* video memory to allocate at least (0: bytes): see nvga_vram_min   */
    /* 0.6.43 (IOSurface rows of 64 bytes): the row pitch of the plane's video memory. 0 = bytes_per_row (the copies
     * keep the IOSurface's bytes as they are). Otherwise the core set it (nvga_plane_add) to bytes_per_row rounded up
     * to NVGA_DRV_PITCH_ALIGN, the driver's own linear layout, and every copy between the pages and the video memory
     * converts the rows (backend copy_rows): a Vulkan image of the driver imports that memory exactly (route P1), with
     * no private image for the CPU to keep in step (route P3). */
    uint32_t vram_pitch, rsvd0;
};
/* The row pitch of the plane's video memory. */
static inline uint32_t nvga_vram_pitch(const struct nvga_plane_desc *d)
{
    return d->vram_pitch ? d->vram_pitch : d->bytes_per_row;
}

/* NVGA 0.5.9 (15th K1, G4): the ICD imports a linear image with its own layout, rows aligned to 128 bytes and the
 * height rounded up to 128 rows (1920x1080 BGRA: 7680 x 1152 = 8847360 bytes), and refuses video memory smaller than
 * that. The copies keep the IOSurface's bytes; only the allocation (and so the grant's size) grows. */
#define NVGA_DRV_PITCH_ALIGN 128u
#define NVGA_DRV_ROWS_ALIGN  128u
static inline uint64_t nvga_vram_min(uint32_t bytes_per_row, uint32_t height)
{
    const uint64_t pitch = ((uint64_t) bytes_per_row + NVGA_DRV_PITCH_ALIGN - 1) & ~(uint64_t) (NVGA_DRV_PITCH_ALIGN - 1);
    const uint64_t rows = ((uint64_t) height + NVGA_DRV_ROWS_ALIGN - 1) & ~(uint64_t) (NVGA_DRV_ROWS_ALIGN - 1);
    if (!pitch || !rows || rows > (UINT64_MAX - 0xffffull) / pitch) return UINT64_MAX;
    return (pitch * rows + 0xffffull) & ~0xffffull;
}

/* The backend. Every function returns 0 or an enum nvga_status. ctx is the backend's own. */
struct nvga_backend {
    void *ctx;
    uint32_t client;   /* the accelerator's own kernel RM client: source_client of every grant                    */
    /* Video memory for a plane under the accelerator's kernel RM client (NVKMS KAPI allocateMemory, or the RM ops of
     * NVGRM). *granted is the real size (64 KiB multiple). */
    uint32_t (*vram_alloc)(void *ctx, uint64_t bytes, uint32_t layout, uint32_t *rm_memory, uint64_t *granted);
    void     (*vram_free)(void *ctx, uint32_t rm_memory);
    /* Let RM client `client` DUP `rm_memory` (RM share policy, RS_SHARE_TYPE_CLIENT, RS_ACCESS_DUP_OBJECT), or take
     * that right back. Revoking does not free what the client already duplicated. */
    uint32_t (*share)(void *ctx, uint32_t rm_memory, uint32_t client, int grant);
    /* Does RM client `client` belong to the task `task` (NVGRM knows each client's connection and its task)? */
    int      (*client_of_task)(void *ctx, uint32_t client, uint64_t task);
    /* Is RMT connection index `fd` one of the task's? (NVGRM: the connection's owner). */
    int      (*fd_of_task)(void *ctx, int32_t fd, uint64_t task);
    /* NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD of rm_memory from the accelerator's client to the empty export
     * descriptor `fd` (NVKMS KAPI exportMemory does the same control). */
    uint32_t (*export_fd)(void *ctx, uint32_t rm_memory, int32_t fd);
    /* Copy a plane between its video memory and its system-memory backing (the IOSurface's own pages):
     * to_vram 1 is a page-on, 0 a page-off. Synchronous: returns when the copy is complete and visible. */
    uint32_t (*copy)(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint64_t bytes, int to_vram);
    /* Write holds: take a reference to a process's semaphore surface (kernel RM clients may DUP any object), read
     * its current value, drop it. sem_ref is the backend's handle. */
    uint32_t (*sem_ref)(void *ctx, uint32_t client, uint32_t object, uint32_t index, uint32_t *sem_ref);
    uint32_t (*sem_read)(void *ctx, uint32_t sem_ref, uint64_t *value);
    void     (*sem_unref)(void *ctx, uint32_t sem_ref);
    /* NVGA_HOLD_ARM_FD: the same reference, to the object exported to RMT connection index `fd` (imported into the
     * accelerator's client). NVGA_ST_UNSUPPORTED when that object is not a semaphore surface; else 0 or the RM's
     * status. NULL: the backend cannot import (the core answers NVGA_ST_UNSUPPORTED). */
    uint32_t (*sem_ref_fd)(void *ctx, int32_t fd, uint32_t index, uint32_t *sem_ref);
    /* Display: flip head to the plane's video memory (NVKMS KAPI applyModeSetConfig through NVGDisplay). */
    uint32_t (*flip)(void *ctx, uint32_t head, uint32_t rm_memory, const struct nvga_plane_desc *desc);
    /* A5, optional (NULL: not offered). The plane's video memory, allocated knowing what the plane is: the display
     * layer allocates a plane that can be scanned out as scan-out memory from the start (NVKMS KAPI allocateMemory
     * SCANOUT: contiguous, ISO), because a plane already imported by a process cannot move later. Same contract as
     * vram_alloc, which the core uses instead when this is NULL. */
    uint32_t (*vram_alloc_plane)(void *ctx, const struct nvga_plane_desc *desc, uint64_t bytes, uint32_t layout,
                                 uint32_t *rm_memory, uint64_t *granted);
    /* A5, optional. Flip head now, and let the display wait in hardware until the semaphore of sem_ref (a sem_ref of
     * this backend, the plane's only outstanding writer) reaches value (NVGA-0 §4.5, §7): no CPU wait in the frame's
     * path. From a nonzero return the core falls back to flipping once the plane is ready. While the flip is pending
     * the core does not sem_unref sem_ref (see struct nvga_tx). */
    uint32_t (*flip_wait)(void *ctx, uint32_t head, uint32_t rm_memory, const struct nvga_plane_desc *desc,
                          uint32_t sem_ref, uint64_t value);
    uint64_t (*now_ns)(void *ctx);
    void     (*log)(void *ctx, const char *what, uint32_t surface, uint32_t plane, uint64_t a, uint64_t b);
    /* A4 (D-A12), optional (NULL: holds are only polled). Ask the backend to wake whoever waits for the core (rm->gen
     * and sys.wake in the RM backend) when the semaphore of sem_ref reaches value, by an RM callback. 0: armed;
     * nonzero (reached already, no callback, no free waiter): not armed, and the core polls as it always did.
     * Readiness is still decided by sem_read: the wake-up only says when to look. sem_disarm takes one armed
     * waiter of sem_ref for value back; the core calls it when the hold ends, before its sem_unref, also when
     * sem_ref is lent to a flip_wait flip that drops it later (the waiter belongs to the hold, not to the flip). Disarming a waiter that already fired is a no-op. */
    uint32_t (*sem_arm)(void *ctx, uint32_t sem_ref, uint64_t value);
    void     (*sem_disarm)(void *ctx, uint32_t sem_ref, uint64_t value);
    /* 0.6.43, optional (NULL: the video memory keeps the IOSurface's rows). As copy, row by row: `rows` rows of
     * row_bytes bytes, sys_pitch bytes apart in the system pages and vram_pitch bytes apart in the video memory. The
     * bytes of a video memory row past row_bytes are left as they are. Synchronous, like copy. */
    uint32_t (*copy_rows)(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint32_t sys_pitch, uint32_t vram_pitch,
                          uint32_t row_bytes, uint32_t rows, int to_vram);
};

struct nvga_hold {
    uint32_t id;           /* 0 = free slot                                                                     */
    uint32_t writer;       /* the writer's RM client                                                            */
    uint64_t task;
    uint32_t armed, sem_ref;
    uint64_t value, t_open, t_arm;
    uint32_t lent;         /* A5: a flip_wait flip uses sem_ref; the flip's end drops it, not the hold          */
    uint32_t waiting;      /* A4: sem_arm took it: the backend's waiter for value is registered until sem_disarm */
    uint32_t expired;      /* diagnostic deadline or orphan; does not release the hold */
};

struct nvga_grant { uint32_t client; int32_t fd; uint64_t task; };   /* client: DUP grant; fd: export (client 0) */

struct nvga_plane {
    uint32_t surface, plane;      /* surface 0 = free slot                                                       */
    uint64_t owner_task;          /* the task that created the IOSurface (accounting)                            */
    struct nvga_plane_desc desc;
    uint64_t sys_cookie;          /* the IOSurface's system-memory backing, for copies (the IOKit side's handle) */
    uint32_t rm_memory;           /* 0 = no video memory                                                         */
    uint64_t vram_bytes;
    uint32_t block;               /* name of the current video memory; never 0 while rm_memory != 0              */
    uint32_t valid;               /* NVGA_VALID_*                                                                */
    uint32_t vram_why;           /* who last left video memory as the only copy: 2 GPU (DIRTY), 3 the kext's blit */
    uint32_t cpu_locks, cpu_write;
    uint32_t kernel_pins;        /* transient native RM operation; excludes internal budget eviction */
    uint32_t scanout;             /* heads scanning it out, or holding it as the next flip                       */
    struct nvga_grant grants[NVGA_MAX_GRANTS];
    struct nvga_hold holds[NVGA_MAX_HOLDS];
    /* F4: the first task that took the plane to the GPU (GRANT or EXPORT), and whether it was a compositor
     * (nvga_compositor). The writer of a plane is the task that first renders it, which in practice is the task that
     * created the IOSurface (an app renders its drawable before presenting it; WindowServer its own buffers). */
    uint64_t first_writer;
    uint32_t compositor_owned;
    /* 0.6.36 (Angry Birds, K1 14-dic: old frames when WindowServer swaps its buffers): writes NVGA heard of since the
     * plane got its video memory (GPU holds, CPU write locks, the kext's own writes), and flips made without any */
    uint32_t writes, unwritten_flips;
    /* audit 14-dic: every write NVGA hears of, never reset (writes is reset with new video memory) */
    uint32_t gen;
    /* A1 (page-off without the family's lock): a copy to system memory runs with the lock let go (nvga_pageoff_begin/end);
     * the plane's video memory and system memory stay put meanwhile (no eviction, no removal: removal waits for end) */
    uint32_t po_inflight, po_remove;
    /* the IOSurface's seed at the last event that ordered the two copies (registration, grant, GPU DIRTY) */
    uint32_t seed, seed_known;
};

/* A1: what an unlocked page-off copies, taken under the lock by nvga_pageoff_begin and given back to nvga_pageoff_end */
struct nvga_po_ticket {
    uint32_t surface, plane, rm_memory, block, gen;
    uint64_t sys_cookie;
    struct nvga_plane_desc desc;
};

enum nvga_present_state { NVGA_TX_FREE = 0, NVGA_TX_WAITING = 1, NVGA_TX_FLIPPED = 2 };
struct nvga_tx {
    uint32_t state, surface, plane, vsync;
    uint64_t t_commit, t_ready, t_flip;
    /* A5: flipped with flip_wait on this backend sem_ref (0: none). sem_owner 1 once the hold that lent it is gone:
     * the transaction's end then drops the reference (sem_unref); while the hold lives, the hold keeps it. */
    uint32_t sem_ref, sem_owner;
    uint32_t stall_said;   /* NVGA_PRESENT_STALL_NS passed with no vblank, already logged */
};
/* A queued frame not on the display this long after its commit never gets there in time for anyone: well beyond any
 * frame, well inside the watchdog that kills WindowServer (about 40 s). */
#define NVGA_PRESENT_STALL_NS (5ull * 1000 * 1000 * 1000)
struct nvga_head {
    struct nvga_tx q[NVGA_PRESENT_Q];   /* q[0] is the oldest                                                     */
    struct nvga_tx on_screen;           /* latched at the last vblank                                             */
    struct nvga_present_stats stats;
};

struct nvga_stats {
    uint64_t grants, grant_refused, exports, export_refused, pageon, pageoff, moved, holds_given_up, holds_timed_out, evictions;
    uint64_t holds_armed_callback, holds_polled;   /* A4: arms the backend took (sem_arm 0), and those it did not */
    uint64_t pageoff_forced;   /* nvga_cpu_pageoff(force) refused with a write still outstanding */
    uint64_t holds_refused_compositor;   /* F4: a non-compositor task asked for a hold on a compositor's plane */
    uint64_t kernel_writes;    /* P7: nvga_kernel_wrote, the kext's own writes into a plane's video memory */
    uint64_t evict_retries;    /* 0.6.45: allocations the RM refused, retried once after evicting */
    uint64_t po_unlocked, po_unlocked_raced;   /* A1: page-offs copied without the lock, and those a write overtook */
    uint64_t grant_owner_known;   /* PA4: grants to a client the plane already shared with, owner not asked again */
    uint64_t present_stalled;     /* queued frames dropped after NVGA_PRESENT_STALL_NS without reaching the display */
};
#define NVGA_MAX_COMPOSITORS 4u

struct nvga {
    const struct nvga_backend *be;
    struct nvga_plane *planes;
    uint32_t nplanes;
    uint32_t next_block, next_hold;
    uint64_t vram_used, vram_budget;
    struct nvga_head heads[NVGA_MAX_HEADS];
    struct nvga_stats stats;
    uint64_t compositors[NVGA_MAX_COMPOSITORS];   /* F4: tasks the IOKit side found to be the compositor */
    /* 0.6.34 (full-screen black, K1 13-dic): the plane each head flipped last, for the flip diagnostic line */
    uint32_t diag_surface[NVGA_MAX_HEADS], diag_plane[NVGA_MAX_HEADS];
    uint64_t diag_recent[NVGA_MAX_HEADS][4];   /* 0.6.51: the planes a head scanned lately (surface << 32 | plane + 1) */
    uint32_t diag_recent_next[NVGA_MAX_HEADS];
    uint64_t diag_pageon_granted;                  /* page-ons over a plane some task already imported */
    uint64_t diag_cpu_refused;                     /* CPU writes of a tile not uploaded again (logged thinned out) */
    uint64_t diag_pageoff;                         /* page-offs of planes up to 1 MiB (black WebKit tiles, 23-dic) */
    uint32_t pitch_rows;                           /* 0.6.43: 1 = planes of rows not a multiple of 128 B get video
                                                    * memory of the driver's rows (nvga_set_pitch_rows) */
    uint32_t seed_order;          /* nvgaseedorder=1: a CPU write after the last DIRTY is uploaded (docs/REFACTOR.md) */
    uint32_t pitched_planes;                       /* planes added with such video memory (diagnostic) */
};

void     nvga_init(struct nvga *g, const struct nvga_backend *be, struct nvga_plane *table, uint32_t n,
                   uint64_t vram_budget);

/* 0.6.43: on (the default when the backend has copy_rows; boot-arg nvgapitch=0 turns it off), planes added from now
 * on whose rows are not a multiple of NVGA_DRV_PITCH_ALIGN get video memory with the driver's rows (desc.vram_pitch).
 * Planes already added keep what they have. */
void     nvga_set_pitch_rows(struct nvga *g, int on);
/* The row pitch nvga_plane_add would give the video memory of a plane of desc d now: 0 = its own bytes_per_row. */
uint32_t nvga_vram_pitch_for(const struct nvga *g, const struct nvga_plane_desc *d);

/* The family created an IOSurface resource for a plane (system memory only until a GPU wants it). */
uint32_t nvga_plane_add(struct nvga *g, uint32_t surface, uint32_t plane, uint64_t task,
                        const struct nvga_plane_desc *d, uint64_t sys_cookie);
/* The IOSurface is gone. Grants are revoked and the video memory freed; what processes duplicated stays alive in
 * the RM until they free it, which is the RM's reference counting, not ours. */
void     nvga_plane_remove(struct nvga *g, uint32_t surface, uint32_t plane);

/* NVGA_SEL_SURF_GRANT. task_holds_surface: the IOKit side looked the surface up for the calling task. */
void     nvga_grant(struct nvga *g, uint64_t task, int task_holds_surface, struct nvga_surf_share *r);
/* NVGA_SEL_SURF_EXPORT. */
void     nvga_export(struct nvga *g, uint64_t task, int task_holds_surface, struct nvga_surf_export *r);
/* NVGA_SEL_SURF_DIRTY. */
void     nvga_dirty(struct nvga *g, uint64_t task, int task_holds_surface, struct nvga_surf_share *r);
/* F4: the IOKit side found task to be the compositor (WindowServer, as a system account: uid < 500), or no longer.
 * Only a compositor may hold a plane a compositor first took to the GPU, so no other process can stall what
 * WindowServer composites; any task with a grant may still hold its own planes (an app's drawable, also when
 * WindowServer flips it straight to the display); the refusal is NVGA_ST_COMPOSITOR (NOT_OWNER stays "no grant").
 * nvga_task_gone forgets the task too. NVGA_ST_LIMIT when full. */
uint32_t nvga_compositor(struct nvga *g, uint64_t task, int on);
/* NVGA_SEL_HOLD. */
void     nvga_hold(struct nvga *g, uint64_t task, uint32_t writer_client, struct nvga_hold_req *r);
/* Retire only completed holds; 1 when the plane exists and has no outstanding GPU or CPU write. */
int      nvga_ready(struct nvga *g, uint32_t surface, uint32_t plane);
void     nvga_state(struct nvga *g, struct nvga_surf_state *s);
/* A user client closed: revoke grants; keep unresolved holds until completion or verified recovery. */
void     nvga_task_gone(struct nvga *g, uint64_t task);

/* CPU access (IOSurfaceLock through the family's surface lock): NVGA_ST_BUSY while a writer is outstanding. */
uint32_t nvga_cpu_lock(struct nvga *g, uint32_t surface, uint32_t plane, int write);
uint32_t nvga_cpu_unlock(struct nvga *g, uint32_t surface, uint32_t plane);
/* Device cache readback: force records a deadline; no copy while GPU writes are outstanding. */
uint32_t nvga_cpu_pageoff(struct nvga *g, uint32_t surface, uint32_t plane, int force);
/* A1, docs/A1-pageoff-sin-cerrojo.md. begin (lock held): NVGA_ST_OK with *copy 1 and the ticket when a copy is needed
 * (the plane is marked in flight), *copy 0 when system memory is current; BUSY while a writer is outstanding or another
 * page-off is in flight. nvga_pageoff_copy runs without the family's lock (the backend must serialise itself).
 * end (lock held): the plane is marked current only when the copy succeeded and its block and generation did not
 * move; BUSY then (a write came in: copy again). A removal asked meanwhile happens here. */
uint32_t nvga_pageoff_begin(struct nvga *g, uint32_t surface, uint32_t plane, struct nvga_po_ticket *t, int *copy);
uint32_t nvga_pageoff_copy(const struct nvga_backend *be, const struct nvga_po_ticket *t);
uint32_t nvga_pageoff_end(struct nvga *g, const struct nvga_po_ticket *t, uint32_t copy_status);
int      nvga_pageoff_inflight(struct nvga *g, uint32_t surface, uint32_t plane);
/* Video memory holding the newest content (allocated within the budget, evicting others, and paged on). */
uint32_t nvga_plane_vram(struct nvga *g, uint32_t surface, uint32_t plane);

/* P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): the kext's own access to a plane's video memory, for WindowServer's legacy blits.
 * Contract: nvga_kernel_access, the kext's copy into or out of rm_memory, and nvga_kernel_wrote all happen under ONE
 * hold of the family's lock, and pin resolved handles across any later allocation that can evict them; a blit that failed before
 * writing anything is not followed by nvga_kernel_wrote, so the plane's validity stays what it was.
 * nvga_kernel_access: write 1 (destination) is NVGA_ST_BUSY while a writer is outstanding or any CPU lock is held;
 * write 0 (source) while a writer is outstanding or a CPU lock writes. Otherwise the video memory holds the newest
 * content (allocated within the budget and paged on, as for a grant) and *rm_memory and *desc say where and what it is.
 * A plane on screen (scanout) may be either: as a destination the display may show the frame while it is written,
 * which is what WindowServer asks for with these slots.
 * nvga_kernel_wrote: the video memory is now the only newest copy (NVGA_VALID_VRAM), counted in kernel_writes. */
uint32_t nvga_kernel_access(struct nvga *g, uint32_t surface, uint32_t plane, int write, uint32_t *rm_memory,
                            struct nvga_plane_desc *desc);
/* Under the family lock, protect an already-resolved allocation against nested eviction. */
uint32_t nvga_kernel_pin(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t rm_memory);
void     nvga_kernel_unpin(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t rm_memory);
void     nvga_kernel_wrote(struct nvga *g, uint32_t surface, uint32_t plane);
/* 0.6.38: the IOSurface's seed moved (a CPU write lock) and no page-off came before it: the system memory is the newest
 * copy, the next grant pages it on. Refused (0) while a GPU write or a scan-out holds the plane. 1 when marked. */
int      nvga_cpu_wrote(struct nvga *g, uint32_t surface, uint32_t plane);
/* Records the seed without asking for an upload: what the CPU wrote until here is older than what happens now. */
void     nvga_seed_note(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t seed);
/* The IOSurface's seed as seen at a grant: moved since the last record = the CPU wrote, nvga_cpu_wrote. Its result. */
int      nvga_cpu_seed(struct nvga *g, uint32_t surface, uint32_t plane, uint32_t seed);

/* Memory pressure: give back the video memory of planes nobody holds (no grant, hold, CPU lock or scanout),
 * paging them off first. Returns the bytes freed. */
uint64_t nvga_evict(struct nvga *g, uint64_t want);

/* Display pipe (IOAccelDisplayPipe::performTransaction and the vblank interrupt). */
uint32_t nvga_present_submit(struct nvga *g, uint32_t head, uint32_t surface, uint32_t plane, int vsync);
void     nvga_present_tick(struct nvga *g, uint32_t head);   /* after a write completes, or on a timer      */
void     nvga_present_vblank(struct nvga *g, uint32_t head); /* the head latched the last flip               */
/* A5: the flip in flight on head will never latch (the display abandoned it: device closing, head gone). It leaves
 * the queue uncounted as completed; the frame on screen stays what it was. */
void     nvga_present_flip_failed(struct nvga *g, uint32_t head);
/* A5: the head went back to the framebuffer's own buffer (NVGA_SEL_PRESENT_SUBMIT with surface 0, latched): nothing of
 * NVGA is on screen any more. Frames still waiting are dropped. NVGA_ST_BUSY while a flip is in flight. */
uint32_t nvga_present_off(struct nvga *g, uint32_t head);

#endif
