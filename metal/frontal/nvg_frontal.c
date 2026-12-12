/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMetal frontal: everything the device needs, opened together (nvg_frontal.h). */
#include "nvg_frontal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvg_shader.h"

int nvg_frontal_open(const char *app, const char *templates, const char *dp_templates, const char *key_cache,
                     const char *compute_layout, const char *graphics_layout, struct nvg_frontal *f, char *why, size_t why_len)
{
    memset(f, 0, sizeof *f);
    PFN_vkGetInstanceProcAddr gipa = NULL;
    void *lk = NULL, *gi = NULL;
    if (nvg_frontal_runtime_open(app, &f->runtime, &gipa, &lk, &gi, why, why_len)) return -1;
    /* ray tracing is opt-in: the driver loads its CUDA module for a device with acceleration structures (README-rt.md) */
    const char *rt = getenv("NVGMETAL_RAYTRACING");
    struct nvg_device_info di = { gipa, 0x10de, NVG_DEV_EXPORTABLE_TIMELINE | (rt && !strcmp(rt, "1") ? NVG_DEV_RAY_TRACING : 0), app };
    if (!(f->device = nvg_device_create(&di, why, why_len))) goto fail;
    const struct nvg_device_caps *caps = nvg_device_caps(f->device);
    if (!caps->pipeline_binary) { snprintf(why, why_len, "the driver offers no VK_KHR_pipeline_binary (S3 is the only shader path)"); goto fail; }
    if (!(f->compiler = nvg_s3_compiler_create((nvg_s3_lookup_fn)lk, (nvg_s3_getif_fn)gi))) {
        snprintf(why, why_len, "NVIDIA's compiler refused to start"); goto fail;
    }
    if (!(f->shader = nvg_shader_create(f->compiler, templates, dp_templates, 2))) { snprintf(why, why_len, "shader compiler: no memory"); goto fail; }
    /* the tessellation layout (NVG_TESSELLATION=1 widens the device's graphics and heap layouts: another fingerprint, other rules and dumps,
     * pb50/pb51): the "<dir>-tess" directories; none there means no pipelines, as for any layout that was not measured */
    char cdir[1000], gdir[1000];
    if (caps->tess_layout) {
        if (compute_layout) { snprintf(cdir, sizeof cdir, "%s-tess", compute_layout); compute_layout = cdir; }
        if (graphics_layout) { snprintf(gdir, sizeof gdir, "%s-tess", graphics_layout); graphics_layout = gdir; }
    }
    if (compute_layout) {
        char rules[1024], dump[1024];
        snprintf(rules, sizeof rules, "%s/rules.txt", compute_layout);
        snprintf(dump, sizeof dump, "%s/layout.txt", compute_layout);
        int hr = access(rules, R_OK) == 0, hd = access(dump, R_OK) == 0;
        if (hr != hd) { snprintf(why, why_len, "compute layout: %s without %s", hr ? rules : dump, hr ? dump : rules); goto fail; }
        if (hr) {
            if (nvg_shader_set_compute_layout(f->shader, rules, dump)) { snprintf(why, why_len, "compute layout: %s or %s does not parse", rules, dump); goto fail; }
            f->compute_layout = 1;
        }
    }
    if (graphics_layout) {
        char rules[1024], vert[1024], frag[1024];
        snprintf(rules, sizeof rules, "%s/rules.txt", graphics_layout);
        snprintf(vert, sizeof vert, "%s/vertex.txt", graphics_layout);
        snprintf(frag, sizeof frag, "%s/fragment.txt", graphics_layout);
        int n = (access(rules, R_OK) == 0) + (access(vert, R_OK) == 0) + (access(frag, R_OK) == 0);
        if (n && n != 3) { snprintf(why, why_len, "graphics layout: %s needs rules.txt, vertex.txt and fragment.txt together", graphics_layout); goto fail; }
        if (n == 3) {
            if (nvg_shader_set_graphics_layout(f->shader, rules, vert, frag)) {
                snprintf(why, why_len, "graphics layout: %s/{rules,vertex,fragment}.txt does not parse", graphics_layout); goto fail;
            }
            f->graphics_layout = 1;
            /* the widened layout (-tess) also carries the tessellation evaluation stage's entries (model 2) */
            char tese[1024];
            snprintf(tese, sizeof tese, "%s/tese.txt", graphics_layout);
            if (access(tese, R_OK) == 0 && nvg_shader_set_tess_layout(f->shader, tese)) {
                snprintf(why, why_len, "graphics layout: %s does not parse", tese); goto fail;
            }
        }
    }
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

/* replaced by the Sync package's definition (metal/core) when it is linked */
__attribute__((weak)) int nvg_sync_device_init(struct nvg_device *d, char *why, size_t why_len)
{
    (void)d; (void)why; (void)why_len;
    return 0;
}
