/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core presentation (NVGMetal package 4, F3): textures over IOSurface planes whose video memory NVGAccelerator
 * owns, and the write holds that keep readers (WindowServer, a capture, a CPU lock, the display pipe) away from a plane
 * until the GPU finished writing it. Design: metal/docs/05-iosurface-presentacion.md; kernel side:
 * kernel/accel/docs/NVGA-A4-superficies.md (NVGA_SEL_SURF_GRANT, NVGA_SEL_SURF_DIRTY, NVGA_SEL_HOLD).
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
 *    leaves the plane ready. NVGA gives up a hold left open for NVGA_HOLD_OPEN_TIMEOUT_NS (2 s), so a process that dies
 *    never blocks a reader. v2 arms the hold with the physical timeline exported as an fd (NVGA_HOLD_ARM_FD, the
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
 * Bookkeeping reused from the fork's plugin, unchanged (metal/fork-own): nvmtl_fence.h (the surfaces of one command
 * buffer and their planes) and nvmtl_plane_alias.h (which plane geometry the texture header can express).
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
/* NVGA ABI 1.3 (claude/nvga-a4-fork-reuse): the F4 refusal of a hold on WindowServer's plane. Until that header reaches
 * this tree the value is spelled here; an older NVGA never answers it (it says NOT_OWNER, handled too). */
#ifndef NVGA_ST_COMPOSITOR
#define NVGA_ST_COMPOSITOR   0x8000000au
#endif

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
     * before it goes ahead and says so: 0 is NVGA_HOLD_OPEN_TIMEOUT_NS + 500 ms (NVGA gives up an open hold by then). */
    uint64_t reader_timeout_ns;
};
/* The device's kernel side: once, before any IOSurface texture (a second call with other functions is refused, -1).
 * Without it every IOSurface texture is refused ("no NVGAccelerator"). 0, or -1 (no memory). */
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
struct nvg_surface_texture {
    struct nvg_texture *tex;       /* the texture Metal sees (its memory is the plane's VRAM); NULL for a buffer */
    struct nvg_buffer *buf;        /* or the buffer Metal sees (nvg_present_buffer_create); with copy, the plane's memory */
    uint32_t copy;                 /* the copy route (P2): tex is an image of the device's own memory, buf the plane's */
    uint32_t row_texels;           /* copy route: the plane's row in texels (bufferRowLength) */
    VkDeviceMemory memory;
    uint32_t surface, plane;
    uint32_t block;                /* NVGA's name of the plane's video memory when imported (0: not known) */
    uint64_t bytes;                /* bytes_per_row x height */
    int stale;                     /* NVGA answered MOVED: the plane's VRAM is no longer the memory imported */
    void *owner;                   /* struct nvg_surface_plane.owner */
    uint32_t seed;                 /* the plane's seed as of its last grant (read before it) */
    struct nvg_surface_texture *next;   /* the device's list (internal) */
};
/* newTextureWithDescriptor:iosurface:plane:. The exact import first (route P1: the texture IS the plane's video
 * memory); when the driver's image cannot be that memory (row pitch, size) or NVGA refuses the grant, the copy route
 * (P2, doc 05) for this surface only: an image of the device's own memory, filled from the plane before each command
 * buffer that uses it and copied back after each that writes it (two copies a frame: never the default). A texture of
 * the copy route sees CPU writes only through the IOSurface (a lock), not replaceRegion, which the next copy in
 * overwrites. 0, or a VkResult (< 0), or -1 for a refusal (why: both routes' reasons). */
int nvg_present_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                               struct nvg_surface_texture **out, char *why, size_t why_len);
/* The texture goes now; its memory when the GPU is done with everything submitted so far. */
void nvg_present_texture_destroy(struct nvg_device *d, struct nvg_surface_texture *st);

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

/* ---- holds -------------------------------------------------------------------------------------------------------- */
/* Before nvg_cb_commit of the command buffer: grants again every IOSurface plane it uses whose seed moved, opens a hold
 * on and marks DIRTY every plane it wrote, and releases the holds when it completed (or ended in error). nvg_present_attach registers it as the device's
 * commit hook (nvg_dev_commit_hook, slot NVG_EXT_PRESENT), so the frontal's nvg_cmd_commit_hooks runs it for every
 * command buffer. Returns the number of planes held, or -1 (no memory: nothing was opened; the hook then fails the
 * command buffer), or -2 when a refresh was refused (why: the hook fails the command buffer with it; nothing was
 * opened). A refusal of a hold or a DIRTY is counted and logged once per kind (nvg_present_stats), never retried; the
 * frame is still drawn. */
int nvg_present_commit(struct nvg_cmd *c, char *why, size_t why_len);

struct nvg_present_stats {
    uint64_t textures, imports, import_refused;   /* textures and buffers over IOSurface planes */
    uint64_t buffers;              /* of textures: buffers (nvg_present_buffer_create) */
    uint64_t copy_textures;        /* of textures: by the copy route (P2: the exact import was refused) */
    uint64_t copies_in, copies_out;   /* copy route: plane -> image before a commit that uses it, image -> plane after a write */
    uint64_t holds_opened, holds_refused, holds_released, release_refused;
    uint64_t holds_compositor;     /* NVGA_ST_COMPOSITOR (ABI 1.3): WindowServer's plane, held only by it (NVGA F4) */
    uint64_t holds_not_owner;      /* NVGA_ST_NOT_OWNER: a grant that is gone (or, before NVGA ABI 1.3, WindowServer's plane) */
    uint64_t dirty, dirty_refused, moved, overflow_records;
    uint64_t refreshed, refresh_refused;   /* grants again after a CPU write (seed moved) */
    uint64_t reader_waits;         /* planes a commit waited for: another task's write was still out (app -> WindowServer) */
    uint64_t reader_wait_ns;       /* total time those waits took */
    uint64_t reader_timeouts;      /* waits that gave up at reader_timeout_ns (the commit went ahead, logged) */
    uint32_t last_status;          /* the last NVGA status that was not OK */
};
struct nvg_present_stats nvg_present_stats(struct nvg_device *d);
#endif
