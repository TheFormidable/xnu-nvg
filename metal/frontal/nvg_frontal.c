/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal: everything the device needs, opened together (nvg_frontal.h). */
#include "nvg_frontal.h"
#include <stdio.h>
#include <string.h>
#include "nvg_shader.h"

int nvg_frontal_open(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     struct nvg_frontal *f, char *why, size_t why_len)
{
    memset(f, 0, sizeof *f);
    PFN_vkGetInstanceProcAddr gipa = NULL;
    void *lk = NULL, *gi = NULL;
    if (nvg_frontal_runtime_open(app, &f->runtime, &gipa, &lk, &gi, why, why_len)) return -1;
    struct nvg_device_info di = { gipa, 0x10de, NVG_DEV_EXPORTABLE_TIMELINE, app };
    if (!(f->device = nvg_device_create(&di, why, why_len))) goto fail;
    const struct nvg_device_caps *caps = nvg_device_caps(f->device);
    if (!caps->pipeline_binary) { snprintf(why, why_len, "the driver offers no VK_KHR_pipeline_binary (S3 is the only shader path)"); goto fail; }
    if (!(f->compiler = nvg_s3_compiler_create((nvg_s3_lookup_fn)lk, (nvg_s3_getif_fn)gi))) {
        snprintf(why, why_len, "NVIDIA's compiler refused to start"); goto fail;
    }
    if (!(f->shader = nvg_shader_create(f->compiler, templates, dp_templates, 2))) { snprintf(why, why_len, "shader compiler: no memory"); goto fail; }
    if (!(f->s3 = nvg_s3_ctx_create(nvg_device_vk(f->device), nvg_device_gdpa(f->device), &caps->props, key_cache))) {
        snprintf(why, why_len, "S3 pipeline context refused (pipeline binary entry points or the global key)"); goto fail;
    }
    return 0;
fail:
    nvg_frontal_close(f);
    return -1;
}

void nvg_frontal_close(struct nvg_frontal *f)
{
    if (f->s3) nvg_s3_ctx_destroy(f->s3);
    if (f->shader) nvg_shader_destroy(f->shader);
    if (f->compiler) nvg_s3_compiler_destroy(f->compiler);
    if (f->device) nvg_device_destroy(f->device);
    if (f->runtime) nvg_frontal_runtime_close(f->runtime);
    memset(f, 0, sizeof *f);
}
