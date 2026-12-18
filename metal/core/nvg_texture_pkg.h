/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core textures package, internal: what nvg_texture.c, nvg_texture_blit.c, nvg_sampler.c and nvg_heap.c share.
 * Not for the other packages (they use nvg_texture.h and nvg_texture_ext.h) nor for the frontal. Owner: package
 * "texturas". */
#ifndef NVG_TEXTURE_PKG_H
#define NVG_TEXTURE_PKG_H
#include "../reuse-own/nvmtl_texrc.h"
#include "nvg_device_internal.h"
#include "nvg_texture_ext.h"
#include "nvg_texture_fmt.h"
#include <pthread.h>
#include <stdatomic.h>

/* the set 2 heap belongs to package "argumentos" (nvg_args.h); until its header is in the tree, textures and samplers
 * have no heap index (gpuResourceID 0) and nothing is written to set 2 */
#if defined(__has_include)
#if __has_include("nvg_args.h")
#include "nvg_args.h"
#define NVG_TEX_HAVE_ARGS 1
#endif
#endif

struct tvk {
    PFN_vkCreateImage CreateImage;
    PFN_vkDestroyImage DestroyImage;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements;
    PFN_vkGetDeviceImageMemoryRequirements GetDeviceImageMemoryRequirements;
    PFN_vkBindImageMemory BindImageMemory;
    PFN_vkGetImageSubresourceLayout GetImageSubresourceLayout;
    PFN_vkCreateImageView CreateImageView;
    PFN_vkDestroyImageView DestroyImageView;
    PFN_vkCreateSampler CreateSampler;
    PFN_vkDestroySampler DestroySampler;
    PFN_vkCmdCopyImage CmdCopyImage;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage;
    PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer;
    PFN_vkCmdBlitImage CmdBlitImage;
    PFN_vkCreateBufferView CreateBufferView;
    PFN_vkDestroyBufferView DestroyBufferView;
};

/* optional device features the package depends on, as nvg_device_caps reports them enabled: without one, every
 * function that needs it is refused with the reason, never approximated. */
struct tfeat { int anisotropy, cube_array, mirror_clamp, minmax, storage_ms, bc; };

struct imap_e { nvg_rid rid; VkImage image; VkImageAspectFlags aspect; struct nvg_texture *tex; };
struct samp;
struct linal { uint32_t mtl; uint64_t align; };

/* per device (slot NVG_EXT_TEXTURE) */
struct tdev {
    struct tvk vk;
    struct tfeat feat;
    int drm_modifier;                 /* VK_EXT_image_drm_format_modifier enabled: explicit linear pitches */
    VkDeviceSize granularity;         /* bufferImageGranularity */
    pthread_mutex_t mu;               /* leaf lock: image map, samplers, attachment views, linear alignments */
    struct imap_e *map; size_t mcap, mused;
    struct samp *samplers;
    struct linal *lin; size_t nlin, caplin;
    pthread_mutex_t xmu;              /* CPU copies through the GPU (replace / read of optimal textures) */
    uint64_t async_uploads;           /* M28: replaceRegion copies committed without waiting */
    struct nvg_buffer *aring[4];      /* M28: staging slots of those copies (one resource id each, reused) */
    struct nvg_cb *aring_cb[4];       /* the copy still reading each slot (NULL: free) */
    uint32_t aring_next;
    struct aring_job {                /* what each slot's copy writes: made again if a device loss dropped it (B5) */
        _Atomic(struct nvg_texture *) t;   /* NULL once the texture is released */
        uint32_t mip, slice, o[3], s[3];
        uint64_t row, rows;
    } ajob[4];
    struct nvg_cq *cq;
    struct nvg_cq *pcq;               /* the pager's copies (pmu) */
    struct nvg_buffer *stage;         /* their staging buffer (Shared), grown by powers of two */
    atomic_int hooked;                /* the argument hook is registered */
    /* the VRAM pager (nvg_texture_pager.c): textures it may move, the pager's own serial lock, and the wait of a pin
     * that meets a move in progress */
    struct nvg_texture *mv_head;      /* td->mu */
    pthread_mutex_t pmu;
    pthread_cond_t mvcv;              /* td->mu */
    int pager_on;
    _Atomic uint64_t pg_moves, pg_bytes, pg_refused, pg_failed;   /* statistics */
    /* the recycle cache (reuse-own/nvmtl_texrc.h): dead images of a recurring shape keep their own memory, td->mu */
    int rc_on;
    nvmtl_texrc_state rc;
    struct nvg_texture *all;          /* td->mu: every texture (B5) */
};
extern const struct nvg_args_hook nvg_tex_args_hook;

struct att { uint32_t mip, layer, layers; VkImageView view; };

