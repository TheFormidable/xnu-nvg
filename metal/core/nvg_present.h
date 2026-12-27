/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core presentation (NVGMetal package 4, F3): textures over IOSurface planes whose video memory NVGAccelerator
 * owns, and the write holds that keep readers (WindowServer, a capture, a CPU lock, the display pipe) away from a plane
 * until the GPU finished writing it. Design: 2508c38b:docs/historico/diseno/05-iosurface-presentacion.md; kernel side:
 * 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md (NVGA_SEL_SURF_GRANT, NVGA_SEL_SURF_DIRTY, NVGA_SEL_HOLD).
 *
 *  - VRAM only through NVGA. A texture over IOSurface plane p is a LINEAR image placed on the plane's own video
 *    memory, imported with VkImportMemoryFdInfoKHR (OPAQUE_FD) from the descriptor the kernel side gives
 *    (struct nvg_present_kernel.vram_fd: in NVGMetal the runtime's surface token, granted by NVGA). No private image and
 *    no copy (doc 05 route P1). NVGA reads each plane's geometry from the IOSurface itself; only the plane index and
 *    its byte count travel. A plane NVGMetal cannot express exactly (row pitch, block size, overlapping planes) is
 *    refused with the reason, never guessed (the copy routes P2/P0 of doc 05 do not exist yet).
 *  - Holds, v1 (no unmeasured piece): when a command buffer that wrote IOSurface planes commits, one NVGA hold per
 *    written plane is OPENed and the plane is marked DIRTY (the VRAM is the newest copy) before the submission; when
 *    the GPU finished (the queue's completion thread, woken by the timeline, not polled) each hold is CANCELled, which
 *    leaves the plane ready. Uncertain GPU errors retain holds; expiry does not prove completion. v2 arms the hold with the physical timeline exported as an fd (NVGA_HOLD_ARM_FD, the
 *    device is made with NVG_DEV_EXPORTABLE_TIMELINE) once the first K1 with NVGMetal measured which object the ICD
 *    exports for a timeline; until then nothing here depends on it.
 *  - Which planes a command buffer wrote: every live IOSurface texture its own hazard tracker saw written
 *    (nvg_hz_written). A command buffer that only reads a surface asks the kernel nothing, unless the CPU wrote it.
 *  - Readers in another process (an app's drawable that WindowServer samples, or the other way round): at commit, every
 *    IOSurface plane the command buffer uses on which this device has no hold of its own is asked of NVGA
 *    (NVGA_SEL_SURF_STATE); while it is not ready (another task's write hold is out, or a CPU lock is writing) the
 *    commit waits, with a growing pause, up to struct nvg_present_kernel.reader_timeout_ns. v1 does this on the CPU of the
 *    committing thread; v2 (holds armed with the writer's timeline) lets NVGA and the display wait instead.
 *  - CPU writes (NVGA-A4-superficies.md §9.3): NVGA does not hear of them; the next grant uploads them. So at commit,
 *    before anything else, every IOSurface plane the command buffer reads or writes whose seed (IOSurfaceGetSeed)
 *    moved since its last grant is granted again (struct nvg_present_kernel.refresh). A refused refresh fails the
 *    command buffer with the reason: it would read old pixels.
 *
 * Independent bookkeeping lives in nvg_present_records.h (surfaces used by one command buffer) and
 * nvg_surface_rules.h (plane geometry and safe texture extents). The production path includes neither the comparison
 * headers under metal/reuse-own nor its presentation queue.
 *
 * Thread safety: any thread; the per-device state has its own lock, taken after d->mu never (it is a leaf). */
#ifndef NVG_PRESENT_H
#define NVG_PRESENT_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_device.h"
#include "nvg_texture.h"
#include "../../kernel/accel/include/nvga_abi.h"
/* ---- the kernel side, as the frontal reaches it ----------------------------------------------------------------------
 * NVGMetal: NVGAccelerator's NVGA_UC_CONTROL user client (IOKit) and the runtime's surface token. Host tests: a double
 * that keeps the NVGA rules it needs and exports real memory of the test device. Every function returns 0 when the
 * request reached the kernel (its answer is in the record's status), else a positive errno. */
struct nvg_present_kernel {
    void *ctx;
    /* A descriptor whose OPAQUE_FD import is plane `plane` of IOSurface `surface`: `bytes` of video memory (the plane's
     * bytes, or more when the driver's image needs more: NVG_PRESENT_GRANT_ALIGN), imported as an
     * allocation of `alloc_size` bytes of memory type `memory_type` (what nvg_present computed from the image's
     * requirements). *fd belongs to the importer: the driver takes it on success, vram_fd_close on failure. */
    int (*vram_fd)(void *ctx, uint32_t surface, uint32_t plane, uint64_t bytes, uint64_t alloc_size, uint32_t memory_type,
                   int *fd);
    void (*vram_fd_close)(void *ctx, int fd);
    int (*surf_state)(void *ctx, struct nvga_surf_state *s);    /* NVGA_SEL_SURF_STATE */
    int (*surf_dirty)(void *ctx, struct nvga_surf_share *r);    /* NVGA_SEL_SURF_DIRTY */
    int (*hold)(void *ctx, struct nvga_hold_req *r);            /* NVGA_SEL_HOLD */
    /* The plane's seed now (IOSurfaceGetSeed of struct nvg_surface_plane.owner): 0, or an errno. */
    int (*seed)(void *ctx, void *owner, uint32_t *seed);
    /* The grant again, for a plane whose seed moved: the kernel brings its video memory up to date with the CPU's
     * writes first. *status NVGA's answer, *block the video memory's name (another one: the plane moved). In NVGMetal
     * the runtime's nvg_surface_refresh_v1 (SURF_VRAM on the client the import granted to). */
    int (*refresh)(void *ctx, uint32_t surface, uint32_t plane, uint64_t bytes, uint32_t *status, uint32_t *block);
    void (*log)(void *ctx, const char *line);                  /* optional: one line per kind of refusal */
    /* How long a command buffer waits, at commit, for another task's writes to a plane it uses (SURF_STATE not ready)
     * before it reads the plane as it is: 0 is NVGA_HOLD_OPEN_TIMEOUT_NS + 500 ms. */
    uint64_t reader_timeout_ns;
    /* The CPU side of the IOSurface, for route P3 (a private image synchronised by the CPU, no NVGA): lock plane
     * `plane` of owner (kIOSurfaceLockReadOnly when !write), its base address; cpu_end unlocks it and says the seed the
     * unlock left (a write lock moves it). Both 0, or an errno. surface_retain/release keep owner (the IOSurfaceRef)
     * alive for a copy-out that outlives the texture; either may be NULL when the owner needs no keeping. */
    int (*cpu_begin)(void *ctx, void *owner, uint32_t plane, int write, void **base);
    int (*cpu_end)(void *ctx, void *owner, uint32_t plane, int write, uint32_t *seed);
    void (*surface_retain)(void *ctx, void *owner);
    void (*surface_release)(void *ctx, void *owner);
    /* NVGA_SEL_SURF_STATES: the n (1 to NVGA_SURF_STATES_MAX) records in one call. 0, or an errno: the caller then asks
     * surf_state one plane at a time. NULL: always one at a time. */
    int (*surf_states)(void *ctx, struct nvga_surf_state *s, uint32_t n);
    /* The IOSurface is named by a command buffer that was committed (use), and that command buffer is over (unuse, on the
     * completion thread): in use meanwhile, as a Mac's GPU driver keeps it, so a decoder's or a layer's pool does not hand
     * the surface out again while the GPU still reads or writes it. use also keeps owner alive. Both or neither. */
    void (*surface_use)(void *ctx, void *owner);
    void (*surface_unuse)(void *ctx, void *owner);
};
/* The device's kernel side: once, before any IOSurface texture (a second call with other functions is refused, -1).
 * Either all of NVGA's functions (vram_fd ... refresh: routes P1, P2 and P3) or none of them (vram_fd NULL: only P3, the
 * CPU route, which needs seed, cpu_begin and cpu_end). Without it every IOSurface texture is refused. 0, or -1 (no
 * memory, or a kernel side that is neither). */
int nvg_present_attach(struct nvg_device *d, const struct nvg_present_kernel *k);

/* ---- one IOSurface plane, as IOSurface's getters describe it ---------------------------------------------------------
 * offset: the plane's byte offset in the surface's allocation (IOSurfaceGetBaseAddressOfPlane - base; for a surface
 * of one plane, 0); alloc: IOSurfaceGetAllocSize. element_w/h: the pixels one element covers. */
struct nvg_surface_plane {
    void *owner;                   /* the IOSurface (IOSurfaceRef in NVGMetal), for struct nvg_present_kernel.seed; the
                                    * texture's owner keeps it alive as long as the texture */
    uint32_t surface;              /* IOSurfaceID */
    uint32_t plane, planes;        /* index, and IOSurfaceGetPlaneCount (0 for a surface without planes = 1) */
    uint32_t width, height, bytes_per_row, bytes_per_element, element_w, element_h;
    uint64_t offset, alloc;
    /* the other plane of a two-plane surface (checked together: a surface is in VRAM as a whole) */
    uint32_t other_width, other_height, other_bytes_per_row, other_bytes_per_element;
    uint64_t other_offset;
    uint32_t no_cpu;               /* V9: IOSurfaceGetBaseAddress is NULL, the process has no CPU mapping of the surface (a
                                    * protected IOSurface, DRM video): only its video memory can carry it (exact or copy
                                    * route); offset/other_offset are unknown then and NVGA's grant checks the planes */
};
/* Whether a texture of this descriptor can live in the plane's video memory, by the same rules the texture header
 * and NVGA apply: 0, or -1 with the reason (NVGMetal returns it as the NSError). */
int nvg_present_check(const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, char *why, size_t why_len);

/* A grant asks NVGA for the larger of the plane's bytes (bytes_per_row x height) and the driver's LINEAR image size,
 * rounded up to this; NVGA grants at least that. A plane whose video memory an earlier grant made smaller than the
 * image needs is refused before the import ("alloc X vs granted Y"). */
#define NVG_PRESENT_GRANT_ALIGN 4096ull   /* a page: NVGA rounds its own reservation (64 KiB); asking 64 KiB for a small plane
                                            * exceeded NVGA's 2x limit (23rd K1, status 0x80000002) */

/* ---- import of an opaque fd (the part a host can prove) ----------------------------------------------------------
 * VkImportMemoryFdInfoKHR(OPAQUE_FD) of `size` bytes of `memory_type`: 0, or a VkResult. The driver owns fd on success
 * only. */
int nvg_present_import_fd(struct nvg_device *d, int fd, uint64_t size, uint32_t memory_type, VkDeviceMemory *out);
/* The allocation size and memory type an IOSurface texture of this descriptor and row pitch imports (the LINEAR
 * image's requirements with OPAQUE_FD external memory; the device-local type with the lowest index). 0, or -1 (why). */
int nvg_present_import_shape(struct nvg_device *d, const struct nvg_texture_desc *desc, uint32_t row_bytes,
                             uint64_t *alloc_size, uint32_t *memory_type, char *why, size_t why_len);

/* The texture creation the textures package provides (nvg_texture.c, declared in its nvg_texture_ext.h:
 * nvg_texture_create_on_memory with external handle types). nvg_present.c has a weak definition that refuses, so
 * presentation links before that package is merged; nvg_texture.c's replaces it, and host tests give their own. */
int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc, VkDeviceMemory memory,
                                    uint64_t offset, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types,
                                    struct nvg_texture **out, char *why, size_t why_len);

/* ---- IOSurface textures ------------------------------------------------------------------------------------------- */
struct nvg_nocopy;
struct nvg_surface_texture {
    struct nvg_texture *tex;       /* the texture Metal sees (its memory is the plane's VRAM); NULL for a buffer */
    struct nvg_buffer *buf;        /* or the buffer Metal sees (nvg_present_buffer_create); with copy, the plane's memory */
    VkDeviceMemory memory;
    uint32_t surface, plane;
    uint32_t block;                /* NVGA's name of the plane's video memory when imported (0: not known) */
    uint64_t bytes;                /* bytes_per_row x height */
    int stale;                     /* NVGA answered MOVED: the plane's VRAM is no longer the memory imported */
    void *owner;                   /* struct nvg_surface_plane.owner */
    uint32_t seed;                 /* the plane's seed as of its last grant (read before it) */
    struct nvg_surface_texture *next;   /* the device's list (internal) */
    int *mem_refs;                 /* exact textures of one plane in this process share its import: the last frees it */
    uint64_t alloc;                /* P1: bytes of the imported memory (an idle import serves an image that fits in it) */
    /* route P3 (a private image the CPU keeps in step with the plane; nothing here is NVGA's) */
    uint32_t cpu;                  /* 1: this is a P3 image; tex only, no memory of the plane */
    uint32_t users;                /* P3: textures (and copy-outs in flight) on the image; 0 = cached, idle */
    uint32_t synced;               /* P3: the image has the plane's bytes as of seed */
    uint32_t gen, gen_known;       /* P3: NVGA's write generation the image is in step with (ABI 1.5; audit 14-dic) */
    uint32_t outs_inflight;        /* P3: this process's copies out not yet completed (their own writes move gen) */
    uint32_t row_bytes, width, height, bpe;   /* P3: the plane's row, the image's size in texels, bytes a texel */
    uint64_t idle_ns;              /* P3: when the last user went (the cache drops it after NVG_PRESENT_P3_KEEP_NS) */
    /* P3 without CPU copies: the plane's own pages imported as a buffer (VK_EXT_external_memory_host), so the GPU
     * copies between them and the image itself. hstate 0 not tried, 1 imported (hbase is where), -1 refused (staging) */
    struct nvg_buffer *hbuf;
    struct nvg_nocopy *hnc;
    void *hbase;
    uint64_t hoff;                 /* the plane's first byte in hbuf */
    int hstate;
    uint32_t mtype;                /* P1 texture: the memory type of its import (B5: imported again on a rebuilt device) */
    VkDeviceMemory rb_old;         /* B5: the lost device's import, between detach and attach */
    VkDeviceMemory rb_new_of;      /* B5, during attach: the old import this entry's new one replaces (shared imports) */
};
/* newTextureWithDescriptor:iosurface:plane:. Three routes, each only for a plane the one before refused, so a window's
 * texture is never nil for a reason of the plane's geometry or NVGA's grants (the reference driver's rule too: SkyLight aborts on
 * nil):
 *   P1  the exact import: the texture IS the plane's video memory (NVGA grant, holds, zero copies);
 *   P2  an image of the device's own memory plus the plane imported as a buffer: copied in before each command buffer
 *       that uses it and out after each that writes it (needs NVGA's grant too, so it fails where P1 failed for NVGA);
 *   P3  an image of the device's own memory that the CPU keeps in step: when the plane's seed moved since its last
 *       upload, the plane's bytes are copied in before the command buffer that uses it; after a command buffer that
 *       wrote it completes, its pixels are copied to the plane under IOSurfaceLock (the surface's own lock order for
 *       other processes) and the seed that unlock left is taken as already synchronised. One image per (surface, plane,
 *       descriptor), shared by every texture of it and kept NVG_PRESENT_P3_KEEP_NS after the last (CoreAnimation wraps
 *       the same surfaces every frame). Refused only for no memory, or a format or descriptor no 2D plane texture has.
 *       When the driver can import the plane's pages (VK_EXT_external_memory_host) the GPU copies straight between them
 *       and the image: no staging and no CPU copy; the copy out keeps the write lock from the commit to the completion.
 *       NVG_P3_DIRECT=0 keeps the CPU copies.
 * A texture of P2/P3 sees CPU writes only through the IOSurface (a lock or its seed), not replaceRegion, which the next
 * copy in overwrites. 0, or a VkResult (< 0), or -1 for a refusal (why: every route's reason). */
int nvg_present_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                               struct nvg_surface_texture **out, char *why, size_t why_len);
/* The texture goes now; its memory when the GPU is done with everything submitted so far. */
void nvg_present_texture_destroy(struct nvg_device *d, struct nvg_surface_texture *st);
/* the reference driver's import cache (nvmtl_import_cache.h): an image nobody holds is kept 2 s, at most 128 of them and 64 MiB of them
 * (the oldest go first; an image larger than that is not kept). The IOSurface is retained while its image lives, so its id
 * cannot be recycled under the cache: the reference driver's cookie has nothing to detect here. */
#define NVG_PRESENT_P3_KEEP_NS  2000000000ull
#define NVG_PRESENT_P3_KEEP_MAX 128u
/* P1: an import whose last texture went is kept, with its IOSurface retained, for the next texture of the same plane
 * (the reference driver's nvmtl_import_cache.h: CoreAnimation wraps the same few surfaces in a new texture every frame) */
#define NVG_PRESENT_P1_KEEP_NS  2000000000ull
#define NVG_PRESENT_P1_KEEP_MAX 32u
/* Work to do once the copy-outs of cmd's command buffer are done (route P3 writes the plane's pages after the GPU):
 * fn(ctx) runs on the completion thread after them, or at completion when the command buffer has none. Use it for
 * presentDrawable of a texture whose st->cpu is set, so WindowServer is told about pixels that are in the plane. Call it
 * before the command buffer is committed. 0, or -1 (no memory). */
int nvg_present_after_out(struct nvg_cmd *c, void (*fn)(void *), void *ctx);
/* How many route P3 copy-outs cmd's command buffer has (known once the commit hooks ran): when it has any, a signal
 * another process waits on (an Apple shared event) must go after them too, or the other process reads the plane's
 * pages before the pixels are in them (audit 14-dic: the shared-event bridge fired at GPU completion). */
size_t nvg_present_cpu_outs(struct nvg_cmd *c);

/* ---- IOSurface buffers ------------------------------------------------------------------------------------------
 * -newBufferWithIOSurface: (SkyLight's PolyDeviceBlitBuffer::EnsureBuffer, F4): an MTLBuffer on the plane's video
 * memory, by the same grant and import as an IOSurface texture (OPAQUE_FD, NVGA SURF_GRANT) and with the same holds,
 * DIRTY, CPU-write refresh and cross-process reader wait (the buffer is in the device's list like a texture; the
 * command buffer's tracker says whether it was written or read). Only a surface of one plane: NVGA keeps each plane's
 * video memory apart, so a buffer across planes is not one import (refused, why). length is bytes_per_row x height,
 * the bytes NVGA brings up to date both ways (page-on/off copy exactly those); IOSurfaceGetAllocSize may be larger by
 * its page rounding, and those tail bytes are not in the buffer. contents: the CPU address the frontal gives
 * (IOSurfaceGetBaseAddress: Metal's rule, the CPU sees GPU writes after an IOSurface lock), stored as the buffer's
 * contents, Shared storage. Destroy with nvg_present_texture_destroy. 0, a VkResult (< 0), or -1 (why). */
int nvg_present_buffer_create(struct nvg_device *d, const struct nvg_surface_plane *p, void *contents,
                              struct nvg_surface_texture **out, char *why, size_t why_len);
/* For an owner that destroys the buffer itself (NVGMetal's NVGMTLBuffer, whose dealloc calls nvg_buffer_destroy):
 * takes st out of the device's list and frees the imported memory once the GPU is done; st->buf is left to the owner,
 * who destroys it right after. st is freed. */
void nvg_present_buffer_forget(struct nvg_device *d, struct nvg_surface_texture *st);
/* A texture over a buffer the driver cannot alias (row pitch or offset): a private image kept in step with the buffer's
 * rows by GPU copies at each commit that uses it (in before, back after a write). Needs presentation
 * attached. 0, a VkResult (< 0) or -1 (why). The buffer must outlive the view. */
struct nvg_buffer_view;
int nvg_present_buffer_view_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_buffer *buf,
                                   uint64_t off, uint32_t bytes_per_row, struct nvg_buffer_view **out, char *why, size_t why_len);
struct nvg_texture *nvg_present_buffer_view_texture(struct nvg_buffer_view *v);
void nvg_present_buffer_view_destroy(struct nvg_device *d, struct nvg_buffer_view *v);
/* A texture whose samples the CPU makes from an IOSurface plane (GBGR422/BGRG422 on '2vuy'/'yuvs', nvg_y422.h): before
 * each command buffer that uses tex is committed, refresh(arg) runs on the committing thread (it compares the surface's
 * seed and, when it moved, replaces tex's bytes). 0, or -1 (why). */
struct nvg_cpu_source;
int nvg_present_cpu_source_add(struct nvg_device *d, struct nvg_texture *tex, void (*refresh)(void *), void *arg,
                               struct nvg_cpu_source **out, char *why, size_t why_len);
void nvg_present_cpu_source_remove(struct nvg_device *d, struct nvg_cpu_source *s);

/* ---- holds -------------------------------------------------------------------------------------------------------- */
/* Before nvg_cb_commit of the command buffer: grants again every IOSurface plane it uses whose seed moved, opens a hold
 * on and marks DIRTY every plane it wrote, and releases the holds when it completed (or ended in error). nvg_present_attach registers it as the device's
 * commit hook (nvg_dev_commit_hook, slot NVG_EXT_PRESENT), so the frontal's nvg_cmd_commit_hooks runs it for every
 * command buffer. Returns the number of planes held, or -1 (no memory: nothing was opened; the hook then fails the
 * command buffer), or -2 when a refresh was refused (why: the hook fails the command buffer with it; nothing was
 * opened). A refused hold or DIRTY fails the command buffer before submission; a foreign writer that outlives the wait does not. */
int nvg_present_commit(struct nvg_cmd *c, char *why, size_t why_len);

struct nvg_present_stats {
    uint64_t textures, imports, import_refused;   /* textures and buffers over IOSurface planes */
    uint64_t buffers;              /* of textures: buffers (nvg_present_buffer_create) */
    uint64_t copies_in, copies_out;   /* buffer views: buffer -> image before a commit that uses it, image -> buffer after a write */
    uint64_t cpu_textures;         /* of textures: P3 images made (a shared one counts once) */
    uint64_t cpu_shared;           /* P3 textures that found their image (live or cached) instead of making one */
    uint64_t cpu_uploads, cpu_upload_bytes;   /* P3: the plane's bytes copied into the image */
    uint64_t cpu_outs, cpu_out_bytes;         /* P3: the image's pixels copied to the plane's pages */
    uint64_t cpu_evicted;          /* P3: idle images the cache let go of (age, count or bytes) */
    uint64_t cpu_out_failed;       /* P3: a copy-out that could not lock the surface or whose command buffer failed */
    uint64_t cpu_direct_in, cpu_direct_out;   /* P3 copies (of cpu_uploads / cpu_outs) the GPU made from or to the plane's own pages */
    uint64_t cpu_direct_refused;   /* P3 images whose pages could not be imported: their copies go through the CPU */
    uint64_t holds_opened, holds_refused, holds_released, release_refused;
    uint64_t holds_compositor;     /* NVGA_ST_COMPOSITOR (ABI 1.3): WindowServer's plane, held only by it (NVGA F4) */
    uint64_t holds_not_owner;      /* NVGA_ST_NOT_OWNER: a grant that is gone (or, before NVGA ABI 1.3, WindowServer's plane) */
    uint64_t dirty, dirty_refused, moved, overflow_records;
    uint64_t refreshed, refresh_refused;   /* grants again after a CPU write (seed moved) */
    uint64_t reader_waits;         /* planes a commit waited for: another task's write was still out (app -> WindowServer) */
    uint64_t reader_wait_ns;       /* total time those waits took */
    uint64_t reader_timeouts;      /* waits that expired at reader_timeout_ns (read as it was) */
    uint64_t alias_barriers;       /* barriers between two textures of one IOSurface plane (a write of this device still out) */
    uint32_t last_status;          /* the last NVGA status that was not OK */
};
struct nvg_present_stats nvg_present_stats(struct nvg_device *d);
#endif
