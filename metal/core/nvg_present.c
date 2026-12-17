/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core presentation (nvg_present.h): IOSurface textures over NVGA's video memory and the write holds. */
#define _POSIX_C_SOURCE 200809L
#include "nvg_present.h"
#include "nvg_live.h"
#include "nvg_device_internal.h"
#include "nvg_present_records.h"
#include "nvg_surface_rules.h"
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name);

/* ---- the device's presentation state (slot NVG_EXT_PRESENT) ------------------------------------------------------- */
struct present_dev {
    atomic_int refs;                   /* the device, and every command buffer whose holds are still out */
    pthread_mutex_t mu;                /* everything below */
    int attached;                      /* a kernel side is attached (NVGA's, or only the CPU's for route P3) */
    int full;                          /* ... and it has NVGA's functions: routes P1 and P2 are possible */
    struct nvg_present_kernel k;
    struct nvg_surface_texture *list;
    struct idle_import *idle;          /* P1 imports no texture holds now, newest first */
    int closing;                       /* the device is going: nothing more is kept idle */
    struct { uint32_t surface, plane; } stuck[16];   /* planes whose writer outlived the wait (wait_foreign_writers) */
    uint32_t nstuck;
    struct nvg_present_stats st;
    uint32_t logged;                   /* kinds of refusal already logged (one line each) */
    struct own_hold { uint32_t surface, plane, n; } *own;   /* this device's holds still out, by plane */
    size_t nown, capown;
    struct nvg_cq *cq;                 /* the copy route's command buffers (copies in), made at the first one */
    struct nvg_buffer_view *views;     /* textures over a buffer by the copy route (nvg_present_buffer_view_create) */
    struct nvg_cpu_source *cpu_sources;   /* textures the CPU fills from an IOSurface before each use (nvg_present_cpu_source_add) */
    atomic_int rb_hooked;              /* B5 hooks registered */
};
struct nvg_cpu_source {
    struct nvg_texture *tex;           /* not owned */
    void (*refresh)(void *);
    void *arg;
    struct nvg_cpu_source *next;
};
/* A texture over a buffer whose rows the driver cannot alias (row pitch other than its 128 B, or memory offset it cannot
 * bind: K1 0648, 159 refusals in WindowServer of pitch 32/64/192/1984): the image is the device's own and the buffer's
 * rows are copied in before each command buffer that uses it, and back at its end when it wrote it (as route P2). */
struct nvg_buffer_view {
    struct nvg_texture *tex;
    struct nvg_buffer *buf;            /* the app's buffer (not owned: the texture keeps it alive) */
    uint64_t off;
    uint32_t row_texels;
    struct nvg_buffer_view *next;
};

/* An imported plane between two textures of it. Its surface stays retained, so the id cannot name another one. */
struct idle_import {
    VkDeviceMemory memory;
    uint32_t surface, plane, block, seed;
    uint64_t bytes, alloc, idle_ns;
    void *owner;
    int stale;
    struct idle_import *next;
};

/* this device's own holds on a plane (under pd->mu): a reader never waits for itself, its queue orders its writes */
static uint64_t now_ns(void);
struct present_dev;
static void p3_free_all(struct nvg_device *d, struct present_dev *pd);
static void st_destroy_now(struct nvg_device *d, struct nvg_surface_texture *st);
static void p3_trim(struct nvg_device *d, struct present_dev *pd);
static void idle_trim(struct nvg_device *d, struct present_dev *pd, int force);
static void free_memory(struct nvg_device *d, void *arg);
static uint32_t *own_slot(struct present_dev *pd, uint32_t surface, uint32_t plane, int make)
{
    for (size_t i = 0; i < pd->nown; i++)
        if (pd->own[i].surface == surface && pd->own[i].plane == plane) return &pd->own[i].n;
    if (!make || nvg_grow((void **)&pd->own, &pd->capown, pd->nown + 1, sizeof *pd->own)) return NULL;
    pd->own[pd->nown] = (struct own_hold){ surface, plane, 0 };
    return &pd->own[pd->nown++].n;
}

/* the resource id the command buffer's tracker knows the texture or buffer by */
static nvg_rid rid_of(const struct nvg_surface_texture *st) { return st->tex ? st->tex->rid : st->buf->rid; }

static void pd_unref(struct present_dev *pd)
{
    if (atomic_fetch_sub(&pd->refs, 1) != 1) return;
    free(pd->own);
    pthread_mutex_destroy(&pd->mu);
    free(pd);
}
static void *pd_make(struct nvg_device *d)
{
    (void)d;
    struct present_dev *pd = calloc(1, sizeof *pd);
    if (!pd) return NULL;
    atomic_init(&pd->refs, 1);
    pthread_mutex_init(&pd->mu, NULL);
    return pd;
}
static void pd_destroy(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    /* textures the frontal never destroyed: their images and memory go with the device (the GPU is idle) */
    pthread_mutex_lock(&pd->mu);
    pd->closing = 1;
    pthread_mutex_unlock(&pd->mu);
    p3_free_all(d, pd);
    while (pd->list) st_destroy_now(d, pd->list);
    while (pd->views) { struct nvg_buffer_view *v = pd->views; pd->views = v->next; nvg_texture_destroy(d, v->tex); free(v); }
    while (pd->cpu_sources) { struct nvg_cpu_source *c = pd->cpu_sources; pd->cpu_sources = c->next; free(c); }
    idle_trim(d, pd, 1);
    if (pd->cq) nvg_cq_destroy(pd->cq);
    pd_unref(pd);
}
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n);
static void rb_detach(struct nvg_device *d, void *p);
static int rb_attach(struct nvg_device *d, void *p);
static struct present_dev *pd_of(struct nvg_device *d, int make)
{
    struct present_dev *pd = nvg_dev_ext(d, NVG_EXT_PRESENT, make ? pd_make : NULL, pd_destroy);
    /* B5 hooks once (not in pd_make: nvg_dev_ext holds d->mu, which nvg_dev_ext_rebuild takes) */
    if (pd && !atomic_load(&pd->rb_hooked) && !atomic_exchange(&pd->rb_hooked, 1)) nvg_dev_ext_rebuild(d, NVG_EXT_PRESENT, rb_can, rb_detach, rb_attach);
    return pd;
}

enum { LOG_IMPORT = 1, LOG_OPEN = 2, LOG_DIRTY = 4, LOG_MOVED = 8, LOG_RELEASE = 16, LOG_STATE = 32, LOG_SEED = 64,
       LOG_REFRESH_MOVED = 128, LOG_NOT_OWNER = 256, LOG_COMPOSITOR = 512, LOG_READER = 1024, LOG_CPU_IN = 2048,
       LOG_CPU_OUT = 4096, LOG_CPU_DIRECT = 8192, LOG_CPU_DIRECT_NO = 16384 };
/* one line per kind of refusal, so a frame loop that keeps failing does not flood the log */
static void say_once(struct present_dev *pd, uint32_t kind, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say_once(struct present_dev *pd, uint32_t kind, const char *fmt, ...)
{
    int first;
    pthread_mutex_lock(&pd->mu);
    first = !(pd->logged & kind); pd->logged |= kind;
    pthread_mutex_unlock(&pd->mu);
    if (!first || !pd->k.log) return;
    char t[256];
    va_list a; va_start(a, fmt); vsnprintf(t, sizeof t, fmt, a); va_end(a);
    pd->k.log(pd->k.ctx, t);
}

static int commit_hook(struct nvg_cmd *c)
{
    char why[256] = "";
    const int r = nvg_present_commit(c, why, sizeof why);
    if (r >= 0) return 0;
    if (r == -2) nvg_cmd_fail(c, -1, "presentation: %s", why);
    else nvg_cmd_fail(c, -1, "presentation: no memory for the IOSurface write holds");
    return -1;
}

int nvg_present_attach(struct nvg_device *d, const struct nvg_present_kernel *k)
{
    struct present_dev *pd = pd_of(d, 1);
    if (!pd || !k || !k->seed) return -1;
    /* NVGA's functions all or none; none leaves only the CPU route, which needs the CPU's side of the surface */
    const int some = k->vram_fd || k->vram_fd_close || k->surf_state || k->surf_dirty || k->hold || k->refresh;
    const int full = k->vram_fd && k->vram_fd_close && k->surf_state && k->surf_dirty && k->hold && k->refresh;
    if (some && !full) return -1;
    if (!some && !(k->cpu_begin && k->cpu_end)) return -1;
    pthread_mutex_lock(&pd->mu);
    int rc = 0;
    if (pd->attached && memcmp(&pd->k, k, sizeof *k)) rc = -1;
    else { pd->k = *k; pd->attached = 1; pd->full = full; }
    pthread_mutex_unlock(&pd->mu);
    if (!rc) nvg_dev_commit_hook(d, NVG_EXT_PRESENT, commit_hook);   /* every command buffer may write an IOSurface */
    return rc;
}

struct nvg_present_stats nvg_present_stats(struct nvg_device *d)
{
    struct nvg_present_stats s = { 0 };
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return s;
    pthread_mutex_lock(&pd->mu); s = pd->st; pthread_mutex_unlock(&pd->mu);
    return s;
}


/* ---- the rules ------------------------------------------------------------------------------------------------------ */
int nvg_present_check(const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, char *why, size_t why_len)
{
    uint32_t vk = 0, bytes = 0, bw = 0, bh = 0;
    const char *name = NULL;
    if (!desc || !p) { nvg_say(why, why_len, "no descriptor or no plane"); return -1; }
    if (!p->surface) { nvg_say(why, why_len, "IOSurface without an ID"); return -1; }
    const uint32_t planes = p->planes ? p->planes : 1;
    if (planes > 2) { nvg_say(why, why_len, "IOSurface with %u planes: only one or two planes are placed in video memory", planes); return -1; }
    if (p->plane >= planes) { nvg_say(why, why_len, "plane %u of an IOSurface with %u plane(s)", p->plane, planes); return -1; }
    if (desc->type != NVG_TEX_2D) { nvg_say(why, why_len, "an IOSurface texture must be MTLTextureType2D (got %u)", desc->type); return -1; }
    if (desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1 || desc->depth > 1) {
        nvg_say(why, why_len, "an IOSurface texture has one mip level, one slice, one sample and depth 1"); return -1;
    }
    if (desc->storage > NVG_STORAGE_PRIVATE) { nvg_say(why, why_len, "an IOSurface texture cannot be memoryless"); return -1; }
    if (nvg_present_format(desc->pixel_format, &vk, &bytes, &bw, &bh, &name)) {
        nvg_say(why, why_len, "unknown pixel format %u", desc->pixel_format); return -1;
    }
    if (!vk || bw != 1 || bh != 1) { nvg_say(why, why_len, "pixel format %s cannot be placed on an IOSurface plane", name); return -1; }
    if (!desc->width || !desc->height) { nvg_say(why, why_len, "a texture of size %ux%u", desc->width, desc->height); return -1; }
    struct nvg_surface_geometry g = { .allocation_size = p->alloc, .plane_count = planes, .offsets_unknown = p->no_cpu };
    g.offset[0] = p->offset; g.row_bytes[0] = p->bytes_per_row; g.width[0] = p->width; g.height[0] = p->height;
    g.bytes_per_element[0] = p->bytes_per_element;
    g.element_width[0] = p->element_w ? p->element_w : 1; g.element_height[0] = p->element_h ? p->element_h : 1;
    int r;
    if (planes == 2) {
        g.offset[1] = p->other_offset; g.row_bytes[1] = p->other_bytes_per_row; g.width[1] = p->other_width;
        g.height[1] = p->other_height; g.bytes_per_element[1] = p->other_bytes_per_element;
        g.element_width[1] = 1; g.element_height[1] = 1;
        /* g[0] is the plane being checked and g[1] the other one (the layout above puts them that way whichever plane it
         * is): the rule's plane index is 0. Passing p->plane made plane 1 compare against the luma plane's pixel size
         * (a 420v chroma texture was refused as "pixel size differs"). */
        r = p->plane >= 2 ? NVG_SURFACE_RULE_INDEX : nvg_surface_texture_rule(&g, 0, desc->width, desc->height, bytes);
    } else {
        r = nvg_surface_plane_valid(&g, 0);
        /* another format of the plane's bytes (see nvg_surface_texture_rule): exactly the plane's row, a whole number of
         * texels in its pitch; the plane's own format may also be narrower */
        if (!r && bytes != g.bytes_per_element[0] &&
            ((uint64_t)desc->width * bytes != (uint64_t)g.width[0] * g.bytes_per_element[0] || g.row_bytes[0] % bytes))
            r = NVG_SURFACE_RULE_FORMAT;
        if (!r && bytes == g.bytes_per_element[0] && desc->width > g.width[0]) r = NVG_SURFACE_RULE_SIZE;
        if (!r && desc->height > g.height[0]) r = NVG_SURFACE_RULE_SIZE;
    }
    if (r) {
        nvg_say(why, why_len, "IOSurface %u plane %u (%ux%u, %u bytes a row, %u per element) for %s %ux%u: %s", p->surface,
                p->plane, p->width, p->height, p->bytes_per_row, p->bytes_per_element, name, desc->width, desc->height,
                nvg_surface_rule_name(r));
        return -1;
    }
    return 0;
}

/* ---- import --------------------------------------------------------------------------------------------------------- */
int nvg_present_import_fd(struct nvg_device *d, int fd, uint64_t size, uint32_t memory_type, VkDeviceMemory *out)
{
    if (fd < 0 || !size || !out) return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    if (!d->caps.external_memory_fd) return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp, size, memory_type };
    *out = VK_NULL_HANDLE;
    return d->vk.AllocateMemory(d->dev, &ai, NULL, out);
}

static VkImageUsageFlags usage_of(uint32_t u)
{
    VkImageUsageFlags v = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (u & NVG_TEX_USAGE_READ) v |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (u & NVG_TEX_USAGE_WRITE) v |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (u & NVG_TEX_USAGE_RENDER_TARGET) v |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    return v;
}

