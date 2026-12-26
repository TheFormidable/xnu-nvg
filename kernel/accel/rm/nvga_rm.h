/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGA fase A3: the nvga core's backend on NVGRM (the selected NVIDIA RM inside XnuNvgRM), through the nvgRmPointers
 * table (nvg_rm_ptrs.h, D-K24): NVGA's own kernel RM client, device and subdevice on the GPU of its PCI function;
 * video memory for IOSurface planes (NV01_MEMORY_LOCAL_USER, pitch); the RM share policy that lets a process's client
 * DUP that memory (the zero-copy grant, NVRMSurfShareEsc v2 path); ownership checks through NVGRM's connection
 * table; page-on/off through short-lived BAR1 kernel mappings, in chunks (the RTX 5050 here has a 64 MiB BAR1).
 *
 * Semaphore surfaces (A4 groundwork): a writer's entry is read the way nvidia-drm reads it (64-bit, or 32-bit with
 * the max-submitted word); waking on it without polling (REGISTER_WAITER) is A4. Export to a descriptor (A4) is
 * NVKMS KAPI's: an export into one of the process's RMT control connections, found by NVGRM's nv_get_file_private. Not
 * yet: flips (A5), which return NV_ERR_NOT_SUPPORTED and the caps say so. Plain C; no Apple header (the kext supplies the
 * system-memory side through struct nvga_rm_sys).
 */
#ifndef NVGA_RM_H
#define NVGA_RM_H

#include <stdint.h>
#include "nvga_core.h"
#include "nvg_rm_ptrs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_RM_CHUNK (16ull << 20)      /* largest BAR1 window one page-on/off step maps */
#define NVGA_RM_MAX_MEM 8192u            /* video-memory objects NVGA tracks at once: the reference keeps no table, the RM decides; loops stop at mem_hw */
#define NVGA_RM_MAX_SEM 2048u            /* semaphore-surface entries referenced at once; loops stop at sem_hw */

/* What the kext provides: the IOSurface's system-memory side, and its log. */
struct nvga_rm_sys {
    void *ctx;
    /* Copy `bytes` between the plane's system memory (sys_cookie, from offset `off`) and the mapped video memory
     * `va`: to_vram 1 copies system -> video. 0 on success. */
    uint32_t (*copy)(void *ctx, uint64_t sys_cookie, uint64_t off, volatile void *va, uint64_t bytes, int to_vram);
    void (*log)(void *ctx, const char *what, uint64_t a, uint64_t b);
    uint64_t (*now_ns)(void *ctx);
    /* A4 (D-A12), at the end so that positional initialisers stay valid; both or neither (NULL: no copy engine and
     * no waits by callback, everything as in A3). wake runs in the RM's notification context (the semaphore
     * surface's waiter callback): it may only wake (thread_wakeup on gen). sleep blocks the calling thread until
     * wake(gen) or `ns` elapsed, and returns at once when *gen != seen. */
    void (*wake)(void *ctx, volatile uint32_t *gen);
    void (*sleep)(void *ctx, volatile uint32_t *gen, uint32_t seen, uint64_t ns);
    /* A1 (docs/A1-pageoff-sin-cerrojo.md), at the end too, both or neither: a recursive lock around every entry of the copy
     * engine (its channel, pushbuffer and staging are shared), so that a page-off may copy without the family's lock.
     * NULL: the callers serialise as before. */
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    /* PA4 (19-dic), at the end, all three or none (NULL: every copy goes through the staging buffers): the copy engine
     * reads and writes the IOSurface's own pages, as the reference driver lets its copy engine read a surface's pages
     * instead of copying them through the CPU. host_pages wires sys_cookie's memory (it stays wired, its pages where
     * they are, until host_unwire) and describes it: *phys the page addresses of every page its bytes touch, *n of
     * them, *off where its first byte is in the first page. 0 on success (nothing wired otherwise). host_pages_done
     * gives the array back once the RM has registered it. */
    uint32_t (*host_pages)(void *ctx, uint64_t sys_cookie, const uint64_t **phys, uint64_t *n, uint32_t *off);
    void (*host_pages_done)(void *ctx, const uint64_t *phys, uint64_t n);
    void (*host_unwire)(void *ctx, uint64_t sys_cookie);
    /* H1 (24-dic), at the end, NULL: nothing. The channel is hung with these pages mapped: keep them wired for good, even
     * when the caller drops its own reference to the memory (releasing a wired descriptor unwires it). */
    void (*host_keep)(void *ctx, uint64_t sys_cookie);
};

