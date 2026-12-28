/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, C side of the device's start: the runtime (NGI), the device (nvg_device), NVIDIA's compiler,
 * NVGMetal's shader compiler (nvg_shader) and the S3 pipeline context, opened together or not at all. Split from the
 * Objective-C so no translation unit needs both nvg_api.h and nvg_shader.h (their tag names overlap). */
#ifndef NVG_FRONTAL_H
#define NVG_FRONTAL_H
#include <stddef.h>
#include <stdint.h>
#include "nvg_device.h"

struct nvg_shader;
struct nvg_ngx;
struct nvg_s3_ctx;
struct nvg_s3_compiler;

struct nvg_frontal {
    void *runtime;                     /* nvg_runtime */
    struct nvg_device *device;
    struct nvg_s3_compiler *compiler;
    struct nvg_shader *shader;
    struct nvg_s3_ctx *s3;
    int compute_layout;                /* 1 once nvg_shader has the measured words of the compute layout: until then no
                                          kernel can reach a buffer, so compute pipelines are refused */
    struct nvg_ngx *ngx;               /* NGX (DLSS) for MetalFX, its extensions on this device, or NULL (nvg_frontal_ngx_why);
                                          started at its first use: take it with nvg_frontal_ngx */
    void *ngx_gipa;                    /* vkGetInstanceProcAddr for that start */
    int ngx_failed;                    /* the start was refused */
    int graphics_layout;               /* 1 once nvg_shader has the measured words of the graphics layout (vertex and
                                          fragment): until then a vertex stage compiles without its table, so render
                                          pipelines are refused */
    /* lazy device (nvg_frontal_park / nvg_frontal_device_open): how the device was made, to make it again */
    struct nvg_device_info di;
    char key_cache[1024];
};
/* templates, dp_templates: air2nvvm's GLVC templates and the device templates; key_cache: the S3 key cache file or NULL;
 * compute_layout: a directory with rules.txt and layout.txt (nvg_shader_set_compute_layout: the resolved words of the
 * compute layout, measured on the GPU), or NULL. Neither file there: the device opens without compute pipelines. Only
 * one, or one that does not parse: refused. graphics_layout: a directory with rules.txt, vertex.txt and fragment.txt
 * (nvg_shader_set_graphics_layout), or NULL; none there: no render pipelines; some but not all, or unparsable: refused.
 * 0, or -1 with the reason in why; on failure nothing stays open. */
int nvg_frontal_open(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     const char *compute_layout, const char *graphics_layout, struct nvg_frontal *out, char *why, size_t why_len);
void nvg_frontal_close(struct nvg_frontal *f);
/* B5 (on by default, NVG_RECOVER=0 turns it off): after a GPU fault, the device rebuilt in place (nvg_device_rebuild) and the S3 context moved to it.
 * 1: not lost; 0: rebuilt; -1: still lost (why: a command buffer still being recorded, DLSS features on the old device,
 * an acceleration structure, ...). Call it with no command buffer of this process being recorded by this thread. */
int nvg_frontal_recover(struct nvg_frontal *f, char *why, size_t why_len);
/* without touching anything: 0 when a device lost now would be rebuilt, -1 with what would refuse it (why) */
int nvg_frontal_recover_check(struct nvg_frontal *f, char *why, size_t why_len);
/* Lazy device. The driver charges every VkDevice its own channel and context memory on the card (measured 20-dic:
 * about 41 MiB, 28 of it under no process), and every UI process of macOS opens an MTLDevice, most of them never to draw.
 * park: the device and the S3 context go (what was read from them, the caps, the caller keeps); the runtime, NVIDIA's
 * compiler and the shader compiler stay. Refused (-1, nothing changed) with NGX on the device. device_open: made again as
 * nvg_frontal_open made them (same info, same key cache), on a thread with a large stack when needed; 0 or -1 with why. */
int nvg_frontal_park(struct nvg_frontal *f);
int nvg_frontal_device_open(struct nvg_frontal *f, char *why, size_t why_len);
/* DLSS on this device: offered (the device has NGX's extensions; starts nothing), and NGX itself, started by the first
 * call (on a thread with a large stack when needed) or NULL. Thread safe. */
int nvg_frontal_ngx_offered(const struct nvg_frontal *f);
struct nvg_ngx *nvg_frontal_ngx(struct nvg_frontal *f);
/* why there is no NGX (or "started"), for the MetalFX log */
const char *nvg_frontal_ngx_why(void);
/* The packages' per-device start, called by NVGMTLDevice right after nvg_frontal_open; a failure refuses the device.
 * nvg_frontal.c has a weak one that does nothing: the package's own (nvg-core) replaces it when it is linked. */
int nvg_sync_device_init(struct nvg_device *d, char *why, size_t why_len);
/* the textures package (metal/core/nvg_texture.c): registers its argument hook before anything is recorded */
int nvg_texture_package_init(struct nvg_device *d);

/* the runtime alone (nvg_frontal_rt.c, the only file that includes nvg_api.h) */
int nvg_frontal_runtime_open(const char *app, void **runtime, PFN_vkGetInstanceProcAddr *gipa, void **glv_lookup,
                             void **compiler_interface, char *why, size_t why_len);
void nvg_frontal_runtime_close(void *runtime);
void *nvg_frontal_runtime_symbol(void *runtime, const char *name);   /* nvg_runtime_backend_symbol */
typedef int (*nvg_frontal_cpu_rebind_fn)(uint64_t old, uint64_t now, uint64_t bytes);
nvg_frontal_cpu_rebind_fn nvg_frontal_runtime_cpu_rebind(void *runtime);
/* B5: the old CPU range kept between the old memory's end and the rebind, and an alias's end; NULL with an older runtime */
void nvg_frontal_runtime_cpu_hold(void *runtime, int (**hold)(uint64_t, uint64_t, int), int (**unbind)(uint64_t, uint64_t));
/* B5: dup and close of the ICD's descriptors (the facade's table); both NULL with an older runtime */
void nvg_frontal_runtime_fd_ops(void *runtime, int (**dup_fn)(int), int (**close_fn)(int));
#endif