/* without the textures package: the requirements of a plain LINEAR image of the format */
static int legacy_shape(struct nvg_device *d, const struct nvg_texture_desc *desc, uint32_t vk, const char *name,
                        uint64_t *alloc_size, uint32_t *bits, char *why, size_t why_len)
{
    /* an instance-level command: through the instance (vkGetDeviceProcAddr with a null device dereferences it in
     * NVIDIA's ICD: SIGSEGV at [0x108] in the 13th K1's nvgmetal_present; the loader on lavapipe returned NULL) */
    PFN_vkGetPhysicalDeviceImageFormatProperties2 ifp =
        (PFN_vkGetPhysicalDeviceImageFormatProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceImageFormatProperties2");
    PFN_vkGetDeviceImageMemoryRequirements dir = (PFN_vkGetDeviceImageMemoryRequirements)nvg_dev_proc(d, "vkGetDeviceImageMemoryRequirements");
    if (!dir) { nvg_say(why, why_len, "the driver has no vkGetDeviceImageMemoryRequirements"); return -1; }
    const VkImageUsageFlags usage = usage_of(desc->usage);
    /* the driver says whether a LINEAR image of this format and use can be imported from an opaque fd */
    if (ifp) {
        VkPhysicalDeviceExternalImageFormatInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, NULL,
                                                       VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkPhysicalDeviceImageFormatInfo2 fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &ei, (VkFormat)vk,
                                                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_LINEAR, usage, 0 };
        VkExternalImageFormatProperties ep;
        VkImageFormatProperties2 fp;
        memset(&ep, 0, sizeof ep); memset(&fp, 0, sizeof fp);
        ep.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES;
        fp.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2; fp.pNext = &ep;
        VkResult r = ifp(nvg_device_physical(d), &fi, &fp);
        if (r) { nvg_say(why, why_len, "the driver has no LINEAR %s image with this use for an opaque fd (%d)", name, r); return -1; }
        if (!(ep.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) {
            nvg_say(why, why_len, "the driver cannot import a LINEAR %s image from an opaque fd", name); return -1;
        }
        if (desc->width > fp.imageFormatProperties.maxExtent.width || desc->height > fp.imageFormatProperties.maxExtent.height) {
            nvg_say(why, why_len, "LINEAR %s images go up to %ux%u", name, fp.imageFormatProperties.maxExtent.width,
                    fp.imageFormatProperties.maxExtent.height);
            return -1;
        }
    }
    VkExternalMemoryImageCreateInfo em = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &em, 0, VK_IMAGE_TYPE_2D, (VkFormat)vk,
                             { desc->width, desc->height, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_LINEAR, usage,
                             VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkDeviceImageMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS, NULL, &ci, 0 };
    VkMemoryRequirements2 mr = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    dir(d->dev, &q, &mr);
    if (!mr.memoryRequirements.size || !mr.memoryRequirements.memoryTypeBits) {
        nvg_say(why, why_len, "the driver gave no memory requirements for a LINEAR %s %ux%u", name, desc->width, desc->height);
        return -1;
    }
    *alloc_size = mr.memoryRequirements.size;
    *bits = mr.memoryRequirements.memoryTypeBits;
    return 0;
}

/* The textures package measures the import on the very image it will create (nvg_texture.c). Until it is merged this
 * weak definition answers -2 and the query below stands in for it. */
__attribute__((weak)) int nvg_texture_import_requirements(struct nvg_device *d, const struct nvg_texture_desc *desc,
                                                          uint64_t row_bytes, VkExternalMemoryHandleTypeFlags ht,
                                                          uint64_t *size, uint32_t *type_bits, uint64_t *row_pitch,
                                                          char *why, size_t n)
{
    (void)d; (void)desc; (void)row_bytes; (void)ht; (void)size; (void)type_bits; (void)row_pitch; (void)why; (void)n;
    return -2;
}

int nvg_present_import_shape(struct nvg_device *d, const struct nvg_texture_desc *desc, uint32_t row_bytes,
                             uint64_t *alloc_size, uint32_t *memory_type, char *why, size_t why_len)
{
    uint32_t vk = 0, bytes = 0, bw = 0, bh = 0;
    const char *name = NULL;
    if (nvg_present_format(desc->pixel_format, &vk, &bytes, &bw, &bh, &name) || !vk) {
        nvg_say(why, why_len, "pixel format %u cannot be placed on an IOSurface plane", desc->pixel_format); return -1;
    }
    uint64_t size = 0, pitch = 0; uint32_t bits = 0;
    /* the exact image the texture will be (flags, usage, sRGB format list, tiling): its pitch must be the surface's */
    const int tr = nvg_texture_import_requirements(d, desc, row_bytes, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, &size,
                                                   &bits, &pitch, why, why_len);
    if (tr == -1) return -1;
    if (tr == -2 && legacy_shape(d, desc, vk, name, &size, &bits, why, why_len)) return -1;
    int t = nvg_dev_pick_type(d, bits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 0);
    if (t < 0) { nvg_say(why, why_len, "no device-local memory type for a LINEAR %s image", name); return -1; }
    *alloc_size = size;
    *memory_type = (uint32_t)t;
    return 0;
}

/* Until the textures package is merged, this weak definition refuses (it is replaced by nvg_texture.c's). */
__attribute__((weak)) int nvg_texture_create_on_memory_ex(struct nvg_device *d, const struct nvg_texture_desc *desc,
                                                          VkDeviceMemory memory, uint64_t offset, uint64_t row_bytes,
                                                          VkExternalMemoryHandleTypeFlags handle_types, struct nvg_texture **out,
                                                          char *why, size_t why_len)
{
    (void)d; (void)desc; (void)memory; (void)offset; (void)row_bytes; (void)handle_types; (void)out;
    nvg_say(why, why_len, "textures are not in this build (the textures package is not merged)");
    return -1;
}

/* Its pair: reached only for a texture the call above made, so never while the weak definition refuses; with the
 * textures package, nvg_texture.c's replaces it. */
__attribute__((weak)) void nvg_texture_destroy(struct nvg_device *d, struct nvg_texture *t)
{
    (void)d; (void)t;
}

/* ---- IOSurface textures --------------------------------------------------------------------------------------------- */
/* NVGA 0.6.43 (ABI 1.6): the row pitch of the plane's video memory. The IOSurface's own rows, or, for a plane whose
 * rows are not a multiple of 128 bytes, those rows rounded up to 128 (the driver's linear layout: NVGA converts the
 * rows at each page-on and page-off), so the exact import (P1) has the image the driver lays out. A kext before 1.6
 * keeps the IOSurface's rows in video memory. */
static uint32_t vram_row(const struct nvg_present_kernel *k, const struct nvg_surface_plane *p)
{
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
    if (k->surf_state && !k->surf_state(k->ctx, &s) && (s.status == NVGA_ST_OK || s.status == NVGA_ST_NO_SURFACE) &&
        s.pitch_valid && s.pitch >= p->bytes_per_row && s.pitch - p->bytes_per_row < 128u)
        return s.pitch;
    return p->bytes_per_row;
}

/* route P1: the texture is the plane's video memory. *tried: 0 when the refusal came before the route was possible at
 * all (no NVGA, a descriptor the plane cannot hold): no other route then either */
static int exact_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                        struct nvg_surface_texture **out, int *tried, char *why, size_t why_len)
{
    *tried = 0;
    *out = NULL;
    struct present_dev *pd = pd_of(d, 1);
    if (!pd) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    pthread_mutex_lock(&pd->mu);
    const int attached = pd->full;
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    if (!attached) { nvg_say(why, why_len, "no NVGAccelerator: IOSurface video memory is reached only through it"); return -1; }
    if (!d->caps.external_memory_fd) { nvg_say(why, why_len, "the driver lacks VK_KHR_external_memory_fd"); return -1; }
    /* NVGA 0.6.43: video memory of the driver's rows for a plane whose own rows it cannot have (64-byte aligned) */
    const uint32_t row = vram_row(&k, p);
    if (row != p->bytes_per_row) {
        /* the image lies on video memory of `row` bytes a row (NVGA converts at every copy): the rules hold for those rows
         * (K1 17-dic: RGBA16Float 38x32, 304 bytes a row, refused as not 32-byte aligned; NVGA gives it 384), and the
         * IOSurface's allocation does not bound them */
        struct nvg_surface_plane pv = *p;
        pv.bytes_per_row = row; pv.alloc = 0; pv.no_cpu = 1;
        if (nvg_present_check(desc, &pv, why, why_len)) return -1;
    } else if (nvg_present_check(desc, p, why, why_len)) return -1;
    *tried = 1;
    uint64_t alloc = 0; uint32_t type = 0;
    if (nvg_present_import_shape(d, desc, row, &alloc, &type, why, why_len)) return -1;
    const uint64_t bytes = (uint64_t)row * p->height;
    /* K1 24H241 (WindowServer abort at the first desktop capture after login, 2026-12-10): a second texture on a plane
     * this process has imported already (the display's surface, as the capture's destination) imported it again; the
     * driver refused the second import (-2, NVGA "bind at grant/export refused") and SkyLight aborted on the nil
     * texture. The plane's memory is imported once per process: a further exact texture is another image on it. */
    {
        struct nvg_surface_texture *x = NULL;
        int *refs = NULL;
        pthread_mutex_lock(&pd->mu);
        for (x = pd->list; x; x = x->next)
            if (x->surface == p->surface && x->plane == p->plane && x->tex && !x->cpu && !x->copy && !x->buf && !x->stale && x->memory &&
                x->bytes == bytes)
                break;
        if (x) {
            if (!x->mem_refs && (x->mem_refs = malloc(sizeof *x->mem_refs)) != NULL) *x->mem_refs = 1;
            if (x->mem_refs) { __atomic_add_fetch(x->mem_refs, 1, __ATOMIC_ACQ_REL); refs = x->mem_refs; }
        }
        const VkDeviceMemory shared = refs ? x->memory : VK_NULL_HANDLE;
        const uint32_t xblock = refs ? x->block : 0;
        const uint64_t xalloc = refs ? x->alloc : 0;
        pthread_mutex_unlock(&pd->mu);
        if (refs) {
            uint32_t seed = 0;
            struct nvg_texture *t = NULL;
            int tr = p->owner ? k.seed(k.ctx, p->owner, &seed) : -1;
            if (tr) nvg_say(why, why_len, "IOSurface %u plane %u: its seed cannot be read", p->surface, p->plane);
            if (!tr)
                tr = nvg_texture_create_on_memory_ex(d, desc, shared, 0, row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
                                                     &t, why, why_len);
            struct nvg_surface_texture *st = (!tr && t) ? calloc(1, sizeof *st) : NULL;
            if (!st) {
                if (t) nvg_texture_destroy(d, t);
                __atomic_sub_fetch(refs, 1, __ATOMIC_ACQ_REL);   /* the first texture still holds it: never 0 here */
                if (!tr) nvg_say(why, why_len, "no memory");
                return tr ? tr : VK_ERROR_OUT_OF_HOST_MEMORY;
            }
            st->tex = t; st->memory = shared; st->mem_refs = refs; st->surface = p->surface; st->plane = p->plane;
            st->bytes = bytes; st->owner = p->owner; st->seed = seed; st->block = xblock; st->alloc = xalloc; st->mtype = type;
            if (k.log) {
                char line[160];
                snprintf(line, sizeof line, "IOSurface %u plane %u: another texture on the memory this process imported already",
                         p->surface, p->plane);
                k.log(k.ctx, line);
            }
            pthread_mutex_lock(&pd->mu);
            st->next = pd->list; pd->list = st;
            pd->st.textures++;
            pthread_mutex_unlock(&pd->mu);
            *out = st;
            return 0;
        }
    }
    idle_trim(d, pd, 0);
    {
        struct idle_import *e = NULL;
        pthread_mutex_lock(&pd->mu);
        for (struct idle_import **pp = &pd->idle; *pp; pp = &(*pp)->next) {
            struct idle_import *x = *pp;
            if (x->surface == p->surface && x->plane == p->plane && x->bytes == bytes && x->alloc >= alloc && !x->stale) {
                *pp = x->next; e = x; break;
            }
        }
        pthread_mutex_unlock(&pd->mu);
        if (e) {
            struct nvg_texture *t = NULL;
            const int tr = nvg_texture_create_on_memory_ex(d, desc, e->memory, 0, row,
                                                           VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, &t, why, why_len);
            struct nvg_surface_texture *st = (!tr && t) ? calloc(1, sizeof *st) : NULL;
            if (st) {
                /* seed as the memory last saw it: a CPU write since then is granted again at the first commit */
                st->tex = t; st->memory = e->memory; st->surface = p->surface; st->plane = p->plane; st->bytes = bytes;
                st->alloc = e->alloc; st->owner = p->owner; st->seed = e->seed; st->block = e->block; st->mtype = type;
                if (k.surface_release) k.surface_release(k.ctx, e->owner);
                free(e);
                pthread_mutex_lock(&pd->mu);
                st->next = pd->list; pd->list = st;
                pd->st.textures++;
                pthread_mutex_unlock(&pd->mu);
                *out = st;
                return 0;
            }
            if (t) nvg_texture_destroy(d, t);
            if (nvg_dev_defer_fn(d, free_memory, (void *)e->memory)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)e->memory); }
            if (k.surface_release) k.surface_release(k.ctx, e->owner);
            free(e);
        }
    }
    /* The driver's LINEAR image may need more than the plane's bytes: its height is padded (a 1920x1080 BGRA8 image
     * takes 7680 x 1152 bytes on the RTX 5050, 15th K1). Vulkan binds an image only to memory of its full size, so the
     * grant asks NVGA for that much, rounded to a page (NVGA rounds its reservation); the IOSurface's visible size does not change. A plane whose
     * video memory an earlier grant already made smaller cannot grow: refused here, before anything else. */
    uint64_t need = ((alloc > bytes ? alloc : bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    {
        struct nvga_surf_state s0 = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
        const int s0e = k.surf_state(k.ctx, &s0);
        /* NVGA 0.6.43: a plane whose video memory has the driver's rows (pitch > bytes_per_row) was reserved at pitch x
         * height, rounded to 64 KiB, while bytes stays the IOSurface's (K1 17-dic: 15x888 refused, 113664 vs 57344) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.pitch_valid && s0.pitch > p->bytes_per_row) {
            const uint64_t pv = ((uint64_t) s0.pitch * p->height + 0xffffull) & ~0xffffull;
            if (pv > s0.bytes) s0.bytes = pv;
        }
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes && s0.bytes < alloc) {
            pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
            nvg_say(why, why_len, "IOSurface %u plane %u: the driver's LINEAR image needs alloc %llu vs granted %llu (the plane's video "
                    "memory was made at that size by an earlier grant; %u bytes a row x %u rows)", p->surface, p->plane,
                    (unsigned long long)alloc, (unsigned long long)s0.bytes, p->bytes_per_row, p->height);
            return -1;
        }
        /* a plane an earlier grant (another process, NVGA's CPU cache) already made at least as large as the image needs is
         * asked at exactly that size: NVGA does not grow or shrink a reservation (23rd K1: asked 65536 vs 28672 refused) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes >= alloc) need = s0.bytes;
    }
    const uint64_t granted = need;
    /* the seed before the grant: a CPU write that races with it is granted again at the next commit */
    uint32_t seed = 0;
    if (!p->owner) { nvg_say(why, why_len, "IOSurface %u plane %u: no surface to read its seed from", p->surface, p->plane); return -1; }
    const int se0 = k.seed(k.ctx, p->owner, &seed);
    if (se0) { nvg_say(why, why_len, "IOSurface %u plane %u: its seed cannot be read (errno %d)", p->surface, p->plane, se0); return -1; }
    int fd = -1;
    int e = k.vram_fd(k.ctx, p->surface, p->plane, need, alloc, type, &fd);
    if (e || fd < 0) {
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: no descriptor for its video memory (errno %d)", p->surface, p->plane, e);
        return -1;
    }
    VkDeviceMemory mem = VK_NULL_HANDLE;
    VkResult r = (VkResult)nvg_present_import_fd(d, fd, alloc, type, &mem);
    if (r) {
        k.vram_fd_close(k.ctx, fd);
        /* the grant happens inside the import: NVGA's view of the plane says why it was refused, when it has one */
        struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
        const int se = k.surf_state(k.ctx, &s);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; if (!se && s.status) pd->st.last_status = s.status; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: the driver refused the import of its video memory (%d; NVGA status 0x%x; alloc "
                "%llu vs granted %llu, asked %llu)", p->surface, p->plane, r, se ? 0u : s.status, (unsigned long long)alloc,
                (unsigned long long)(se ? 0 : s.bytes), (unsigned long long)need);
        return r;
    }
    struct nvg_texture *t = NULL;
    int tr = nvg_texture_create_on_memory_ex(d, desc, mem, 0, row, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT,
                                             &t, why, why_len);
    if (tr || !t) { d->vk.FreeMemory(d->dev, mem, NULL); return tr ? tr : -1; }
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (!st) { nvg_texture_destroy(d, t); d->vk.FreeMemory(d->dev, mem, NULL); nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->tex = t; st->memory = mem; st->surface = p->surface; st->plane = p->plane; st->bytes = bytes;
    st->owner = p->owner; st->seed = seed; st->alloc = alloc; st->mtype = type;
    /* the name of the video memory now: a later DIRTY that names it says MOVED once NVGA moved the plane */
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
    const int sse = k.surf_state(k.ctx, &s);
    if (!sse && s.status == NVGA_ST_OK) st->block = s.block;
    else say_once(pd, LOG_STATE, "IOSurface %u plane %u: NVGA gave no block after the import (status 0x%x)", p->surface, p->plane, s.status);
    /* every import, for the K1 log: what the image takes against what NVGA gave */
    if (k.log) {
        char line[200];
        snprintf(line, sizeof line, "IOSurface %u plane %u imported: alloc %llu vs granted %llu (NVGA says %llu), %u bytes a row",
                 p->surface, p->plane, (unsigned long long)alloc, (unsigned long long)granted,
                 (unsigned long long)(!sse && s.status == NVGA_ST_OK ? s.bytes : 0), p->bytes_per_row);
        k.log(k.ctx, line);
    }
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.imports++;
    pthread_mutex_unlock(&pd->mu);
    *out = st;
    return 0;
}

static int p2_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                     const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                     struct nvg_surface_texture **out, char *why, size_t why_len);

static int p3_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                     const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, const char *prior,
                     struct nvg_surface_texture **out, char *why, size_t why_len);
static int same_desc(const struct nvg_texture_desc *a, const struct nvg_texture_desc *b);

static void say_more(char *why, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say_more(char *why, size_t n, const char *fmt, ...)
{
    const size_t used = why ? strlen(why) : 0;
    if (!why || used + 1 >= n) return;
    va_list a; va_start(a, fmt); vsnprintf(why + used, n - used, fmt, a); va_end(a);
}

static struct nvg_surface_texture *p2_find(struct present_dev *pd, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p)
{
    struct nvg_surface_texture *r = NULL;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *x = pd->list; x && !r; x = x->next)
        if (x->copy && !x->stale && x->surface == p->surface && x->plane == p->plane && x->row_bytes == p->bytes_per_row &&
            same_desc(&x->tex->desc, desc)) { x->users++; pd->st.cpu_shared++; r = x; }
    pthread_mutex_unlock(&pd->mu);
    return r;
}

int nvg_present_texture_create(struct nvg_device *d, const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                               struct nvg_surface_texture **out, char *why, size_t why_len)
{
    int tried = 0;
    const int r = exact_create(d, desc, p, out, &tried, why, why_len);
    if (!r) return 0;   /* (VK_ERROR_OUT_OF_HOST_MEMORY is -1 too: a refusal and no memory look alike here) */
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return r;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    const int attached = pd->attached, full = pd->full;
    pthread_mutex_unlock(&pd->mu);
    char prior[512];
    snprintf(prior, sizeof prior, "%s", why && why[0] ? why : "refused");
    /* P2 when the exact import was refused for this plane after the route was possible at all */
    /* NVG_PRESENT_NO_COPY_ROUTE=1 skips P2 (exact, then P3 straight, as the reference driver does: it never copies by the GPU) */
    const char *no_p2 = getenv("NVG_PRESENT_NO_COPY_ROUTE");
    if (full && tried && !(no_p2 && no_p2[0] && no_p2[0] != '0')) {
        char why2[256] = "";
        if ((*out = p2_find(pd, desc, p)) != NULL) {   /* the copy route's image of this surface is shared like P3's */
            if (why && why_len) nvg_say(why, why_len, "ok (copy route)");
            return 0;
        }
        const int r2 = p2_create(d, pd, &k, desc, p, out, why2, sizeof why2);
        if (!r2) {
            if (k.log) {   /* every surface on the copy route, with the reason the exact import gave (NVG-ACC's log) */
                char line[640];
                snprintf(line, sizeof line, "IOSurface %u plane %u: by the copy route (two copies a frame); the exact import was refused: %s",
                         p->surface, p->plane, prior);
                k.log(k.ctx, line);
            }
            if (why && why_len) nvg_say(why, why_len, "ok (copy route)");
            return 0;
        }
        say_more(prior, sizeof prior, "; the copy route failed too: %s", why2);
    }
    /* P3: nothing here is NVGA's, so a plane NVGA cannot hold still gets a texture (SkyLight aborts on nil) */
    if (attached && k.seed && k.cpu_begin && k.cpu_end) {
        char why3[256] = "";
        const int r3 = p3_create(d, pd, &k, desc, p, prior, out, why3, sizeof why3);
        if (!r3) {
            if (why && why_len) nvg_say(why, why_len, "ok (CPU route)");
            return 0;
        }
        say_more(prior, sizeof prior, "; the CPU route failed too: %s", why3);
    }
    if (why && why_len) nvg_say(why, why_len, "%s", prior);
    return r;
}

static void free_memory(struct nvg_device *d, void *arg) { d->vk.FreeMemory(d->dev, (VkDeviceMemory)arg, NULL); }

/* ---- IOSurface buffers ------------------------------------------------------------------------------------------ */
#define PRESENT_BUFFER_USAGE (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | \
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | \
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)