struct nvga_rm_mem {
    uint32_t handle;   /* 0: free slot */
    uint64_t bytes;
    uint64_t gpu_va;   /* the copy engine's mapping of it in NVGA's VA space (0: none yet); unmapped before free */
};

/* One writer's semaphore-surface entry, as NVKMS KAPI imports it (nvKmsKapiImportSemaphoreSurface): the surface
 * duplicated into NVGA's client, its memory referenced (NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY), and the page of the
 * entry mapped into the kernel. */
struct nvga_rm_sem {
    uint32_t h_surface;             /* 0: free slot                                                          */
    uint32_t h_mem, h_max;          /* the semaphore memory, and the max-submitted memory (32-bit semaphores) */
    uint64_t map, max_map;          /* kernel mappings of the entry's page (pLinearAddress as returned)       */
    uint32_t off, max_off;          /* the entry's byte offset inside those mappings                          */
    uint32_t index, refs;           /* the semaphore index (for REGISTER_WAITER), and the holds that share this
                                     * entry (A5: one sem_ref per timeline and index, so NVKMS imports it once) */
};

/* ---- A4 (D-A12): NVGA's own copy-engine channel (rm/nvga_ce.c) ----
 * NVKMS's kernel CE channel (nvidia-push-init.c, nvkms-difr.c) built through the same RM ops: a GPFIFO channel on a
 * copy engine of NVGA's device, its CE object, a pushbuffer and notifiers in system memory, and a timeline semaphore
 * surface bound to the channel so that waits wake by REGISTER_WAITER callback instead of polling. Page-on/off copy
 * between the plane's video memory and two RM-owned system-memory staging buffers; the kext copies staging <-> the
 * IOSurface pages with its existing sys.copy (the CE never sees the surface's pages, as in the reference driver's staging). */
#define NVGA_CE_STAGE_MAX   (8ull << 20)  /* one staging buffer; two of them, pipelined                          */
#define NVGA_CE_STAGE_MIN   (1ull << 20)  /* what is tried when 8 MiB of system memory is not there              */
#define NVGA_CE_PB_BYTES    0x10000u      /* pushbuffer ring                                                      */
#define NVGA_CE_GP_ENTRIES  512u          /* GPFIFO entries (power of 2), right after the ring                     */
#define NVGA_RM_WAITERS     16u           /* REGISTER_WAITER registrations NVGA may have outstanding at once      */
#define NVGA_CE_WAIT_NS     (2000ull * 1000 * 1000)   /* one chunk; past it the channel is taken for hung       */

enum nvga_copy_mode { NVGA_COPY_AUTO = 0, NVGA_COPY_BAR1 = 1, NVGA_COPY_CE = 2 };
enum nvga_ce_state  { NVGA_CE_OFF = 0, NVGA_CE_READY = 1, NVGA_CE_UNAVAILABLE = 2, NVGA_CE_BROKEN = 3 };

struct nvga_ce_buf {
    uint32_t h, pad;
    uint64_t bytes, cpu, gpu;       /* kernel mapping, GPU VA                                                  */
};

/* One REGISTER_WAITER registration. cb is the NVOS10_EVENT_KERNEL_CALLBACK_EX the RM keeps a pointer to: it stays
 * here (never on a stack) until the RM has called it or unregistered it. */
struct nvga_rm_waiter {
    volatile uint32_t state;        /* enum in nvga_ce.c: free, busy, armed, fired, orphan                    */
    uint32_t h_surface;
    uint64_t index, value;
    void *rm;
    void *cb[2];                    /* { func, arg }                                                           */
};