/* per texture (struct nvg_texture.package) */
struct tpkg {
    struct nvg_texfmt fmt;            /* of this texture's pixel format (a view's own) */
    VkImageUsageFlags usage;          /* the image's */
    VkImageView storage;              /* identity view for storage, or the main view, or VK_NULL_HANDLE */
    int storage_own;                  /* storage is a view of its own (the main one has a swizzle, or several levels) */
    VkImageView *slv; uint32_t nslv;  /* the storage views of levels 1..nslv (owned): heap indices heap_index + 1.. */
    uint32_t base_mip, base_layer;    /* where this texture starts in its root's image (views) */
    struct nvg_texture *root;         /* the texture that owns the image (itself when not a view) */
    atomic_int refs;                  /* 1 + the views made of it */
    int linear;                       /* linear tiling */
    uint64_t row_pitch, array_pitch, depth_pitch;   /* linear: the driver's layout */
    void *cpu;                        /* linear: CPU address of texel (0, 0) or NULL */
    uint32_t heap_index;              /* set 2 heap index (gpuResourceID), 0 = none */
    VkBufferView bview;               /* MTLTextureTypeTextureBuffer: the texel buffer view (no image, no memory of its own) */
    uint64_t bytes;                   /* memory the image takes */
    uint8_t *y422;                    /* GBGR422/BGRG422: the packed bytes the app wrote (rows of nvg_y422_row, all slices) */
    struct att *att; size_t natt, capatt;
    void (*on_release)(struct nvg_device *, void *);   /* a heap's range, given back once the GPU is done */
    void *on_release_arg;
    /* the pager (roots only) */
    int movable;                      /* own memory, optimal tiling, one sample, colour: the pager may move it */
    int rc_ok;                        /* made recyclable: rc_key, and the image and memory it was made with */
    nvmtl_texrc_key rc_key;
    VkImage rc_img;
    uint64_t rc_mem;
    _Atomic int vram;                         /* its memory is device-local */
    _Atomic int pins;                 /* command buffers that hold this image's handles (nvg_tex_pin) */
    _Atomic int moving;               /* a move is in progress: pins wait for it */
    _Atomic uint64_t last_use;        /* nvg_pq_committed + 1 at the latest pin */
    struct nvg_texture *mv_prev, *mv_next;   /* td->mu: the list of movable textures */
    int mv_on;
    /* B5 (device rebuild): how it was made, to make its Vulkan objects again in place */
    int rb_kind;                      /* 1 root (own memory or on memory), 2 view, 3 texel buffer */
    uint64_t rb_mem, rb_off, rb_row;  /* root: memory key and offset, linear row bytes */
    uint32_t rb_ht;                   /* root: external handle types */
    uint32_t rb_type, rb_mip, rb_mips, rb_layer, rb_layers, rb_swz;   /* make_views' arguments */
    const struct nvg_buffer *rb_buf; uint64_t rb_boff, rb_range;      /* texel buffer */
    int rb_pending;                   /* its memory is an import: its owner makes it again (nvg_tex_rebind) */
    struct nvg_texture *tnext, *tprev;   /* td->mu: tdev.all */
};
static inline struct tpkg *tpkg(const struct nvg_texture *t) { return (struct tpkg *)t->package; }
/* internal blit option: a buffer copy into a GBGR422/BGRG422 image of RGBA8 samples the package made (nvg_y422.h); an
 * app's blit of the packed bytes is refused */
#define NVG_BLIT_Y422_SAMPLES 0x40000000u

struct tdev *nvg_tex_dev(struct nvg_device *d);   /* NULL: no memory, or the driver lacks an image entry point */
struct tfeat nvg_tex_features(struct nvg_device *d);

/* A texture on memory (own == 0) or with its own (own == 1: memory, offset ignored). limit: the bytes available at
 * offset (0 = not checked). */
int nvg_tex_new(struct nvg_device *d, const struct nvg_texture_desc *desc, int own, VkDeviceMemory memory, uint64_t offset,
                uint64_t limit, uint64_t row_bytes, VkExternalMemoryHandleTypeFlags handle_types, struct nvg_texture **out,
                char *why, size_t why_len);
void nvg_tex_on_release(struct nvg_texture *t, void (*fn)(struct nvg_device *, void *), void *arg);
/* B5: a texture on an import its owner made again on the rebuilt device: its image and views on the new memory */
int nvg_tex_rebind(struct nvg_device *d, struct nvg_texture *t, VkDeviceMemory memory);

/* ---- pins and the pager (nvg_texture_pager.c) ---------------------------------------------------------------------- */
struct nvg_cmd;
/* The command buffer of c keeps t's handles (image, views, descriptor slot) valid until it completes: call before
 * reading any of them. A failure to pin fails the command buffer. Cheap and idempotent per command buffer. */
void nvg_tex_pin(struct nvg_cmd *c, struct nvg_texture *t);
/* The same for a resource id (useResource); ids that are not movable textures are ignored. */
void nvg_tex_pin_rid(struct nvg_cmd *c, nvg_rid rid);
/* Registration of a movable root texture, and its removal (before its last reference goes). */
void nvg_tex_pager_add(struct nvg_device *d, struct tdev *td, struct nvg_texture *t);
void nvg_tex_pager_remove(struct tdev *td, struct nvg_texture *t);
/* Drops one reference of a root (pager and pins use it). */
void nvg_tex_unref(struct nvg_device *d, struct nvg_texture *t);
/* Makes the pager hook of the device when NVG_PAGER=1 (called once, when the device's texture state is made). */
void nvg_tex_pager_init(struct nvg_device *d, struct tdev *td);

/* aspect for copies of the texture's format: color, depth, stencil, or both */
VkImageAspectFlags nvg_tex_aspect(const struct nvg_texture *t);
/* this texture's mip / slice in its root's image */
static inline uint32_t nvg_tex_mip(const struct nvg_texture *t, uint32_t mip) { return tpkg(t)->base_mip + mip; }
static inline uint32_t nvg_tex_layer(const struct nvg_texture *t, uint32_t slice)
{
    return t->desc.type == NVG_TEX_3D ? 0 : tpkg(t)->base_layer + slice;
}
/* the size of a mip level in texels */
static inline uint32_t nvg_tex_dim(uint32_t base, uint32_t mip) { uint32_t v = mip < 32 ? base >> mip : 0; return v ? v : 1; }
#endif