/* A VkBuffer (OPAQUE_FD, device address) on plane p's video memory, by the same grant as a texture: bytes_per_row x
 * height bytes, registered with the device (foreign). *mem the imported memory, *seed the plane's seed before the grant,
 * *block NVGA's name of the memory (0: not known). 0, a VkResult (< 0) or -1 (why). */
static int import_plane_buffer(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                               const struct nvg_surface_plane *p, uint32_t row, void *contents, struct nvg_buffer **out, VkDeviceMemory *out_mem,
                               uint32_t *out_seed, uint32_t *out_block, char *why, size_t why_len)
{
    *out = NULL; *out_mem = VK_NULL_HANDLE; *out_seed = 0; *out_block = 0;
    const uint64_t bytes = (uint64_t)row * p->height;   /* the video memory's rows (vram_row) */
    if (!bytes) { nvg_say(why, why_len, "IOSurface %u: no bytes in plane %u", p->surface, p->plane); return -1; }
    if (!p->owner) { nvg_say(why, why_len, "IOSurface %u: no surface to read its seed from", p->surface); return -1; }
    /* the driver must import an opaque fd into a buffer of these usages (the same question the image path asks) */
    PFN_vkGetPhysicalDeviceExternalBufferProperties ebp =
        (PFN_vkGetPhysicalDeviceExternalBufferProperties)nvg_dev_iproc(d, "vkGetPhysicalDeviceExternalBufferProperties");
    if (!ebp) { nvg_say(why, why_len, "the driver has no vkGetPhysicalDeviceExternalBufferProperties"); return -1; }
    {
        VkPhysicalDeviceExternalBufferInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO, NULL, 0,
                                                  PRESENT_BUFFER_USAGE, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkExternalBufferProperties ep = { VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES, NULL, { 0, 0, 0 } };
        ebp(nvg_device_physical(d), &ei, &ep);
        if (!(ep.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT)) {
            nvg_say(why, why_len, "the driver cannot import an opaque fd into a buffer (features 0x%x)",
                    ep.externalMemoryProperties.externalMemoryFeatures);
            return -1;
        }
    }
    struct nvg_buffer *b = calloc(1, sizeof *b);   /* freed by the device's buffer release (foreign) */
    if (!b) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    /* the buffer names the handle type its memory is imported with (VUID-vkBindBufferMemory-memory-02727) */
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, bytes, PRESENT_BUFFER_USAGE,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = d->vk.CreateBuffer(d->dev, &bi, NULL, &b->buffer);
    if (r) { free(b); nvg_say(why, why_len, "vkCreateBuffer of %llu bytes: %d", (unsigned long long)bytes, r); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, b->buffer, &mr);
    const int type = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 0);
    if (type < 0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        nvg_say(why, why_len, "no device-local memory type for a buffer (bits 0x%x)", mr.memoryTypeBits);
        return -1;
    }
    const uint64_t alloc = mr.size;
    uint64_t need = ((alloc > bytes ? alloc : bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    {
        struct nvga_surf_state s0 = { .surface = p->surface, .plane = p->plane, .status = UINT32_MAX };
        const int s0e = k->surf_state(k->ctx, &s0);
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes && s0.bytes < alloc) {
            d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
            pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
            nvg_say(why, why_len, "IOSurface %u plane %u: the buffer needs alloc %llu vs granted %llu (made at that size by an "
                    "earlier grant)", p->surface, p->plane, (unsigned long long)alloc, (unsigned long long)s0.bytes);
            return -1;
        }
        /* a plane an earlier grant (another process, NVGA's CPU cache) already made at least as large as the image needs is
         * asked at exactly that size: NVGA does not grow or shrink a reservation (23rd K1: asked 65536 vs 28672 refused) */
        if (!s0e && s0.status == NVGA_ST_OK && s0.bytes >= alloc) need = s0.bytes;
    }
    uint32_t seed = 0;
    const int se0 = k->seed(k->ctx, p->owner, &seed);
    if (se0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        nvg_say(why, why_len, "IOSurface %u: its seed cannot be read (errno %d)", p->surface, se0);
        return -1;
    }
    int fd = -1;
    const int e = k->vram_fd(k->ctx, p->surface, p->plane, need, alloc, (uint32_t)type, &fd);
    if (e || fd < 0) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: no descriptor for its video memory (errno %d)", p->surface, p->plane, e);
        return -1;
    }
    /* a buffer's gpuAddress needs memory allocated with the device-address flag: nvg_present_import_fd has none */
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &imp, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, alloc, (uint32_t)type };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    if ((r = d->vk.AllocateMemory(d->dev, &ai, NULL, &mem))) {
        k->vram_fd_close(k->ctx, fd);
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
        const int se = k->surf_state(k->ctx, &s);
        pthread_mutex_lock(&pd->mu); pd->st.import_refused++; if (!se && s.status) pd->st.last_status = s.status; pthread_mutex_unlock(&pd->mu);
        nvg_say(why, why_len, "IOSurface %u plane %u: the driver refused the import of its video memory as a buffer (%d; NVGA status "
                "0x%x; alloc %llu vs granted %llu, asked %llu)", p->surface, p->plane, r, se ? 0u : s.status, (unsigned long long)alloc,
                (unsigned long long)(se ? 0 : s.bytes), (unsigned long long)need);
        return r;
    }
    if ((r = d->vk.BindBufferMemory(d->dev, b->buffer, mem, 0))) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b); d->vk.FreeMemory(d->dev, mem, NULL);
        nvg_say(why, why_len, "IOSurface %u: vkBindBufferMemory: %d", p->surface, r);
        return r;
    }
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
    b->contents = contents;
    b->length = bytes;
    b->storage = NVG_STORAGE_SHARED;
    b->foreign = 1;
    b->al.memory = (uint64_t)mem; b->al.offset = 0; b->al.size = alloc; b->al.memory_type = (uint32_t)type;
    if ((r = nvg_dev_buffer_register(d, b))) {   /* on failure it destroyed the VkBuffer and freed b */
        d->vk.FreeMemory(d->dev, mem, NULL);
        nvg_say(why, why_len, "out of resource ids");
        return r;
    }
    struct nvga_surf_state s = { .surface = p->surface, .plane = p->plane };
    const int sse = k->surf_state(k->ctx, &s);
    if (!sse && s.status == NVGA_ST_OK) *out_block = s.block;
    else say_once(pd, LOG_STATE, "IOSurface %u plane %u: NVGA gave no block after the import (status 0x%x)", p->surface, p->plane, s.status);
    if (k->log) {
        char line[200];
        snprintf(line, sizeof line, "IOSurface %u plane %u imported as a buffer of %llu bytes: alloc %llu vs granted %llu (NVGA says %llu)",
                 p->surface, p->plane, (unsigned long long)bytes, (unsigned long long)alloc, (unsigned long long)need,
                 (unsigned long long)(!sse && s.status == NVGA_ST_OK ? s.bytes : 0));
        k->log(k->ctx, line);
    }
    *out = b; *out_mem = mem; *out_seed = seed;
    return 0;
}

/* the list entry for a buffer or a copy-route texture, or the import's release when there is no memory for one */
static struct nvg_surface_texture *st_make(struct nvg_device *d, struct nvg_buffer *b, VkDeviceMemory mem)
{
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (st) return st;
    nvg_buffer_destroy(d, b);
    if (nvg_dev_defer_fn(d, free_memory, (void *)mem)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)mem); }
    return NULL;
}

int nvg_present_buffer_create(struct nvg_device *d, const struct nvg_surface_plane *p, void *contents,
                              struct nvg_surface_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    struct present_dev *pd = pd_of(d, 1);
    if (!pd) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    pthread_mutex_lock(&pd->mu);
    const int attached = pd->full;
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    if (!attached) { nvg_say(why, why_len, "no NVGAccelerator: IOSurface video memory is reached only through it"); return -1; }
    if (!d->caps.external_memory_fd) { nvg_say(why, why_len, "the driver lacks VK_KHR_external_memory_fd"); return -1; }
    if (p->planes > 1) {
        nvg_say(why, why_len, "IOSurface %u has %u planes: NVGA keeps each plane's video memory apart, so a buffer over the "
                "whole surface is not one import", p->surface, p->planes);
        return -1;
    }
    if (p->plane) { nvg_say(why, why_len, "IOSurface %u: no plane %u", p->surface, p->plane); return -1; }
    struct nvg_buffer *b = NULL; VkDeviceMemory mem = VK_NULL_HANDLE; uint32_t seed = 0, block = 0;
    /* NVGA 0.6.43: a buffer is the plane's bytes as the IOSurface lays them out; video memory of the driver's rows is
     * not that (the reference driver has no IOSurface buffers at all) */
    const uint32_t row = vram_row(&k, p);
    if (row != p->bytes_per_row) {
        nvg_say(why, why_len, "IOSurface %u: its video memory has rows of %u bytes (the driver's), not the surface's %u: a buffer "
                "would not see the surface's bytes", p->surface, row, p->bytes_per_row);
        return -1;
    }
    const int r = import_plane_buffer(d, pd, &k, p, row, contents, &b, &mem, &seed, &block, why, why_len);
    if (r) return r;
    struct nvg_surface_texture *st = st_make(d, b, mem);
    if (!st) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->buf = b; st->memory = mem; st->surface = p->surface; st->plane = 0; st->bytes = b->length;
    st->owner = p->owner; st->seed = seed; st->block = block;
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.buffers++; pd->st.imports++;
    pthread_mutex_unlock(&pd->mu);
    *out = st;
    return 0;
}

/* The copy route (doc 05, P2), for a plane whose exact import was refused (row pitch, size, grant): the texture is an
 * image of the device's own memory and the plane's video memory is imported as a buffer; at each commit that uses the
 * texture the buffer is copied into the image first (in a command buffer of presentation's own, submitted before), and
 * when the commit wrote it the image is copied back to the buffer at its end, under the plane's write hold (p2_copies).
 * Uncompressed formats with one mip level only. 0, a VkResult (< 0) or -1 (why). */