struct nvga_ce_stats {
    uint64_t ce_bytes, ce_ns, ce_copies, bar1_bytes, bar1_ns, bar1_copies;
    uint64_t submits, drains, waits, wake_callback, wake_poll, already, timeouts, register_failed, orphans;
    uint64_t init_ns;
    uint64_t blit_ce, blit_bar1, blit_lines;   /* P7: nvga_rm_blit by the copy engine, by BAR1, and their lines */
    uint64_t host_copies, host_maps, host_hits, host_evicted, host_refused;   /* PA4: copies on the surface's own pages */
};

/* PA4: IOSurface pages registered with the RM (NV01_MEMORY_SYSTEM_OS_DESCRIPTOR) and mapped on the copy engine, kept
 * while the surface keeps them, as the reference driver keeps its imports: registering and mapping cost more than the
 * copy when redone every frame. At most NVGA_CE_HOSTMAP_BYTES wired at once, the least recently used go first. */
#define NVGA_CE_HOSTMAPS 64u
#define NVGA_CE_HOSTMAP_BYTES (256ull << 20)
struct nvga_ce_hostmap {
    uint64_t cookie;   /* 0: free */
    uint64_t gpu, bytes, used;
    uint32_t h, off;
};

struct nvga_ce {
    uint32_t state, mode;           /* enum nvga_ce_state, enum nvga_copy_mode                               */
    uint32_t init_status, init_step;/* why it is unavailable or broke: the RM status, and the bring-up step  */
    uint32_t host_class, ce_class, usermode_class, engine, ce_index, class_engine_id, userd_size, coherent;
    uint32_t h_va, h_pb_va, h_usermode, h_userd, h_error, h_channel, h_ce, h_semsurf, bound;
    struct nvga_ce_buf pb, notif, sem, stage[2];
    uint64_t usermode, userd;       /* kernel mappings                                                         */
    uint64_t stage_bytes;
    uint32_t gp_put, pb_put, kicks;
    uint32_t pm_epoch;              /* NVGRM's suspend count at the last doorbell                           */
    uint64_t submitted;             /* last timeline value pushed; the GPU writes it at sem.cpu + 0          */
    struct nvga_ce_stats st;
    struct nvga_ce_hostmap host[NVGA_CE_HOSTMAPS];
    uint64_t host_bytes, host_clock;
    uint32_t host_status, host_pad; /* PA4: the RM refused page lists (an NVGRM without them): staging from then on */
    uint32_t scratch[256] __attribute__((aligned(8)));   /* large RM control parameters (class list, engine list): off the stack  */
};

struct nvga_rm {
    struct nvg_rm_ptrs ptrs;
    uint64_t rm_ops[16];            /* nvidia_modeset_rm_ops_t, opaque here (static_assert in nvga_rm.c) */
    void *sp;                       /* nvidia_modeset_stack_ptr */
    uint32_t gpu_id, device_instance;
    uint32_t h_client, h_device, h_subdevice;
    uint32_t next_handle;
    int gpu_open;
    struct nvga_rm_sys sys;
    struct nvga_rm_mem mem[NVGA_RM_MAX_MEM];
    uint32_t mem_hw, sem_hw;        /* high-water marks of mem[] and sem[] */
    uint32_t sem_stride, sem_max_off; /* NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT; stride 0: no support */
    struct nvga_rm_sem sem[NVGA_RM_MAX_SEM];
    uint32_t last_status;           /* last RM status, for the log and the caps of the user client */
    uint32_t sem_caps;              /* NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_*                         */
    volatile uint32_t gen;          /* bumped by every waiter callback; sys.sleep/wake sleep and wake on it      */
    uint32_t sem_wakeups;           /* A4: the backend's sem_arm registers waiters (nvga_rm_sem_wakeups); 0: off */
    struct nvga_rm_waiter waiter[NVGA_RM_WAITERS];
    struct nvga_ce ce;
};

/* Open NVGA's side of the RM for the GPU at that PCI location: version check of the rm ops, GPU open, client,
 * device, subdevice. 0 or the RM status that stopped it (everything already made is undone). */
uint32_t nvga_rm_open(struct nvga_rm *rm, const struct nvg_rm_ptrs *ptrs, uint32_t domain, uint32_t bus,
                      uint32_t slot, uint32_t function, const struct nvga_rm_sys *sys);
