/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal, C side of the device's start: the runtime (NGI), the device (nvg_device), NVIDIA's compiler,
 * NVGMetal's shader compiler (nvg_shader) and the S3 pipeline context, opened together or not at all. Split from the
 * Objective-C so no translation unit needs both nvg_api.h and nvg_shader.h (their tag names overlap). */
#ifndef NVG_FRONTAL_H
#define NVG_FRONTAL_H
#include <stddef.h>
#include "nvg_device.h"

struct nvg_shader;
struct nvg_s3_ctx;
struct nvg_s3_compiler;

struct nvg_frontal {
    void *runtime;                     /* nvg_runtime */
    struct nvg_device *device;
    struct nvg_s3_compiler *compiler;
    struct nvg_shader *shader;
    struct nvg_s3_ctx *s3;
};
/* templates, dp_templates: air2nvvm's GLVC templates and the device templates; key_cache: the S3 key cache file or NULL.
 * 0, or -1 with the reason in why; on failure nothing stays open. */
int nvg_frontal_open(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     struct nvg_frontal *out, char *why, size_t why_len);
void nvg_frontal_close(struct nvg_frontal *f);

/* the runtime alone (nvg_frontal_rt.c, the only file that includes nvg_api.h) */
int nvg_frontal_runtime_open(const char *app, void **runtime, PFN_vkGetInstanceProcAddr *gipa, void **glv_lookup,
                             void **compiler_interface, char *why, size_t why_len);
void nvg_frontal_runtime_close(void *runtime);
#endif