static int p2_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                     const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p,
                     struct nvg_surface_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = "?";
    if (nvg_present_format(desc->pixel_format, &vk, &bpe, &bw, &bh, &name) || !vk || bw != 1 || bh != 1 || !bpe) {
        nvg_say(why, why_len, "pixel format %u cannot be copied by rows", desc->pixel_format); return -1;
    }
    if (desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1) {
        nvg_say(why, why_len, "%s: only one mip level, one slice and one sample", name); return -1;
    }
    if (p->bytes_per_row % bpe || p->bytes_per_row / bpe < desc->width || p->height < desc->height) {
        nvg_say(why, why_len, "%s %ux%u does not fit the plane (%u bytes a row x %u)", name, desc->width, desc->height,
                p->bytes_per_row, p->height);
        return -1;
    }
    struct nvg_texture *t = NULL;
    int r = nvg_texture_create(d, desc, &t, why, why_len);
    if (r || !t) return r ? r : -1;
    struct nvg_buffer *b = NULL; VkDeviceMemory mem = VK_NULL_HANDLE; uint32_t seed = 0, block = 0;
    const uint32_t row = vram_row(k, p);   /* NVGA 0.6.43: the video memory's rows */
    if ((r = import_plane_buffer(d, pd, k, p, row, NULL, &b, &mem, &seed, &block, why, why_len))) { nvg_texture_destroy(d, t); return r; }
    struct nvg_surface_texture *st = st_make(d, b, mem);
    if (!st) { nvg_texture_destroy(d, t); nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->tex = t; st->buf = b; st->memory = mem; st->surface = p->surface; st->plane = p->plane; st->bytes = b->length;
    st->owner = p->owner; st->seed = seed; st->block = block;
    st->copy = 1; st->row_texels = row / bpe;
    st->users = 1; st->row_bytes = row; st->width = desc->width; st->height = desc->height; st->bpe = bpe;
    /* as P3: the image outlives the texture that made it (p2_find), so it holds the surface it reads the seed of.
     * K1 24H241 18:58 and 19:02: WindowServer died in IOSurfaceGetSeed on a menu bar surface already released. */
    if (k->surface_retain) k->surface_retain(k->ctx, p->owner);
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.copy_textures++; pd->st.imports++;
    pthread_mutex_unlock(&pd->mu);
    *out = st;
    return 0;
}

/* out of the device's list (the commit hook no longer sees it), then its resource, then the memory after it */
static void st_unlink(struct nvg_device *d, struct nvg_surface_texture *st)
{
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture **pp = &pd->list; *pp; pp = &(*pp)->next)
        if (*pp == st) { *pp = st->next; pd->st.textures--; if (st->copy) pd->st.copy_textures--; else if (st->buf) pd->st.buffers--; break; }
    pthread_mutex_unlock(&pd->mu);
}
/* 1: the exact texture's import is kept for the next one of its plane (it owns st->memory now) */
static int idle_keep(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (!st->tex || st->buf || st->cpu || st->copy || st->stale || !st->owner || !st->memory) return 0;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return 0;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    const int closing = pd->closing;
    pthread_mutex_unlock(&pd->mu);
    if (closing || !k.surface_retain || !k.surface_release) return 0;
    struct idle_import *e = calloc(1, sizeof *e);
    if (!e) return 0;
    *e = (struct idle_import){ .memory = st->memory, .surface = st->surface, .plane = st->plane, .block = st->block,
                               .seed = st->seed, .bytes = st->bytes, .alloc = st->alloc, .idle_ns = now_ns(), .owner = st->owner };
    k.surface_retain(k.ctx, e->owner);
    pthread_mutex_lock(&pd->mu);
    e->next = pd->idle; pd->idle = e;
    pthread_mutex_unlock(&pd->mu);
    return 1;
}
/* the idle imports that are stale, older than NVG_PRESENT_P1_KEEP_NS or beyond the newest NVG_PRESENT_P1_KEEP_MAX;
 * force: all of them. Unlinked under the lock, freed after it. */
static void idle_trim(struct nvg_device *d, struct present_dev *pd, int force)
{
    struct idle_import *gone = NULL;
    const uint64_t now = now_ns();
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    uint32_t kept = 0;
    for (struct idle_import **pp = &pd->idle; *pp;) {
        struct idle_import *x = *pp;
        if (!force && !x->stale && now - x->idle_ns < NVG_PRESENT_P1_KEEP_NS && kept < NVG_PRESENT_P1_KEEP_MAX) {
            kept++; pp = &x->next; continue;
        }
        *pp = x->next; x->next = gone; gone = x;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) {
        struct idle_import *x = gone; gone = x->next;
        if (nvg_dev_defer_fn(d, free_memory, (void *)x->memory)) { d->vk.DeviceWaitIdle(d->dev); free_memory(d, (void *)x->memory); }
        if (k.surface_release) k.surface_release(k.ctx, x->owner);
        free(x);
    }
}

static void st_free_memory(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (st->mem_refs) {   /* shared import: only the last texture on it frees the memory */
        if (__atomic_sub_fetch(st->mem_refs, 1, __ATOMIC_ACQ_REL) != 0) { free(st); return; }
        free(st->mem_refs);
    }
    if (idle_keep(d, st)) { free(st); return; }
    /* queued after the resource's release, so it runs after it: the memory outlives what is bound to it */
    if (nvg_dev_defer_fn(d, free_memory, (void *)st->memory)) {
        /* no memory for the entry: the GPU may still use the memory, so it goes once the device is idle */
        d->vk.DeviceWaitIdle(d->dev);
        free_memory(d, (void *)st->memory);
    }
    free(st);
}

static void p3_unuse(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st);

/* the entry and its resources now (the GPU may still use them: the releases are deferred) */
static void st_destroy_now(struct nvg_device *d, struct nvg_surface_texture *st)
{
    st_unlink(d, st);
    if (st->tex) nvg_texture_destroy(d, st->tex);   /* its image and views by the textures package's deferred release */
    if (st->buf) nvg_buffer_destroy(d, st->buf);    /* foreign: the device's deferred release leaves the memory alone */
    st_free_memory(d, st);
}

void nvg_present_texture_destroy(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (!st) return;
    if (st->cpu || st->copy) {   /* a P3 or P2 image is shared and kept: the texture lets go of it, the cache frees it later */
        struct present_dev *pd = pd_of(d, 0);
        if (pd) p3_unuse(d, pd, st);
        return;
    }
    st_destroy_now(d, st);
}

int nvg_present_buffer_view_create(struct nvg_device *d, const struct nvg_texture_desc *desc, struct nvg_buffer *buf,
                                   uint64_t off, uint32_t bytes_per_row, struct nvg_buffer_view **out, char *why, size_t why_len)
{
    *out = NULL;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd || !pd->attached) { nvg_say(why, why_len, "presentation is not attached (no commit hook for the copies)"); return -1; }
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = "?";
    if (nvg_present_format(desc->pixel_format, &vk, &bpe, &bw, &bh, &name) || !vk || bw != 1 || bh != 1 || !bpe) {
        nvg_say(why, why_len, "pixel format %u cannot be copied by rows", desc->pixel_format); return -1;
    }
    /* only a plain 2D colour image: a texture buffer (MTLTextureTypeTextureBuffer) has no VkImage to copy into, and a
     * copy to a null image crashed the driver in the app's process (Electron's GPU process, SIGSEGV, K1 0650) */
    if (desc->type != NVG_TEX_2D || desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1 ||
        desc->depth > 1 || !desc->width || !desc->height) {
        nvg_say(why, why_len, "%s: only one 2D image, one mip level, one sample (type %u)", name, desc->type); return -1;
    }
    const uint64_t last = (uint64_t)bytes_per_row * (desc->height - 1) + (uint64_t)desc->width * bpe;
    if (bytes_per_row % bpe || off % bpe || bytes_per_row / bpe < desc->width || off > buf->length || last > buf->length - off) {
        nvg_say(why, why_len, "%s %ux%u at offset %llu, %u bytes a row, does not fit the buffer of %llu bytes (or is not in texels)",
                name, desc->width, desc->height, (unsigned long long)off, bytes_per_row, (unsigned long long)buf->length);
        return -1;
    }
    struct nvg_buffer_view *v = calloc(1, sizeof *v);
    if (!v) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct nvg_texture_desc pd_desc = *desc;
    pd_desc.storage = NVG_STORAGE_PRIVATE;   /* the image is the device's own; the buffer keeps the bytes the CPU sees */
    int r = nvg_texture_create(d, &pd_desc, &v->tex, why, why_len);
    if (r || !v->tex) { free(v); return r ? r : -1; }
    if (!v->tex->image || v->tex->aspect != VK_IMAGE_ASPECT_COLOR_BIT) {
        nvg_texture_destroy(d, v->tex); free(v);
        nvg_say(why, why_len, "%s: not a colour image the rows can be copied into", name); return -1;
    }
    v->buf = buf; v->off = off; v->row_texels = bytes_per_row / bpe;
    pthread_mutex_lock(&pd->mu);
    v->next = pd->views; pd->views = v;
    pthread_mutex_unlock(&pd->mu);
    *out = v;
    return 0;
}
int nvg_present_cpu_source_add(struct nvg_device *d, struct nvg_texture *tex, void (*refresh)(void *), void *arg,
                               struct nvg_cpu_source **out, char *why, size_t why_len)
{
    *out = NULL;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd || !pd->attached) { nvg_say(why, why_len, "presentation is not attached (no commit hook for the refresh)"); return -1; }
    if (!tex || !refresh) { nvg_say(why, why_len, "no texture or no refresh"); return -1; }
    struct nvg_cpu_source *c = calloc(1, sizeof *c);
    if (!c) { nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    c->tex = tex; c->refresh = refresh; c->arg = arg;
    pthread_mutex_lock(&pd->mu);
    c->next = pd->cpu_sources; pd->cpu_sources = c;
    pthread_mutex_unlock(&pd->mu);
    *out = c;
    return 0;
}
void nvg_present_cpu_source_remove(struct nvg_device *d, struct nvg_cpu_source *c)
{
    if (!c) return;
    struct present_dev *pd = pd_of(d, 0);
    if (pd) {
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_cpu_source **pp = &pd->cpu_sources; *pp; pp = &(*pp)->next) if (*pp == c) { *pp = c->next; break; }
        pthread_mutex_unlock(&pd->mu);
    }
    free(c);
}
/* the CPU-made textures this command buffer uses, brought up to date before it is committed (their replace waits for its
 * own copy, so the image holds the samples before this command buffer's first use) */
static void cpu_sources_refresh(struct present_dev *pd, struct nvg_hz *local)
{
    struct { void (*fn)(void *); void *arg; } q[32];
    size_t n = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_cpu_source *c = pd->cpu_sources; c && n < sizeof q / sizeof *q; c = c->next)
        if (nvg_hz_written(local, c->tex->rid) >= 0) { q[n].fn = c->refresh; q[n++].arg = c->arg; }
    pthread_mutex_unlock(&pd->mu);
    for (size_t i = 0; i < n; i++) q[i].fn(q[i].arg);
}
struct nvg_texture *nvg_present_buffer_view_texture(struct nvg_buffer_view *v) { return v ? v->tex : NULL; }
void nvg_present_buffer_view_destroy(struct nvg_device *d, struct nvg_buffer_view *v)
{
    if (!v) return;
    struct present_dev *pd = pd_of(d, 0);
    if (pd) {
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_buffer_view **pp = &pd->views; *pp; pp = &(*pp)->next) if (*pp == v) { *pp = v->next; break; }
        pthread_mutex_unlock(&pd->mu);
    }
    nvg_texture_destroy(d, v->tex);   /* deferred until the GPU is done with it */
    free(v);
}

void nvg_present_buffer_forget(struct nvg_device *d, struct nvg_surface_texture *st)
{
    if (!st) return;
    st_unlink(d, st);
    st_free_memory(d, st);   /* the owner's nvg_buffer_destroy comes next; vkFreeMemory first is valid, both after the GPU */
}

/* ---- holds ---------------------------------------------------------------------------------------------------------- */
struct held { uint32_t surface, plane, hold; };
struct hold_rec {
    struct present_dev *pd;
    size_t n;
    struct held h[];
};

static void release_holds(void *ctx, struct nvg_cb *cb)
{
    const int uncertain = nvg_cb_status(cb) == NVG_CB_ERROR && nvg_cb_submit_attempted(cb);
    struct hold_rec *rec = ctx;
    struct present_dev *pd = rec->pd;
    uint64_t released = 0, refused = 0; uint32_t last = 0;
    for (size_t i = 0; i < rec->n; i++) {
        if (!rec->h[i].hold) continue;
        struct nvga_hold_req q = { .op = NVGA_HOLD_CANCEL, .surface = rec->h[i].surface, .plane = rec->h[i].plane,
                                   .hold = rec->h[i].hold, .status = UINT32_MAX };
        const int e = uncertain ? -1 : pd->k.hold(pd->k.ctx, &q);
        pthread_mutex_lock(&pd->mu);
        uint32_t *own = own_slot(pd, q.surface, q.plane, 0);
        if (own && *own) (*own)--;   /* released or not, NVGA no longer counts it as this device's write in flight */
        pthread_mutex_unlock(&pd->mu);
        if (!e && q.status == NVGA_ST_OK) { released++; continue; }
        refused++; last = e ? 0 : q.status;
        say_once(pd, LOG_RELEASE, "IOSurface %u plane %u: hold %u remains unresolved (errno %d, status 0x%x); "
                 "verified completion or recovery required", q.surface, q.plane, q.hold, e, q.status);
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.holds_released += released; pd->st.release_refused += refused; if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    free(rec);
    pd_unref(pd);
}

/* every IOSurface plane the command buffer wrote (its own tracker says), once per (surface, plane) with its block */
static int collect(struct present_dev *pd, struct nvg_hz *local, struct nvg_present_record **recs, size_t *nrecs, struct held **out,
                   uint32_t **blocks, size_t *n)
{
    size_t cap = 0; uint64_t overflow = 0;
    *out = NULL; *blocks = NULL; *n = 0; *recs = NULL; *nrecs = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || nvg_hz_written(local, rid_of(st)) != 1) continue;   /* not written by this command buffer (P3: no NVGA) */
        /* Bound each record so command-buffer bookkeeping cannot grow without limit. */
        size_t r = 0;
        for (; r < *nrecs; r++) {
            struct nvg_present_record *h = &(*recs)[r];
            nvg_present_record_note(h, st->surface, st->plane);
            if (!h->overflow) break;
            h->overflow = 0;
        }
        if (r == *nrecs) {
            if (nvg_grow((void **)recs, &cap, *nrecs + 1, sizeof **recs)) { pthread_mutex_unlock(&pd->mu); return -1; }
            nvg_present_record_reset(&(*recs)[*nrecs]);
            nvg_present_record_note(&(*recs)[*nrecs], st->surface, st->plane);
            if (*nrecs) overflow++;
            (*nrecs)++;
        }
    }
    size_t total = 0;
    for (size_t r = 0; r < *nrecs; r++)
        for (uint32_t i = 0; i < (*recs)[r].count; i++) total += (size_t)__builtin_popcount((*recs)[r].plane_mask[i]);
    if (total && (!(*out = calloc(total, sizeof **out)) || !(*blocks = calloc(total, sizeof **blocks)))) {
        pthread_mutex_unlock(&pd->mu); free(*out); *out = NULL; return -1;
    }
    for (size_t r = 0; r < *nrecs; r++)
        for (uint32_t i = 0; i < (*recs)[r].count; i++)
            for (uint32_t pl = 0; pl < 8; pl++) {
                if (!((*recs)[r].plane_mask[i] & (1u << pl))) continue;
                struct held *h = &(*out)[*n];
                h->surface = (*recs)[r].surface[i]; h->plane = pl; h->hold = 0;
                for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
                    if (!st->cpu && st->surface == h->surface && st->plane == pl && !st->stale) { (*blocks)[*n] = st->block; break; }
                (*n)++;
            }
    pd->st.overflow_records += overflow;
    pthread_mutex_unlock(&pd->mu);
    return 0;
}