void     nvga_rm_close(struct nvga_rm *rm);
/* Fill the nvga core's backend with this RM (be->ctx = rm). */
void     nvga_rm_backend(struct nvga_rm *rm, struct nvga_backend *be);
/* Take another kernel client's video memory (h_client_src, h_src; `bytes` long) into NVGA's table: NV04_DUP_OBJECT
 * under NVGA's device. *handle then works with every backend entry (share, export_fd, copy, vram_free) as memory NVGA
 * allocated. NV_ERR_INSUFFICIENT_RESOURCES when the table is full; otherwise the RM's status (nothing kept on failure). */
uint32_t nvga_rm_adopt(struct nvga_rm *rm, uint32_t h_client_src, uint32_t h_src, uint64_t bytes, uint32_t *handle);

/* ---- A4 (D-A12) ---- */
/* Bring the copy-engine channel up now (the first page-on/off in mode AUTO or CE otherwise does). 0 or the RM status;
 * rm->ce.init_step says which step. Needs sys.wake and sys.sleep. */
uint32_t nvga_ce_start(struct nvga_rm *rm);
/* PA4: before sys_cookie's memory goes away: its pages' registration with the RM (if any) is undone and they are
 * unwired (sys.host_unwire). Takes the copy engine's lock. */
void     nvga_ce_host_forget(struct nvga_rm *rm, uint64_t sys_cookie);
/* enum nvga_copy_mode: AUTO (copy engine when it is up, BAR1 otherwise), BAR1 only, or copy engine only. */
void     nvga_ce_set_mode(struct nvga_rm *rm, uint32_t mode);
/* The core's hold wake-ups through the backend (sem_arm/sem_disarm): off until set, so a kernel that has not
 * validated REGISTER_WAITER on the card (2508c38b:docs/historico/diseno/NVGA-A4-copy-engine.md §7) keeps polling holds. The direct
 * nvga_rm_sem_arm/wait calls do not look at it. */
void     nvga_rm_sem_wakeups(struct nvga_rm *rm, int on);
/* Hold waits: a REGISTER_WAITER on the writer's semaphore (sem_ref from sem_ref/sem_ref_fd) for `value`; its callback
 * bumps rm->gen and calls sys.wake. 0: armed; NV_ERR_ALREADY_SIGNALLED: reached already; else the RM's status (the
 * caller polls). Disarmed by nvga_rm_sem_disarm with the same value, or when the entry goes with its last reference.
 * Holds share one sem_ref per semaphore (refs), so a hold disarms its own value before its sem_unref: a waiter left
 * armed by a shared entry stays registered until the writer reaches its value. */
uint32_t nvga_rm_sem_arm(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value);
/* Unregisters one armed waiter of sem_ref for `value` (one per call: two holds may arm the same value). */
void     nvga_rm_sem_disarm(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value);
/* Sleep until the writer's semaphore reaches `value` (callback wake, polled every poll_ns as a backstop), at most
 * timeout_ns. 0, NV_ERR_TIMEOUT, or the status of a bad reference. */
uint32_t nvga_rm_sem_wait(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value, uint64_t timeout_ns, uint64_t poll_ns);
/* P5: one more reference to a sem_ref's entry (the family's events keep the semaphore they mirror), given back with
 * nvga_rm_sem_unref; the entry and its mappings go with the last reference, whoever holds it. 0, or
 * NV_ERR_INVALID_ARGUMENT for a sem_ref that is not live. Under the same serialisation as the backend's sem_ref. */
uint32_t nvga_rm_sem_retain(struct nvga_rm *rm, uint32_t sem_ref);
void     nvga_rm_sem_unref(struct nvga_rm *rm, uint32_t sem_ref);
/* ---- P5 (rm/nvga_vamap.c, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §12): the family's GPU addresses in NVGA's RM VA space ----
 * The family's task ranges are NVGA_VA_WINDOWS windows of NVGA_VA_WINDOW bytes from NVGA_VA_BASE (nvga_gate.cpp
 * new_task). A window is reserved (NV50_MEMORY_VIRTUAL at its fixed address) on its first map; a map is the memory at
 * the family's address with DMA_OFFSET_FIXED and 4 KiB pages, checked. Under the family's lock. */