static void mark_stale(struct present_dev *pd, uint32_t surface, uint32_t plane)
{
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
        if (!st->cpu && st->surface == surface && st->plane == plane) st->stale = 1;
    for (struct idle_import *e = pd->idle; e; e = e->next)
        if (e->surface == surface && e->plane == plane) e->stale = 1;
    pd->st.moved++;
    pthread_mutex_unlock(&pd->mu);
}

/* CPU writes since a plane's last grant reach its video memory only by another grant (NVGA §9.3): every plane the
 * command buffer uses whose seed moved is granted again, once per (surface, plane). 0, -1 (no memory) or -2 (why). */
struct stale_seed { void *owner; uint32_t surface, plane, block, seed; uint64_t bytes; };
static int refresh_used(struct present_dev *pd, struct nvg_hz *local, char *why, size_t why_len)
{
    struct stale_seed *v = NULL; size_t n = 0, cap = 0;
    int rc = 0, seed_err = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || nvg_hz_written(local, rid_of(st)) < 0) continue;   /* not used by this command buffer (P3: seeds are its own) */
        if (st->stale) {
            nvg_say(why, why_len, "IOSurface %u plane %u: stale import; recreate the resource", st->surface, st->plane);
            rc = -2;
            break;
        }
        size_t i = 0;
        while (i < n && !(v[i].surface == st->surface && v[i].plane == st->plane)) i++;
        if (i < n) continue;
        uint32_t now = 0;
        const int e = pd->k.seed(pd->k.ctx, st->owner, &now);
        if (e) { seed_err = e; now = st->seed + 1; }   /* unknown: grant again, always right (nothing changed: nothing uploaded) */
        if (now == st->seed) continue;
        if (nvg_grow((void **)&v, &cap, n + 1, sizeof *v)) { rc = -1; break; }
        v[n++] = (struct stale_seed){ st->owner, st->surface, st->plane, st->block, now, st->bytes };
    }
    pthread_mutex_unlock(&pd->mu);
    if (seed_err) say_once(pd, LOG_SEED, "an IOSurface's seed could not be read (errno %d): its planes are granted again at every "
                           "commit that uses them", seed_err);
    uint64_t done = 0, refused = 0; uint32_t last = 0;
    for (size_t i = 0; !rc && i < n; i++) {
        uint32_t status = UINT32_MAX, block = 0;
        const int e = pd->k.refresh(pd->k.ctx, v[i].surface, v[i].plane, v[i].bytes, &status, &block);
        if (e || status != NVGA_ST_OK) {
            refused++; if (!e) last = status;
            nvg_say(why, why_len, "IOSurface %u plane %u written by the CPU: NVGA did not update its VRAM (errno %d, status 0x%x), "
                    "the GPU would read old pixels", v[i].surface, v[i].plane, e, e ? 0u : status);
            rc = -2;
            break;
        }
        done++;
        if (v[i].block && block != v[i].block) {
            mark_stale(pd, v[i].surface, v[i].plane);
            say_once(pd, LOG_REFRESH_MOVED, "IOSurface %u plane %u: NVGA moved the plane's video memory (block %u, now %u): "
                     "its textures read memory that is no longer the surface; they must be made again", v[i].surface,
                     v[i].plane, v[i].block, block);
            nvg_say(why, why_len, "IOSurface %u plane %u: VRAM moved; recreate the resource", v[i].surface, v[i].plane);
            rc = -2;
            break;
        }
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_surface_texture *st = pd->list; st; st = st->next)
            if (!st->cpu && st->surface == v[i].surface && st->plane == v[i].plane) st->seed = v[i].seed;
        pthread_mutex_unlock(&pd->mu);
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.refreshed += done; pd->st.refresh_refused += refused; if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    free(v);
    return rc;
}

/* Another task's writes to a plane this command buffer uses (WindowServer sampling an app's drawable): NVGA says the
 * plane is not ready while a write hold of someone else is out or a CPU lock writes it. The commit waits for it, on
 * this thread, with a pause that grows from 20 us to 1 ms, up to reader_timeout_ns; then it reads the plane as it is and
 * does not wait for that plane again until NVGA says it is ready (K1 24H241 18:46: a hold of ControlCenter, whose channel
 * had faulted, made WindowServer's command buffer fail, and SkyLight then composes by CPU). The reference driver also lets a
 * reader go on after its bound.
 * Planes with a hold of this device are skipped: its own queue orders its own writes. Returns the planes waited for. */
struct wait_plane { uint32_t surface, plane; };
static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static int plane_ready(struct present_dev *pd, uint32_t surface, uint32_t plane)
{
    struct nvga_surf_state s = { .surface = surface, .plane = plane, .status = UINT32_MAX };
    const int e = pd->k.surf_state(pd->k.ctx, &s);
    return !e && s.status == NVGA_ST_OK && s.ready;
}
static int wait_foreign_writers(struct present_dev *pd, struct nvg_hz *local)
{
    struct wait_plane *v = NULL; size_t n = 0, cap = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->cpu || st->stale || nvg_hz_written(local, rid_of(st)) < 0) continue;   /* not used by this command buffer */
        uint32_t *own = own_slot(pd, st->surface, st->plane, 0);
        if (own && *own) continue;
        size_t i = 0;
        while (i < n && !(v[i].surface == st->surface && v[i].plane == st->plane)) i++;
        if (i < n) continue;
        if (nvg_grow((void **)&v, &cap, n + 1, sizeof *v)) {
            pthread_mutex_unlock(&pd->mu); free(v); return -1;
        }
        v[n++] = (struct wait_plane){ st->surface, st->plane };
    }
    pthread_mutex_unlock(&pd->mu);
    size_t busy = 0;
    for (size_t i = 0; i < n; i++) {
        const int ready = plane_ready(pd, v[i].surface, v[i].plane);
        pthread_mutex_lock(&pd->mu);
        uint32_t k = 0;
        while (k < pd->nstuck && !(pd->stuck[k].surface == v[i].surface && pd->stuck[k].plane == v[i].plane)) k++;
        const int stuck = k < pd->nstuck;
        if (stuck && ready) pd->stuck[k] = pd->stuck[--pd->nstuck];   /* the write completed after all */
        pthread_mutex_unlock(&pd->mu);
        if (!ready && !stuck) v[busy++] = v[i];   /* a stuck writer is waited for once, not at every commit */
    }
    if (!busy) { free(v); return 0; }
    const uint64_t t0 = now_ns();
    const uint64_t limit = pd->k.reader_timeout_ns ? pd->k.reader_timeout_ns : NVGA_HOLD_OPEN_TIMEOUT_NS + 500000000ull;
    uint64_t pause = 20000, timeouts = 0;
    const uint64_t waited_planes = busy;
    while (busy) {
        if (now_ns() - t0 >= limit) {
            timeouts = busy;
            say_once(pd, LOG_READER, "IOSurface %u plane %u: another task's write was still out after %llu ms; reading it as it "
                     "is", v[0].surface, v[0].plane, (unsigned long long)(limit / 1000000ull));
            break;
        }
        struct timespec ts = { 0, (long)pause };
        nanosleep(&ts, NULL);
        if (pause < 1000000) pause *= 2;
        size_t still = 0;
        for (size_t i = 0; i < busy; i++)
            if (!plane_ready(pd, v[i].surface, v[i].plane)) v[still++] = v[i];
        busy = still;
    }
    const uint64_t dt = now_ns() - t0;
    pthread_mutex_lock(&pd->mu);
    pd->st.reader_waits += waited_planes; pd->st.reader_wait_ns += dt; pd->st.reader_timeouts += timeouts;
    for (size_t i = 0; i < busy && pd->nstuck < sizeof pd->stuck / sizeof *pd->stuck; i++) {
        pd->stuck[pd->nstuck].surface = v[i].surface;
        pd->stuck[pd->nstuck++].plane = v[i].plane;
    }
    pthread_mutex_unlock(&pd->mu);
    free(v);
    return 0;
}

/* Two textures of one IOSurface plane in this process are two images over the same memory, which the queue's tracker knows
 * by their own ids, so nothing orders a command buffer that uses the plane after an earlier one of this device that wrote
 * it through another texture (VideoToolbox's conversion into a pool surface, then Unity sampling it through
 * CVMetalTextureCache: K1 15-dic, whole black frames in Angry Birds' Apple Arcade intro). Apple's driver orders IOSurface
 * users; here a command buffer with only a global memory barrier is submitted before this one whenever a plane it uses
 * has a write of this device still out: one queue, so the barrier orders everything submitted before it with everything
 * after. NVG_ALIAS_BARRIER=0 (nvg_live.h, live) leaves it out. 0, or -1 (why). */
static int alias_barrier(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    static struct nvg_live off;
    if (nvg_live_off(&off, "NVG_ALIAS_BARRIER")) return 0;
    int need = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st && !need; st = st->next) {
        if (st->cpu || st->stale || nvg_hz_written(local, rid_of(st)) < 0) continue;
        const uint32_t *own = own_slot(pd, st->surface, st->plane, 0);
        need = own && *own;
    }
    if (need && !pd->cq) { VkResult vr = VK_SUCCESS; pd->cq = nvg_cq_create(nvg_device_queue(c->d), 0, &vr); }
    struct nvg_cq *cq = pd->cq;
    if (need) pd->st.alias_barriers++;
    pthread_mutex_unlock(&pd->mu);
    if (!need) return 0;
    PFN_vkCmdPipelineBarrier bar = (PFN_vkCmdPipelineBarrier)nvg_dev_proc(c->d, "vkCmdPipelineBarrier");
    struct nvg_cmd *cb = cq && bar ? nvg_cmd_create(c->d, cq) : NULL;
    if (!cb) { nvg_say(why, why_len, "no command buffer for the barrier between two textures of one IOSurface plane"); return -1; }
    const VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
                                 VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT };
    bar(nvg_cb_vk(nvg_cmd_cb(cb)), VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    struct nvg_cb *b = nvg_cmd_cb(cb);
    nvg_cb_retain(b);
    const int r = nvg_cb_commit(b);
    nvg_cmd_release(cb);
    nvg_cb_release(b);
    if (r) { nvg_say(why, why_len, "the barrier between two textures of one IOSurface plane could not be submitted"); return -1; }
    return 0;
}

/* ---- the copy route (P2) at commit ------------------------------------------------------------------------------ */
struct p2_job { nvg_rid img, buf; VkImage image; VkBuffer buffer; uint32_t w, h, row; int written; uint64_t off; };

static void p2_region(const struct p2_job *j, VkBufferImageCopy *r)
{
    *r = (VkBufferImageCopy){ j->off, j->row, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { j->w, j->h, 1 } };
}

/* every copy-route texture the command buffer uses: copied in from the plane in a command buffer of presentation's own,
 * submitted (its place on the device's queue fixed) before this one, so the image's first use here sees the plane's
 * bytes; every one it wrote: copied back to the plane at its end, which makes the plane's buffer written too (collect
 * then holds the plane as for any write). After refresh_used and the reader wait: the plane is current. 0, or -1 (why) */
static int p2_copies(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct p2_job *j = NULL; size_t n = 0, cap = 0;
    cpu_sources_refresh(pd, local);
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (!st->copy || st->stale) continue;
        const int w = nvg_hz_written(local, st->tex->rid);
        if (w < 0) continue;   /* not used by this command buffer */
        if (nvg_grow((void **)&j, &cap, n + 1, sizeof *j)) { pthread_mutex_unlock(&pd->mu); free(j); nvg_say(why, why_len, "no memory"); return -1; }
        j[n++] = (struct p2_job){ st->tex->rid, st->buf->rid, st->tex->image, st->buf->buffer, st->tex->desc.width,
                                  st->tex->desc.height, st->row_texels, w == 1, 0 };
    }
    for (struct nvg_buffer_view *v = pd->views; v; v = v->next) {
        const int w = nvg_hz_written(local, v->tex->rid);
        if (w < 0) continue;
        if (nvg_grow((void **)&j, &cap, n + 1, sizeof *j)) { pthread_mutex_unlock(&pd->mu); free(j); nvg_say(why, why_len, "no memory"); return -1; }
        j[n++] = (struct p2_job){ v->tex->rid, v->buf->rid, v->tex->image, v->buf->buffer, v->tex->desc.width,
                                  v->tex->desc.height, v->row_texels, w == 1, v->off };
    }
    if (n && !pd->cq) {
        VkResult vr = VK_SUCCESS;
        pd->cq = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    }
    struct nvg_cq *cq = pd->cq;
    pthread_mutex_unlock(&pd->mu);
    if (!n) return 0;
    if (!cq) { free(j); nvg_say(why, why_len, "the copy route has no queue"); return -1; }
    PFN_vkCmdCopyBufferToImage in = (PFN_vkCmdCopyBufferToImage)nvg_dev_proc(d, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer back = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    if (!in || !back) { free(j); nvg_say(why, why_len, "the driver has no buffer/image copies"); return -1; }
    /* in: one command buffer for all of them, without the commit hooks (it is presentation's own: no holds, no copies) */
    struct nvg_cmd *ci = nvg_cmd_create(d, cq);
    if (!ci) { free(j); nvg_say(why, why_len, "no command buffer for the copies in"); return -1; }
    int rc = 0;
    for (size_t i = 0; i < n && !rc; i++) {
        const struct nvg_hz_use u[2] = { { j[i].img, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
                                         { j[i].buf, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 } };
        if (nvg_cmd_point(ci, u, 2)) { rc = -1; break; }
        VkBufferImageCopy r; p2_region(&j[i], &r);
        in(nvg_cb_vk(nvg_cmd_cb(ci)), j[i].buffer, j[i].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    }
    struct nvg_cb *cb = nvg_cmd_cb(ci);
    nvg_cb_retain(cb);
    if (!rc && nvg_cb_commit(cb)) rc = -1;
    nvg_cmd_release(ci);
    if (!rc) nvg_cb_wait_submitted(cb);   /* before this command buffer is: the queue's tracker has the copies' writes */
    nvg_cb_release(cb);
    if (rc) { free(j); nvg_say(why, why_len, "the copies in from the IOSurface planes could not be recorded"); return -1; }
    /* back: at the end of this command buffer, for the textures it wrote */
    uint64_t outs = 0;
    for (size_t i = 0; i < n; i++) {
        if (!j[i].written) continue;
        const struct nvg_hz_use u[2] = { { j[i].img, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                         { j[i].buf, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
        if (nvg_cmd_point(c, u, 2)) { free(j); nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); return -1; }
        VkBufferImageCopy r; p2_region(&j[i], &r);
        back(nvg_cb_vk(nvg_cmd_cb(c)), j[i].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, j[i].buffer, 1, &r);
        outs++;
    }
    free(j);
    pthread_mutex_lock(&pd->mu);
    pd->st.copies_in += n; pd->st.copies_out += outs;
    pthread_mutex_unlock(&pd->mu);
    return 0;
}

/* ---- route P3: a private image the CPU keeps in step with the plane ------------------------------------------------ */
/* Nothing here asks NVGA for anything: the image is the device's own memory (nvg_texture_create), the plane is reached
 * through the IOSurface's own lock (struct nvg_present_kernel.cpu_begin/cpu_end), like the reference driver's private surfaces.
 *   in : before a command buffer that uses the image, when the plane's seed is not the one the image was last in step
 *        with (or never was): the plane's rows are copied to a staging buffer under a read lock, and from it into the
 *        image by a command buffer of presentation's own, submitted before the user's (like route P2).
 *   out: at the end of a command buffer that wrote the image: its pixels are copied to a staging buffer; when the
 *        command buffer has completed, they are copied to the plane's pages under a write lock, and the seed the unlock
 *        left is the image's own (so the next use does not copy them back in).
 * The image is shared by every texture of the same (surface, plane, descriptor), and kept for a while after the last
 * (CoreAnimation wraps the same surfaces every frame). The image holds a reference to the IOSurface as long as it lives. */
#define P3_KEEP_BYTES (64ull << 20)

static uint64_t p3_bytes(const struct nvg_surface_texture *st) { return (uint64_t)st->width * st->bpe * st->height; }

/* The P3 import of a plane's pages (nvg_args.c, the args package; a build without it keeps the CPU copies) */
int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, struct nvg_buffer **out, struct nvg_nocopy **nc,
                           char *why, size_t why_len) __attribute__((weak));
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *ctx),
                             void *ctx) __attribute__((weak));
struct p3_unpin { void (*release)(void *, void *); void *ctx, *owner; };
void nvg_args_nocopy_internal(struct nvg_device *d, struct nvg_nocopy *nc) __attribute__((weak));
static void p3_unpinned(void *x)
{
    struct p3_unpin *u = x;
    if (u->release && u->owner) u->release(u->ctx, u->owner);
    free(u);
}
static int p3_direct_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("NVG_P3_DIRECT"); on = !(e && e[0] == '0'); }
    return on;
}
/* Under the plane's lock (base: where it is now). 1 when st->hbuf holds the plane's pages at that address, for copies
 * by the GPU straight from or to them; 0 when the copies go through the CPU (refused once, and logged once). */
static int p3_direct(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st, void *base)
{
    if (!p3_direct_on() || !nvg_args_buffer_nocopy || !nvg_args_nocopy_destroy || !base) return 0;
    pthread_mutex_lock(&pd->mu);
    int state = st->hstate; void *hb = st->hbase;
    pthread_mutex_unlock(&pd->mu);
    if (state < 0) return 0;
    if (state > 0 && hb == base) return 1;
    if (state > 0) return 0;   /* the surface is mapped somewhere else now: the import names other pages (CPU copies) */
    const uint64_t al = d->caps.host_pointer_alignment;
    char why[160] = "";
    int ok = 0;
    struct nvg_buffer *b = NULL; struct nvg_nocopy *nc = NULL;
    const uint64_t last = (uint64_t)st->row_bytes * (st->height - 1) + (uint64_t)st->width * st->bpe;
    if (!al || (al & (al - 1)) || st->row_bytes % st->bpe) nvg_say(why, sizeof why, "rows of %u bytes, %u a texel, pages of %llu",
                                                               st->row_bytes, st->bpe, (unsigned long long)al);
    else {
        const uintptr_t lo = (uintptr_t)base & ~(uintptr_t)(al - 1), hi = ((uintptr_t)base + last + al - 1) & ~(uintptr_t)(al - 1);
        if (!(nvg_args_buffer_nocopy(d, (void *)lo, (uint64_t)(hi - lo), &b, &nc, why, sizeof why)) && b) {
            ok = 1;
            if (nvg_args_nocopy_internal) nvg_args_nocopy_internal(d, nc);   /* dropped and made again here on a rebuild */
            pthread_mutex_lock(&pd->mu);
            st->hbuf = b; st->hnc = nc; st->hbase = base; st->hoff = (uint64_t)((uintptr_t)base - lo); st->hstate = 1;
            pthread_mutex_unlock(&pd->mu);
        }
    }
    if (!ok) {
        pthread_mutex_lock(&pd->mu);
        st->hstate = -1; pd->st.cpu_direct_refused++;
        pthread_mutex_unlock(&pd->mu);
        say_once(pd, LOG_CPU_DIRECT_NO, "IOSurface %u plane %u: the CPU route copies by the CPU: its pages could not be "
                 "imported (%s)", st->surface, st->plane, why);
        return 0;
    }
    say_once(pd, LOG_CPU_DIRECT, "IOSurface %u plane %u: the CPU route without CPU copies (the GPU copies from and to the "
             "plane's own pages)", st->surface, st->plane);
    return 1;
}

/* frees an image no list holds (the GPU may still use it: the textures package defers the release) */
static void st_free_memory(struct nvg_device *d, struct nvg_surface_texture *st);
static void p3_free(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st)
{
    if (st->copy) {   /* a P2 image, kept idle: its resources and the import's memory after them */
        nvg_texture_destroy(d, st->tex);
        if (st->buf) nvg_buffer_destroy(d, st->buf);
        if (pd->k.surface_release && st->owner) pd->k.surface_release(pd->k.ctx, st->owner);
        st_free_memory(d, st);
        return;
    }
    if (st->tex) nvg_texture_destroy(d, st->tex);
    if (st->hbuf) {   /* the imported pages: the IOSurface is let go once the GPU is done with them, not before */
        struct p3_unpin *u = malloc(sizeof *u);
        if (u) {
            *u = (struct p3_unpin){ pd->k.surface_release, pd->k.ctx, st->owner };
            nvg_args_nocopy_destroy(d, st->hbuf, st->hnc, p3_unpinned, u);
            free(st);
            return;
        }
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to wait for the GPU with: wait for it here */
        nvg_args_nocopy_destroy(d, st->hbuf, st->hnc, NULL, NULL);
    }
    if (pd->k.surface_release && st->owner) pd->k.surface_release(pd->k.ctx, st->owner);
    free(st);
}

/* the idle images the cache lets go of: the old ones, and the oldest while there are too many or they weigh too much.
 * force: all of them. Unlinked under the lock, freed after it. */
static void p3_evict(struct nvg_device *d, struct present_dev *pd, int force)
{
    struct nvg_surface_texture *gone = NULL;
    const uint64_t now = now_ns();
    pthread_mutex_lock(&pd->mu);
    for (;;) {
        uint32_t idle = 0; uint64_t bytes = 0;
        struct nvg_surface_texture **oldest = NULL;
        struct nvg_surface_texture **victim = NULL;
        for (struct nvg_surface_texture **pp = &pd->list; *pp; pp = &(*pp)->next) {
            struct nvg_surface_texture *x = *pp;
            if (!(x->cpu || x->copy) || x->users) continue;
            idle++; bytes += p3_bytes(x);
            if (!oldest || x->idle_ns < (*oldest)->idle_ns) oldest = pp;
            if (!victim && (force || x->stale || now - x->idle_ns >= NVG_PRESENT_P3_KEEP_NS)) victim = pp;
        }
        if (!victim && oldest && (idle > NVG_PRESENT_P3_KEEP_MAX || bytes > P3_KEEP_BYTES)) victim = oldest;
        if (!victim) break;
        struct nvg_surface_texture *x = *victim;
        *victim = x->next;
        x->next = gone; gone = x;
        pd->st.textures--; pd->st.cpu_evicted++;
        if (x->copy) pd->st.copy_textures--;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) { struct nvg_surface_texture *x = gone; gone = x->next; p3_free(d, pd, x); }
}

static void p3_free_all(struct nvg_device *d, struct present_dev *pd)
{
    struct nvg_surface_texture *gone = NULL;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture **pp = &pd->list; *pp;) {
        struct nvg_surface_texture *x = *pp;
        if (!x->cpu && !x->copy) { pp = &x->next; continue; }
        *pp = x->next; x->next = gone; gone = x; pd->st.textures--;
        if (x->copy) pd->st.copy_textures--;
    }
    pthread_mutex_unlock(&pd->mu);
    while (gone) { struct nvg_surface_texture *x = gone; gone = x->next; p3_free(d, pd, x); }
}

static void p3_trim(struct nvg_device *d, struct present_dev *pd) { p3_evict(d, pd, 0); }

static void p3_unuse(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st)
{
    pthread_mutex_lock(&pd->mu);
    if (st->users && !--st->users) st->idle_ns = now_ns();
    pthread_mutex_unlock(&pd->mu);
    p3_trim(d, pd);
}

static int same_desc(const struct nvg_texture_desc *a, const struct nvg_texture_desc *b)
{
    return a->type == b->type && a->pixel_format == b->pixel_format && a->width == b->width && a->height == b->height &&
           a->depth == b->depth && a->mip_levels == b->mip_levels && a->array_length == b->array_length &&
           a->sample_count == b->sample_count && a->usage == b->usage && a->storage == b->storage && a->swizzle == b->swizzle;
}

static int p3_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
                     const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, const char *prior,
                     struct nvg_surface_texture **out, char *why, size_t why_len)
{
    *out = NULL;
    uint32_t vk = 0, bpe = 0, bw = 0, bh = 0; const char *name = "?";
    if (!p->owner) { nvg_say(why, why_len, "the plane has no IOSurface to lock"); return -1; }
    /* V9: a protected surface has no pages this process can lock, so the CPU route can never carry its pixels. The
     * texture is still made (SkyLight aborts on nil, as with any texture of this route); a command buffer that uses it
     * fails, as the reference driver's does, and both say that the surface is a protected one */
    if (p->no_cpu && k->log) {
        char line[768];
        snprintf(line, sizeof line, "IOSurface %u plane %u has no CPU mapping in this process (a protected surface) and its "
                 "video memory was refused (%.512s): command buffers that use it fail", p->surface, p->plane, prior ? prior : "?");
        k->log(k->ctx, line);
    }
    if (desc->type != NVG_TEX_2D || desc->depth > 1 || desc->mip_levels > 1 || desc->array_length > 1 || desc->sample_count > 1) {
        nvg_say(why, why_len, "only a 2D texture of one mip level, one slice and one sample"); return -1;
    }
    if (nvg_present_format(desc->pixel_format, &vk, &bpe, &bw, &bh, &name) || !vk || bw != 1 || bh != 1 || !bpe) {
        nvg_say(why, why_len, "pixel format %u has no plain texel to copy by rows", desc->pixel_format); return -1;
    }
    /* a texel of another size reads the plane's rows as Metal does (another format of the same bytes): exactly the plane's
     * row, a whole number of texels in its pitch */
    if (p->bytes_per_element && p->bytes_per_element != bpe &&
        ((uint64_t)desc->width * bpe != (uint64_t)p->width * p->bytes_per_element || p->bytes_per_row % bpe)) {
        nvg_say(why, why_len, "%s has %u bytes a texel, the plane %u", name, bpe, p->bytes_per_element); return -1;
    }
    if (!desc->width || !desc->height || (uint64_t)desc->width * bpe > p->bytes_per_row || desc->height > p->height ||
        (p->alloc && p->offset + (uint64_t)p->bytes_per_row * desc->height > p->alloc)) {
        nvg_say(why, why_len, "%s %ux%u does not fit the plane (%u bytes a row x %u)", name, desc->width, desc->height,
                p->bytes_per_row, p->height);
        return -1;
    }
    /* the same surface, plane and descriptor: the image is shared (live, or cached after its last texture) */
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *x = pd->list; x; x = x->next)
        if (x->cpu && x->surface == p->surface && x->plane == p->plane && x->row_bytes == p->bytes_per_row &&
            same_desc(&x->tex->desc, desc)) {
            x->users++;
            pd->st.cpu_shared++;
            pthread_mutex_unlock(&pd->mu);
            *out = x;
            return 0;
        }
    pthread_mutex_unlock(&pd->mu);
    p3_trim(d, pd);
    struct nvg_texture *t = NULL;
    int r = nvg_texture_create(d, desc, &t, why, why_len);
    if (r || !t) {
        /* no memory for the image (the reference driver's texrc_give_back_all): the cache's idle images go back first, then once more */
        p3_evict(d, pd, 1);
        nvg_device_collect(d);
        t = NULL;
        r = nvg_texture_create(d, desc, &t, why, why_len);
    }
    if (r || !t) return r ? r : -1;
    struct nvg_surface_texture *st = calloc(1, sizeof *st);
    if (!st) { nvg_texture_destroy(d, t); nvg_say(why, why_len, "no memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    st->tex = t; st->cpu = 1; st->users = 1; st->surface = p->surface; st->plane = p->plane; st->owner = p->owner;
    st->row_bytes = p->bytes_per_row; st->width = desc->width; st->height = desc->height; st->bpe = bpe;
    st->bytes = (uint64_t)p->bytes_per_row * desc->height;
    if (k->surface_retain) k->surface_retain(k->ctx, p->owner);
    pthread_mutex_lock(&pd->mu);
    st->next = pd->list; pd->list = st;
    pd->st.textures++; pd->st.cpu_textures++;
    pthread_mutex_unlock(&pd->mu);
    if (k->log) {   /* every surface on this route, with what the others said (NVG-ACC's log) */
        char line[768];
        snprintf(line, sizeof line, "IOSurface %u plane %u %s %ux%u: by the CPU route (a private image the CPU keeps in step); "
                 "NVGA's routes: %s", p->surface, p->plane, name, desc->width, desc->height, prior && prior[0] ? prior : "not attached");
        k->log(k->ctx, line);
    }
    *out = st;
    return 0;
}

/* ---- P3 at commit ---- */
struct p3_out { struct nvg_surface_texture *st; struct nvg_buffer *b; int locked; };   /* locked: direct, the write lock is out */
struct p3_after { void (*fn)(void *); void *ctx; };
struct p3_cmd {                         /* the command buffer's P3 work after the GPU (slot NVG_EXT_PRESENT of the command) */
    atomic_int refs;                    /* the command (until released) and the completion handler */
    struct nvg_device *d;
    struct present_dev *pd;             /* referenced for the life of this */
    struct p3_out *outs; size_t nouts, capouts;
    struct p3_after *after; size_t nafter, capafter;
    int armed;
};

static void p3cmd_unref(struct p3_cmd *pc)
{
    if (atomic_fetch_sub(&pc->refs, 1) != 1) return;
    for (size_t i = 0; i < pc->nouts; i++) {   /* the command buffer never ran: no pixels to copy, the images are let go */
        struct nvg_surface_texture *st = pc->outs[i].st;
        if (pc->outs[i].locked) {   /* a direct copy out that never ran: its lock goes, and the plane is read in again */
            uint32_t a0 = 0;
            pc->pd->k.cpu_end(pc->pd->k.ctx, st->owner, st->plane, 1, &a0);
            pthread_mutex_lock(&pc->pd->mu); st->synced = 0; pthread_mutex_unlock(&pc->pd->mu);
        }
        if (pc->outs[i].b) nvg_buffer_destroy(pc->d, pc->outs[i].b);
        pthread_mutex_lock(&pc->pd->mu); if (st->outs_inflight) st->outs_inflight--; pthread_mutex_unlock(&pc->pd->mu);
        p3_unuse(pc->d, pc->pd, pc->outs[i].st);
    }
    free(pc->outs); free(pc->after);
    struct present_dev *pd = pc->pd;
    free(pc);
    pd_unref(pd);
}
static void *p3cmd_make(struct nvg_cmd *c)
{
    struct present_dev *pd = pd_of(c->d, 0);
    struct p3_cmd *pc = pd ? calloc(1, sizeof *pc) : NULL;
    if (!pc) return NULL;
    atomic_init(&pc->refs, 1);
    atomic_fetch_add(&pd->refs, 1);
    pc->d = c->d; pc->pd = pd;
    return pc;
}
static void p3cmd_release(struct nvg_cmd *c, void *p) { (void)c; p3cmd_unref(p); }

int nvg_present_after_out(struct nvg_cmd *c, void (*fn)(void *), void *ctx)
{
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, p3cmd_make, p3cmd_release);
    if (!pc || nvg_grow((void **)&pc->after, &pc->capafter, pc->nafter + 1, sizeof *pc->after)) return -1;
    pc->after[pc->nafter++] = (struct p3_after){ fn, ctx };
    return 0;
}