#define NVGA_VA_BASE     (1ull << 45)
#define NVGA_VA_WINDOW   (1ull << 40)
#define NVGA_VA_WINDOWS  32u
struct nvga_vamap_stats {
    uint64_t windows, window_failed, maps, map_failed, unmaps, unmap_failed, refused, bytes;
};
struct nvga_vamap {
    uint32_t open;
    uint32_t h_window[NVGA_VA_WINDOWS];
    uint32_t window_status[NVGA_VA_WINDOWS];   /* the RM's refusal of a window, kept: not asked again           */
    struct nvga_vamap_stats st;
};
void     nvga_vamap_open(struct nvga_vamap *v);
/* h_memory (NVGA's RM memory, e.g. a plane's video memory) at [va, va + bytes): 0, NV_ERR_INVALID_ARGUMENT (not
 * 4 KiB aligned, outside the windows, across two), NV_ERR_INVALID_ADDRESS (the RM put it elsewhere: undone), or the
 * RM's status. */
uint32_t nvga_vamap_map(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t h_memory, uint64_t va, uint64_t bytes);
/* Undo a map. After nvga_vamap_close, nothing (the windows' free took the mappings along). */
uint32_t nvga_vamap_unmap(struct nvga_rm *rm, struct nvga_vamap *v, uint32_t h_memory, uint64_t va);
/* Free the windows (and every mapping in them), before the RM client closes. */
void     nvga_vamap_close(struct nvga_rm *rm, struct nvga_vamap *v);
#ifdef __cplusplus
#define NVGA_VA_ASSERT static_assert
#else
#define NVGA_VA_ASSERT _Static_assert
#endif
/* The windows end at 2^46 (64 TiB): below 2^47, inside the GMMU's 49-bit VA of the GPUs NVGRM drives; a window the RM
 * cannot reserve there is refused and counted (nvga_vamap_stats.window_failed), never assumed. */
NVGA_VA_ASSERT(NVGA_VA_BASE + NVGA_VA_WINDOWS * NVGA_VA_WINDOW <= (1ull << 47), "NVGA's windows end below 2^47");
NVGA_VA_ASSERT(NVGA_VA_BASE >= NVGA_VA_WINDOWS * NVGA_VA_WINDOW, "NVGA's windows start above 32 TiB, clear of low VA");

/* Self-test of the callback path without the GPU: a waiter on NVGA's own timeline surface, index 1, then
 * NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE from the CPU. 0 when the callback ran; *ns is the time it took. */
uint32_t nvga_ce_test_callback(struct nvga_rm *rm, uint64_t *ns);

/* ---- P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): WindowServer's legacy blits, inside NVGA's video memory ----
 * A 2D pitch-linear copy (src != 0) or fill (src == 0): `lines` lines of `width_bytes` bytes, the first at byte dst_off
 * of dst (src_off of src), each line dst_pitch (src_pitch) bytes after the one before. src may be dst: an overlapping
 * copy then needs equal pitches and is done as memmove would. A fill writes `fill` as `bpp`-byte pixels (1, 2 or 4;
 * width_bytes a multiple of bpp). Through the copy engine as be_copy does (mode AUTO: when it is up, BAR1 otherwise or
 * when it breaks before writing an overlapping copy; mode BAR1: BAR1 only; mode CE: the copy engine only), and
 * synchronous. 0, NV_ERR_INVALID_ARGUMENT (a memory NVGA does not hold, a range outside it, a bad size), or the RM's
 * status. */
struct nvga_rm_blit {
    uint32_t dst, src;              /* video memory handles of NVGA's table; src 0: a fill                       */
    uint64_t dst_off, src_off;
    uint32_t dst_pitch, src_pitch;
    uint32_t width_bytes, lines;
    uint32_t fill, bpp;
};
uint32_t nvga_rm_blit(struct nvga_rm *rm, const struct nvga_rm_blit *b);

#ifdef __cplusplus
}
#endif

#endif