/* After this process's own write lock (the copy out): the generation that write left is the image's own, so the next
 * use does not read the pixels back in (ABI 1.5). A write of someone else in between is lost to this read only if it
 * came between the unlock and here, and then the seed or the residency still shows it. */
static void p3_own_gen(struct present_dev *pd, struct nvg_surface_texture *st)
{
    struct nvga_surf_state ss = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
    const int e = pd->k.surf_state ? pd->k.surf_state(pd->k.ctx, &ss) : -1;
    pthread_mutex_lock(&pd->mu);
    if (!e && ss.status == NVGA_ST_OK && ss.gen_valid) { st->gen = ss.gen; st->gen_known = 1; } else st->gen_known = 0;
    pthread_mutex_unlock(&pd->mu);
}

size_t nvg_present_cpu_outs(struct nvg_cmd *c)
{
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, NULL, NULL);
    return pc ? pc->nouts : 0;
}

/* the command buffer has completed: the images it wrote go to the planes' pages, then the work queued after them */
static void p3_done(void *ctx, struct nvg_cb *cb)
{
    struct p3_cmd *pc = ctx;
    struct present_dev *pd = pc->pd;
    const int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    uint64_t outs = 0, bytes = 0, failed = 0, directs = 0;
    for (size_t i = 0; i < pc->nouts; i++) {
        struct nvg_surface_texture *st = pc->outs[i].st;
        struct nvg_buffer *b = pc->outs[i].b;
        int good = 0;
        if (pc->outs[i].locked) {   /* direct: the GPU wrote the pages; the unlock moves the seed to the pixels' own */
            uint32_t after = 0;
            const int e2 = pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &after);
            p3_own_gen(pd, st);
            pthread_mutex_lock(&pd->mu);
            if (ok && !e2) { st->seed = after; st->synced = 1; } else st->synced = 0;
            pthread_mutex_unlock(&pd->mu);
            if (ok) { good = 1; outs++; directs++; bytes += (uint64_t)st->width * st->bpe * st->height; }
        } else if (ok) {
            void *base = NULL;
            const int e = pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 1, &base);
            if (e || !base)
                say_once(pd, LOG_CPU_OUT, "IOSurface %u plane %u: the CPU could not lock the plane to write the GPU's pixels "
                         "(errno %d%s): they are not in the surface", st->surface, st->plane, e,
                         e == EFAULT ? ", no CPU mapping: a protected surface" : "");
            else {
                const size_t tight = (size_t)st->width * st->bpe;
                for (uint32_t y = 0; y < st->height; y++)
                    memcpy((char *)base + (size_t)y * st->row_bytes, (const char *)b->contents + (size_t)y * tight, tight);
                uint32_t after = 0;
                const int e2 = pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &after);
                p3_own_gen(pd, st);
                pthread_mutex_lock(&pd->mu);
                if (!e2) { st->seed = after; st->synced = 1; } else st->synced = 0;   /* seed unknown: copy it back in next */
                pthread_mutex_unlock(&pd->mu);
                good = 1; outs++; bytes += (uint64_t)tight * st->height;
            }
        }
        if (!good) {
            failed++;
            pthread_mutex_lock(&pd->mu); st->synced = 0; pthread_mutex_unlock(&pd->mu);
        }
        if (b) nvg_buffer_destroy(pc->d, b);
        pthread_mutex_lock(&pd->mu); if (st->outs_inflight) st->outs_inflight--; pthread_mutex_unlock(&pd->mu);
        p3_unuse(pc->d, pd, st);
    }
    pc->nouts = 0;
    pthread_mutex_lock(&pd->mu);
    pd->st.cpu_outs += outs; pd->st.cpu_out_bytes += bytes; pd->st.cpu_out_failed += failed; pd->st.cpu_direct_out += directs;
    pthread_mutex_unlock(&pd->mu);
    for (size_t i = 0; i < pc->nafter; i++) pc->after[i].fn(pc->after[i].ctx);
    pc->nafter = 0;
    p3cmd_unref(pc);
}

struct p3_job { struct nvg_surface_texture *st; int written, upload; uint32_t seed_now; struct nvg_buffer *b; };

/* The P3 images the command buffer uses: copied in from their planes (those whose seed moved, in a command buffer of
 * presentation's own submitted before this one) and, for those it wrote, copied to a staging buffer at its end. 0, or -1 */
static int p3_copies(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct p3_job *j = NULL; size_t n = 0, cap = 0;
    int rc = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (!st->cpu || !st->users) continue;
        const int w = nvg_hz_written(local, st->tex->rid);
        if (w < 0) continue;   /* not used by this command buffer */
        if (nvg_grow((void **)&j, &cap, n + 1, sizeof *j)) { rc = -1; break; }
        st->users++;           /* kept for the command buffer, and for its copy out */
        j[n++] = (struct p3_job){ st, w == 1, 0, 0, NULL };
    }
    pthread_mutex_unlock(&pd->mu);
    if (rc) { for (size_t i = 0; i < n; i++) p3_unuse(d, pd, j[i].st); free(j); nvg_say(why, why_len, "no memory"); return -1; }
    if (!n) return 0;
    PFN_vkCmdCopyBufferToImage in = (PFN_vkCmdCopyBufferToImage)nvg_dev_proc(d, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer back = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    if (!in || !back) { rc = -1; nvg_say(why, why_len, "the driver has no buffer/image copies"); goto done; }
    struct nvg_cmd *ci = NULL;
    uint64_t ups = 0, upbytes = 0, directs = 0;
    for (size_t i = 0; i < n && !rc; i++) {   /* in: the plane's rows into a staging buffer, then into the image */
        struct nvg_surface_texture *st = j[i].st;
        uint32_t now = 0;
        const int se = pd->k.seed(pd->k.ctx, st->owner, &now);
        pthread_mutex_lock(&pd->mu);
        /* The seed moves only with a CPU write. A plane an app's GPU wrote (a hold retired, SURF_DIRTY) is new content with
         * the seed where it was: NVGA says so as "only the video memory is valid"; the CPU lock below pages it off, which
         * makes the system copy valid again, so the next use is skipped until the next GPU write. The reference driver does the same with
         * a generation it bumps at each publication (plugin NVMTLObjects.m nvmtlSurfaceIn: seed AND vram gen). A page-off
         * by a third party between two uses hides one write: NVGA has no generation to tell it by. */
        struct nvga_surf_state ss = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
        const int ste = pd->k.surf_state ? pd->k.surf_state(pd->k.ctx, &ss) : -1;
        const int gpu_newer = !ste && ss.status == NVGA_ST_OK && (ss.valid & NVGA_VALID_VRAM) && !(ss.valid & NVGA_VALID_SYS);
        /* audit 14-dic: NVGA's write generation (ABI 1.5) moves with every write it hears of and never goes back, so a
         * write a third party's page-off made look old (both copies valid) is still seen */
        static struct nvg_live gen_live;   /* NVG_P3_GEN=0 (nvg_live.h, live): the seed alone decides (as before ABI 1.5) */
        const int gen_off = nvg_live_off(&gen_live, "NVG_P3_GEN");
        /* K1 0648 (flicker in every window): gen moves when a writer's hold opens, before its GPU has written; read then,
         * the pages are the old frame and the image kept them. While a write is outstanding (ready 0) only the seed and
         * the residency decide, and gen is not taken as the image's: the next use after the write reads it in. */
        const int gen_ok = !gen_off && !ste && ss.status == NVGA_ST_OK && ss.gen_valid && ss.ready;
        /* K1 0648: this process's own copy out in flight (the direct route takes its write lock at commit) moves gen
         * before its pixels are in the pages; reading them in then put an older frame over the image (QuickTime's
         * progress bar went back and forth, Angry Birds' video flickered again): only a seed change counts then */
        const int gen_moved = gen_ok && !st->outs_inflight && (!st->gen_known || ss.gen != st->gen);
        j[i].upload = !st->synced || se || now != st->seed || gpu_newer || gen_moved;
        const unsigned long long gen_was = (unsigned long long)st->gen;
        const uint32_t why_up = (!st->synced) | (se ? 2u : 0) | (now != st->seed ? 4u : 0) | (gpu_newer ? 8u : 0) | (gen_moved ? 16u : 0) |
                                (gen_ok ? 32u : 0) | (st->outs_inflight ? 64u : 0) | (!ste && ss.ready ? 128u : 0);
        if (gen_ok && !st->outs_inflight) { st->gen = ss.gen; st->gen_known = 1; } else if (!gen_ok) st->gen_known = 0;
        pthread_mutex_unlock(&pd->mu);
        j[i].seed_now = now;
        if (!j[i].upload) continue;
        const uint64_t bytes = p3_bytes(st);
        void *base = NULL;
        const int e = pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 0, &base);
        if (e || !base) {
            const char *prot = e == EFAULT ? " (no CPU mapping: a protected surface)" : "";   /* V9 */
            say_once(pd, LOG_CPU_IN, "IOSurface %u plane %u: the CPU could not lock the plane to read it (errno %d%s): the "
                     "command buffer that uses it is refused", st->surface, st->plane, e, prot);
            nvg_say(why, why_len, "IOSurface %u plane %u: the CPU could not lock the plane (errno %d%s)", st->surface, st->plane, e, prot);
            rc = -1; break;
        }
        /* the lock paged the plane off (its system copy is the newest): the GPU reads the pages themselves, or the CPU
         * copies them to a staging buffer */
        const int direct = p3_direct(d, pd, st, base);
        if (!direct) {
            int r = nvg_buffer_create_staging(d, bytes, &j[i].b);   /* every row is copied in below */
            if (r || !j[i].b) {
                uint32_t a0 = 0;
                pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 0, &a0);
                nvg_say(why, why_len, "no memory for the %llu bytes of IOSurface %u plane %u", (unsigned long long)bytes,
                        st->surface, st->plane);
                rc = -1; break;
            }
            const size_t tight = (size_t)st->width * st->bpe;
            for (uint32_t y = 0; y < st->height; y++)
                memcpy((char *)j[i].b->contents + (size_t)y * tight, (const char *)base + (size_t)y * st->row_bytes, tight);
        }
        {   /* NVG_P3_TRACE=0 file (nvg_live.h, live): one line per read-in, its reasons and whether the pages it read are
             * all zero (never written: alpha 0 too), to find which surface brings black frames in */
            static struct nvg_live tr;
            if (pd->k.log && nvg_live_off(&tr, "NVG_P3_TRACE")) {
                int zero = 1;
                for (uint32_t k = 0; k < 16 && zero; k++) {
                    const uint8_t *r = (const uint8_t *)base + (size_t)((uint64_t)st->height * k / 16) * st->row_bytes;
                    for (uint32_t x = 0; x < 16 && zero; x++) {
                        const size_t o = (size_t)((uint64_t)st->width * x / 16) * st->bpe;
                        for (uint32_t b = 0; b < st->bpe; b++) if (r[o + b]) { zero = 0; break; }
                    }
                }
                char t[256];
                struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
                snprintf(t, sizeof t, "P3TRACE t=%lld.%03ld surf %u plane %u %ux%u in: why 0x%x (1 unsynced 2 seed-err 4 seed 8 vram-newer "
                         "16 gen 32 gen-ok 64 out-inflight 128 ready) seed %u->%u gen %llu->%llu %s", (long long)ts.tv_sec,
                         ts.tv_nsec / 1000000, st->surface, st->plane, st->width, st->height, why_up, st->seed, now,
                         gen_was, (unsigned long long)ss.gen, zero ? "ZERO" : "data");
                pd->k.log(pd->k.ctx, t);
            }
        }
        uint32_t after = 0;
        pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 0, &after);
        struct nvg_buffer *src = direct ? st->hbuf : j[i].b;
        if (!ci) {
            pthread_mutex_lock(&pd->mu);
            if (!pd->cq) { VkResult vr = VK_SUCCESS; pd->cq = nvg_cq_create(nvg_device_queue(d), 0, &vr); }
            struct nvg_cq *cq = pd->cq;
            pthread_mutex_unlock(&pd->mu);
            ci = cq ? nvg_cmd_create(d, cq) : NULL;
            if (!ci) { nvg_say(why, why_len, "no command buffer for the copies in"); rc = -1; break; }
        }
        const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST },
                                         { src->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 } };
        if (nvg_cmd_point(ci, u, 2)) { nvg_say(why, why_len, "the copy in from an IOSurface plane could not be recorded"); rc = -1; break; }
        const VkBufferImageCopy rg = { direct ? st->hoff : 0, direct ? st->row_bytes / st->bpe : 0, 0,
                                       { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { st->width, st->height, 1 } };
        in(nvg_cb_vk(nvg_cmd_cb(ci)), src->buffer, st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
        ups++; upbytes += bytes; directs += (uint64_t)direct;
    }
    if (ci) {
        struct nvg_cb *cb = nvg_cmd_cb(ci);
        nvg_cb_retain(cb);
        if (!rc && nvg_cb_commit(cb)) { rc = -1; nvg_say(why, why_len, "the copies in from the IOSurface planes could not be submitted"); }
        nvg_cmd_release(ci);
        /* No wait for its submission: it is committed before this command buffer (we are in its commit hook) and has no
         * waits, so the submit thread, which walks command buffers in arrival order, prepares it first (the queue's tracker
         * has the copies' writes when this one is resolved) and usually hands both to the same vkQueueSubmit2. */
        nvg_cb_release(cb);
    }
    for (size_t i = 0; i < n; i++) {          /* the staging of the copies in is done with (released after the GPU) */
        if (j[i].b) { nvg_buffer_destroy(d, j[i].b); j[i].b = NULL; }
        if (!rc && j[i].upload) {
            pthread_mutex_lock(&pd->mu);
            j[i].st->seed = j[i].seed_now; j[i].st->synced = 1;
            pthread_mutex_unlock(&pd->mu);
        }
    }
    pthread_mutex_lock(&pd->mu);
    pd->st.cpu_uploads += ups; pd->st.cpu_upload_bytes += upbytes; pd->st.cpu_direct_in += directs;
    pthread_mutex_unlock(&pd->mu);
    if (rc) goto done;
    /* out: for each image this command buffer wrote, to a staging buffer at its end; the handler does the rest */
    for (size_t i = 0; i < n && !rc; i++) {
        if (!j[i].written) continue;
        struct nvg_surface_texture *st = j[i].st;
        struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, p3cmd_make, p3cmd_release);
        struct nvg_buffer *b = NULL;
        if (!pc || nvg_grow((void **)&pc->outs, &pc->capouts, pc->nouts + 1, sizeof *pc->outs)) {
            nvg_say(why, why_len, "no memory for the copy of IOSurface %u plane %u back to its pages", st->surface, st->plane);
            rc = -1; break;
        }
        /* straight to the plane's pages: the write lock is taken now (its page-off lands before the GPU's write, not
         * after it) and let go when the command buffer has completed, which moves the seed */
        void *base = NULL;
        if (st->hstate >= 0 && p3_direct_on() && nvg_args_buffer_nocopy &&
            !pd->k.cpu_begin(pd->k.ctx, st->owner, st->plane, 1, &base)) {
            if (base && p3_direct(d, pd, st, base)) {
                const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                                 { st->hbuf->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
                if (nvg_cmd_point(c, u, 2)) {
                    uint32_t a0 = 0;
                    pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &a0);
                    nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); rc = -1; break;
                }
                const VkBufferImageCopy rg = { st->hoff, st->row_bytes / st->bpe, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                                               { 0, 0, 0 }, { st->width, st->height, 1 } };
                back(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, st->hbuf->buffer, 1, &rg);
                pthread_mutex_lock(&pd->mu); st->users++; st->outs_inflight++; pthread_mutex_unlock(&pd->mu);
                pc->outs[pc->nouts++] = (struct p3_out){ st, NULL, 1 };
                continue;
            }
            uint32_t a0 = 0;
            pd->k.cpu_end(pd->k.ctx, st->owner, st->plane, 1, &a0);   /* the seed moves: the next use copies it in again */
            pthread_mutex_lock(&pd->mu); st->synced = 0; pthread_mutex_unlock(&pd->mu);
        }
        if (nvg_buffer_create_staging(d, p3_bytes(st), &b) || !b) {   /* the GPU copy writes all of it */
            nvg_say(why, why_len, "no memory for the copy of IOSurface %u plane %u back to its pages", st->surface, st->plane);
            rc = -1; break;
        }
        const struct nvg_hz_use u[2] = { { st->tex->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC },
                                         { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
        if (nvg_cmd_point(c, u, 2)) { nvg_buffer_destroy(d, b); nvg_say(why, why_len, "the copy back to an IOSurface plane could not be recorded"); rc = -1; break; }
        const VkBufferImageCopy rg = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { st->width, st->height, 1 } };
        back(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b->buffer, 1, &rg);
        pthread_mutex_lock(&pd->mu); st->users++; st->outs_inflight++; pthread_mutex_unlock(&pd->mu);   /* the copy out's own use */
        pc->outs[pc->nouts++] = (struct p3_out){ st, b, 0 };
    }
done:
    for (size_t i = 0; i < n; i++) {
        if (j[i].b) nvg_buffer_destroy(d, j[i].b);
        p3_unuse(d, pd, j[i].st);        /* this function's use; a queued copy out took its own */
    }
    free(j);
    return rc ? -1 : 0;
}

static int commit_main(struct nvg_cmd *c, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return 0;
    pthread_mutex_lock(&pd->mu);
    const int any = pd->attached && (pd->list || pd->views || pd->cpu_sources);
    pthread_mutex_unlock(&pd->mu);
    if (!any) return 0;
    struct nvg_cb *cb = nvg_cmd_cb(c);
    struct nvg_hz *local = nvg_cb_hazards(cb);
    if (!local) return -1;
    const int fr = refresh_used(pd, local, why, why_len);
    if (fr) return fr;
    const int wr = wait_foreign_writers(pd, local);
    if (wr) {
        nvg_say(why, why_len, "no memory to wait for the IOSurface writers");
        return wr;
    }
    if (alias_barrier(pd, c, local, why, why_len)) return -2;
    if (p2_copies(pd, c, local, why, why_len)) return -2;   /* the hook fails the command buffer with why */
    if (p3_copies(pd, c, local, why, why_len)) return -2;
    struct nvg_present_record *recs = NULL; size_t nrecs = 0, n = 0;
    struct held *h = NULL; uint32_t *blocks = NULL;
    if (collect(pd, local, &recs, &nrecs, &h, &blocks, &n)) { free(recs); return -1; }
    free(recs);
    if (!n) { free(h); free(blocks); return 0; }
    struct hold_rec *rec = malloc(sizeof *rec + n * sizeof rec->h[0]);
    if (!rec) { free(h); free(blocks); return -1; }
    rec->pd = pd; rec->n = n;
    memcpy(rec->h, h, n * sizeof *h);
    free(h);
    uint64_t opened = 0, refused = 0, not_owner = 0, compositor = 0, dirty = 0, dirty_refused = 0; uint32_t last = 0;
    int moved = 0;
    for (size_t i = 0; i < n; i++) {
        struct held *x = &rec->h[i];
        /* the hold first: from here a reader of the plane waits for this command buffer */
        struct nvga_hold_req q = { .op = NVGA_HOLD_OPEN, .surface = x->surface, .plane = x->plane, .status = UINT32_MAX };
        pthread_mutex_lock(&pd->mu);
        uint32_t *own = own_slot(pd, x->surface, x->plane, 1);
        if (own) (*own)++;            /* counted before NVGA sees it: this device's readers never wait for it */
        pthread_mutex_unlock(&pd->mu);
        int e = pd->k.hold(pd->k.ctx, &q);
        if (!e && q.status == NVGA_ST_OK && q.hold) { x->hold = q.hold; opened++; }
        else if (!e && (q.status == NVGA_ST_COMPOSITOR || q.status == NVGA_ST_NOT_OWNER)) {
            /* NVGA F4 (doc NVGA-A4 §10): a plane WindowServer took to the GPU first is held only by WindowServer, so no
             * other process can delay what the display shows. NVGA ABI 1.3 answers that with NVGA_ST_COMPOSITOR; before
             * 1.3 it was NOT_OWNER, which also means "no grant on this plane". Every plane here was imported through a
             * grant, so a NOT_OWNER is the compositor's plane on an older NVGA or a grant that is gone. The write is refused; each case is counted separately. */
            const int comp = q.status == NVGA_ST_COMPOSITOR;
            if (comp) compositor++; else not_owner++;
            last = q.status;
            if (comp)
                say_once(pd, LOG_COMPOSITOR, "IOSurface %u plane %u: WindowServer's plane, held only by it (NVGA F4): this write "
                         "is refused", x->surface, x->plane);
            else
                say_once(pd, LOG_NOT_OWNER, "IOSurface %u plane %u: NVGA answered NOT_OWNER to a write hold (a grant that is gone, "
                         "or WindowServer's plane on an NVGA before ABI 1.3): this write is refused", x->surface, x->plane);
        } else {
            refused++; if (!e) last = q.status;
            say_once(pd, LOG_OPEN, "IOSurface %u plane %u: NVGA refused a write hold (errno %d, status 0x%x): submission refused", x->surface, x->plane, e, q.status);
        }
        if (!x->hold) {   /* no hold of this device after all */
            pthread_mutex_lock(&pd->mu);
            if ((own = own_slot(pd, x->surface, x->plane, 0)) && *own) (*own)--;
            pthread_mutex_unlock(&pd->mu);
        }
        if (!x->hold) {
            nvg_say(why, why_len, "IOSurface %u plane %u: write hold refused", x->surface, x->plane);
            moved = 1;
            break;
        }
        /* then the newest copy is the video memory (a CPU lock waits for the hold, then pages it off) */
        struct nvga_surf_share s = { .version = NVGA_SURF_SHARE_VERSION, .surface = x->surface, .plane = x->plane,
                                     .block = blocks[i], .status = UINT32_MAX };
        e = pd->k.surf_dirty(pd->k.ctx, &s);
        if (!e && s.status == NVGA_ST_OK) dirty++;
        else if (!e && s.status == NVGA_ST_MOVED) {
            mark_stale(pd, x->surface, x->plane);
            say_once(pd, LOG_MOVED, "IOSurface %u plane %u: NVGA moved the plane's video memory (block %u is gone): this command "
                     "buffer's writes do not reach the surface; its textures must be made again", x->surface, x->plane, blocks[i]);
            nvg_say(why, why_len, "IOSurface %u plane %u: VRAM moved; recreate the resource", x->surface, x->plane);
            moved = 1;
            break;
        } else {
            dirty_refused++; if (!e) last = s.status;
            say_once(pd, LOG_DIRTY, "IOSurface %u plane %u: NVGA refused DIRTY (errno %d, status 0x%x)", x->surface, x->plane, e, s.status);
            nvg_say(why, why_len, "IOSurface %u plane %u: DIRTY refused", x->surface, x->plane);
            moved = 1;
            break;
        }
    }
    free(blocks);
    pthread_mutex_lock(&pd->mu);
    pd->st.holds_opened += opened; pd->st.holds_refused += refused; pd->st.holds_not_owner += not_owner; pd->st.holds_compositor += compositor; pd->st.dirty += dirty; pd->st.dirty_refused += dirty_refused;
    if (last) pd->st.last_status = last;
    pthread_mutex_unlock(&pd->mu);
    atomic_fetch_add(&pd->refs, 1);
    if (moved) {
        release_holds(rec, cb);  /* no submission: unwind every opened hold immediately */
        return -2;
    }
    if (nvg_cb_on_completed(cb, release_holds, rec)) {
        release_holds(rec, cb);   /* the command buffer takes no more handlers: let go of the holds now */
        return -1;
    }
    return (int)opened;
}

/* the commit hook's whole work: holds and copies, then the one completion handler of this command buffer's P3 copies out
 * and the work queued after them (nvg_present_after_out) */
int nvg_present_commit(struct nvg_cmd *c, char *why, size_t why_len)
{
    struct nvg_device *d = c->d;
    struct present_dev *pd = pd_of(d, 0);
    const int r = commit_main(c, why, why_len);
    if (r < 0 || !pd) return r;
    struct p3_cmd *pc = nvg_cmd_ext(c, NVG_EXT_PRESENT, NULL, NULL);
    if (!pc || pc->armed || (!pc->nouts && !pc->nafter)) return r;
    atomic_fetch_add(&pc->refs, 1);
    if (nvg_cb_on_completed(nvg_cmd_cb(c), p3_done, pc)) {   /* no more handlers: what was queued after is lost, say so */
        p3cmd_unref(pc);
        nvg_say(why, why_len, "no memory for the completion of the CPU route's copies");
        return -2;
    }
    pc->armed = 1;
    return r;
}

/* ---- B5: a rebuilt device ----------------------------------------------------------------------------------------- *
 * NVGA's video memory outlives the lost device: each plane this process imported is imported again (a new grant, the
 * same block) and the textures package's image on it made again (nvg_tex_rebind); the copy route's plane buffers too.
 * The caches (idle imports, idle P3/P2 images) go; the CPU route's imports of the plane's own pages go and are made again
 * at their next use. A buffer the app sees over a plane (nvg_present_buffer_create) cannot keep its GPU address. */
int nvg_tex_rebind(struct nvg_device *d, struct nvg_texture *t, VkDeviceMemory memory) __attribute__((weak));
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    (void)d;
    struct present_dev *pd = p;
    int bad = 0;
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st && !bad; st = st->next) bad = st->buf && !st->tex && !st->copy && !st->cpu;
    pthread_mutex_unlock(&pd->mu);
    if (bad) { nvg_say(why, n, "a buffer over an IOSurface plane cannot keep its GPU address"); return 0; }
    return 1;
}
static void rb_detach(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    idle_trim(d, pd, 1);
    p3_evict(d, pd, 1);
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *st = pd->list; st; st = st->next) {
        if (st->hbuf) {   /* the CPU route's pages: imported again at the next use (hstate 0) */
            struct nvg_buffer *hb = st->hbuf; struct nvg_nocopy *hn = st->hnc;
            st->hbuf = NULL; st->hnc = NULL; st->hbase = NULL; st->hstate = 0;
            pthread_mutex_unlock(&pd->mu);
            nvg_args_nocopy_destroy(d, hb, hn, NULL, NULL);
            pthread_mutex_lock(&pd->mu);
        }
        if (!st->memory || st->cpu) continue;
        int first = 1;
        for (struct nvg_surface_texture *o = pd->list; o != st; o = o->next) if (o->rb_old == st->memory) first = 0;
        if (first) d->vk.FreeMemory(d->dev, st->memory, NULL);   /* what is bound to it goes with the textures and the core */
        st->rb_old = st->memory; st->memory = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&pd->mu);
}
static int rb_import(struct nvg_device *d, const struct nvg_present_kernel *k, const struct nvg_surface_texture *st,
                     uint64_t alloc, uint32_t type, int address, VkDeviceMemory *out)
{
    uint64_t need = ((alloc > st->bytes ? alloc : st->bytes) + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    struct nvga_surf_state s0 = { .surface = st->surface, .plane = st->plane, .status = UINT32_MAX };
    /* the reservation NVGA kept (pages: never grown or shrunk) */
    if (!k->surf_state(k->ctx, &s0) && s0.status == NVGA_ST_OK && s0.bytes >= alloc)
        need = (s0.bytes + NVG_PRESENT_GRANT_ALIGN - 1) / NVG_PRESENT_GRANT_ALIGN * NVG_PRESENT_GRANT_ALIGN;
    int fd = -1;
    if (k->vram_fd(k->ctx, st->surface, st->plane, need, alloc, type, &fd) || fd < 0) return -1;
    VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &imp, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, address ? (void *)&fl : (void *)&imp, alloc, type };
    if (d->vk.AllocateMemory(d->dev, &ai, NULL, out)) { k->vram_fd_close(k->ctx, fd); *out = VK_NULL_HANDLE; return -1; }
    return 0;
}
static int rb_attach(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    pthread_mutex_lock(&pd->mu);
    const struct nvg_present_kernel k = pd->k;
    pthread_mutex_unlock(&pd->mu);
    int bad = 0;
    for (;;) {   /* one entry at a time (the kernel's calls are not made under pd->mu) */
        struct nvg_surface_texture *st = NULL;
        pthread_mutex_lock(&pd->mu);
        for (struct nvg_surface_texture *x = pd->list; x && !st; x = x->next) if (x->rb_old) st = x;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        if (st) for (struct nvg_surface_texture *x = pd->list; x && !mem; x = x->next) if (x != st && x->memory && x->rb_new_of == st->rb_old) mem = x->memory;
        pthread_mutex_unlock(&pd->mu);
        if (!st) break;
        const VkDeviceMemory old = st->rb_old;
        struct nvg_buffer *b = st->buf;
        if (!mem && !bad) {
            if (b) bad = rb_import(d, &k, st, b->al.size, b->al.memory_type, 1, &mem);
            else bad = rb_import(d, &k, st, st->alloc, st->mtype, 0, &mem);
        }
        if (!bad && b) {   /* the copy route's plane buffer (its address is the package's own) */
            VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, b->length, PRESENT_BUFFER_USAGE, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
            if (d->vk.CreateBuffer(d->dev, &bi, NULL, &b->buffer)) { b->buffer = VK_NULL_HANDLE; bad = 1; }
            else if (d->vk.BindBufferMemory(d->dev, b->buffer, mem, 0)) bad = 1;
            else {
                VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
                b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
                b->al.memory = (uint64_t)mem;
            }
        }
        if (!bad && st->tex && !st->copy && (!nvg_tex_rebind || nvg_tex_rebind(d, st->tex, mem))) bad = 1;
        pthread_mutex_lock(&pd->mu);
        st->rb_old = VK_NULL_HANDLE; st->memory = mem; st->rb_new_of = old;
        pthread_mutex_unlock(&pd->mu);
        if (bad) break;
    }
    pthread_mutex_lock(&pd->mu);
    for (struct nvg_surface_texture *x = pd->list; x; x = x->next) x->rb_new_of = VK_NULL_HANDLE;
    pthread_mutex_unlock(&pd->mu);
    if (bad) fprintf(stderr, "nvg: rebuild: an IOSurface plane could not be imported again\n");
    return bad ? -1 : 0;
}
