/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core textures package: samplers (MTLSamplerState). MTLSamplerDescriptor is translated here, so the rules are
 * tested on the host; equal descriptors share one VkSampler (counted), released once the GPU is done with it. A mode
 * the device was not created with (anisotropy, mirror-clamp-to-edge, min/max reduction) is refused with the reason,
 * never approximated by a neighbour mode. */
#include "nvg_texture_pkg.h"
#include <float.h>
#include <stdlib.h>
#include <string.h>

struct skey {
    uint32_t mag, min, mipmode, u, v, w;
    float bias, maxaniso, minlod, maxlod;
    uint32_t aniso, compare_on, compare, border, unnorm, reduction, argbuf;
};
struct samp {
    struct nvg_sampler s;             /* first: the pointer handed out */
    struct skey key;
    uint32_t refs;
    struct samp *next;
    struct nvg_sampler_desc m;        /* the Metal descriptor it was made from (has_m) */
    int has_m;
};

static void key_of(const VkSamplerCreateInfo *ci, uint32_t argbuf, struct skey *k)
{
    memset(k, 0, sizeof *k);
    k->mag = ci->magFilter; k->min = ci->minFilter; k->mipmode = ci->mipmapMode;
    k->u = ci->addressModeU; k->v = ci->addressModeV; k->w = ci->addressModeW;
    k->bias = ci->mipLodBias; k->aniso = ci->anisotropyEnable; k->maxaniso = ci->anisotropyEnable ? ci->maxAnisotropy : 0;
    k->compare_on = ci->compareEnable; k->compare = ci->compareEnable ? ci->compareOp : 0;
    k->minlod = ci->minLod; k->maxlod = ci->maxLod; k->border = ci->borderColor; k->unnorm = ci->unnormalizedCoordinates;
    for (const VkBaseInStructure *p = ci->pNext; p; p = p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO)
            k->reduction = ((const VkSamplerReductionModeCreateInfo *)p)->reductionMode;
    k->argbuf = argbuf;
}

static void sampler_release(struct nvg_device *d, void *arg)
{
    struct samp *s = arg;
#ifdef NVG_TEX_HAVE_ARGS
    if (s->s.id) nvg_args_heap_release(d, NVG_ARGS_HEAP_SAMPLER, (uint32_t)s->s.id);
#endif
    nvg_tex_dev(d)->vk.DestroySampler(d->dev, s->s.sampler, NULL);
    free(s);
}

static int create(struct nvg_device *d, const VkSamplerCreateInfo *ci, uint32_t argbuf, struct nvg_sampler **out)
{
    *out = NULL;
    struct tdev *td = nvg_tex_dev(d);
    if (!td) return VK_ERROR_INITIALIZATION_FAILED;
    struct skey k;
    key_of(ci, argbuf, &k);
    pthread_mutex_lock(&td->mu);
    for (struct samp *s = td->samplers; s; s = s->next)
        if (!memcmp(&s->key, &k, sizeof k)) { s->refs++; *out = &s->s; pthread_mutex_unlock(&td->mu); return 0; }
    pthread_mutex_unlock(&td->mu);
    struct samp *s = calloc(1, sizeof *s);
    if (!s) return VK_ERROR_OUT_OF_HOST_MEMORY;
    VkResult r = td->vk.CreateSampler(d->dev, ci, NULL, &s->s.sampler);
    if (r) { free(s); return r; }
    s->key = k; s->refs = 1;
#ifdef NVG_TEX_HAVE_ARGS
    if (argbuf) {
        char w[160];
        s->s.id = nvg_args_heap_sampler(d, s->s.sampler, w, sizeof w);
        if (!s->s.id) { td->vk.DestroySampler(d->dev, s->s.sampler, NULL); free(s); return VK_ERROR_TOO_MANY_OBJECTS; }
    }
#endif
    pthread_mutex_lock(&td->mu);
    for (struct samp *o = td->samplers; o; o = o->next)   /* made by another thread meanwhile */
        if (!memcmp(&o->key, &k, sizeof k)) {
            o->refs++; *out = &o->s;
            pthread_mutex_unlock(&td->mu);
            sampler_release(d, s);
            return 0;
        }
    s->next = td->samplers; td->samplers = s;
    pthread_mutex_unlock(&td->mu);
    *out = &s->s;
    return 0;
}

int nvg_sampler_create(struct nvg_device *d, const VkSamplerCreateInfo *ci, struct nvg_sampler **out)
{
    return create(d, ci, 0, out);
}

void nvg_sampler_destroy(struct nvg_device *d, struct nvg_sampler *ns)
{
    if (!ns) return;
    struct tdev *td = nvg_tex_dev(d);
    struct samp *s = (struct samp *)ns;
    pthread_mutex_lock(&td->mu);
    int last = --s->refs == 0;
    if (last)
        for (struct samp **pp = &td->samplers; *pp; pp = &(*pp)->next)
            if (*pp == s) { *pp = s->next; break; }
    pthread_mutex_unlock(&td->mu);
    if (!last) return;
    if (nvg_dev_defer_fn(d, sampler_release, s)) { d->vk.DeviceWaitIdle(d->dev); sampler_release(d, s); }
}

static int address(uint32_t m, VkSamplerAddressMode *out, int *zero, int *border, const struct tfeat *ft, char *why, size_t n)
{
    switch (m) {
    case 0: *out = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; return 0;
    case 1:
        if (!ft->mirror_clamp) { nvg_say(why, n, "MTLSamplerAddressModeMirrorClampToEdge needs samplerMirrorClampToEdge, which the device was not created with"); return -1; }
        *out = VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE; return 0;
    case 2: *out = VK_SAMPLER_ADDRESS_MODE_REPEAT; return 0;
    case 3: *out = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; return 0;
    case 4: *out = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER; *zero = 1; return 0;
    case 5: *out = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER; *border = 1; return 0;
    default: nvg_say(why, n, "unknown MTLSamplerAddressMode %u", m); return -1;
    }
}

int nvg_sampler_from_metal(struct nvg_device *d, const struct nvg_sampler_desc *m, struct nvg_sampler **out, char *why, size_t n)
{
    *out = NULL;
    nvg_say(why, n, "ok");
    if (!nvg_tex_dev(d)) { nvg_say(why, n, "the driver lacks a sampler entry point, or no memory"); return VK_ERROR_INITIALIZATION_FAILED; }
    struct tfeat ft = nvg_tex_features(d);
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    if (m->min_filter > 1 || m->mag_filter > 1 || m->mip_filter > 2) { nvg_say(why, n, "unknown filter"); return -1; }
    VkSamplerCreateInfo ci;
    memset(&ci, 0, sizeof ci);
    ci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    ci.magFilter = m->mag_filter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.minFilter = m->min_filter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.mipmapMode = m->mip_filter == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    int zero = 0, border = 0;
    if (address(m->s, &ci.addressModeU, &zero, &border, &ft, why, n) || address(m->t, &ci.addressModeV, &zero, &border, &ft, why, n) ||
        address(m->r, &ci.addressModeW, &zero, &border, &ft, why, n))
        return -1;
    if (m->border > 2) { nvg_say(why, n, "unknown MTLSamplerBorderColor %u", m->border); return -1; }
    VkBorderColor bc = m->border == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : m->border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                                                                                              : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    if (zero && border && bc != VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK) {
        nvg_say(why, n, "ClampToZero on one axis and ClampToBorderColor (not transparent black) on another: a Vulkan sampler has one border color");
        return -1;
    }
    ci.borderColor = border ? bc : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    uint32_t an = m->max_anisotropy ? m->max_anisotropy : 1;
    if (an > 16) an = 16;   /* Metal clamps to 16 */
    if (an > 1) {
        if (!ft.anisotropy) { nvg_say(why, n, "maxAnisotropy %u needs samplerAnisotropy, which the device was not created with", an); return -1; }
        ci.anisotropyEnable = VK_TRUE;
        ci.maxAnisotropy = (float)an < lim->maxSamplerAnisotropy ? (float)an : lim->maxSamplerAnisotropy;
    }
    if (m->compare > 7) { nvg_say(why, n, "unknown MTLCompareFunction %u", m->compare); return -1; }
    if (m->compare) { ci.compareEnable = VK_TRUE; ci.compareOp = (VkCompareOp)m->compare; }   /* the two enums share their order */
    if (m->lod_bias != m->lod_bias || m->lod_bias > lim->maxSamplerLodBias || m->lod_bias < -lim->maxSamplerLodBias) {
        nvg_say(why, n, "lodBias %g past the device's %g", (double)m->lod_bias, (double)lim->maxSamplerLodBias);
        return -1;
    }
    ci.mipLodBias = m->lod_bias;
    float lo = m->lod_min, hi = m->lod_max;
    if (lo != lo || hi != hi || lo < 0 || hi < lo) { nvg_say(why, n, "lodMinClamp %g, lodMaxClamp %g", (double)lo, (double)hi); return -1; }
    if (hi > VK_LOD_CLAMP_NONE) hi = VK_LOD_CLAMP_NONE;   /* Metal's default FLT_MAX: no clamp */
    if (lo > hi) lo = hi;
    if (m->mip_filter == 0) {   /* not mipmapped: the base level only (Vulkan's way: maxLod 0.25 with nearest mipmaps) */
        ci.minLod = 0; ci.maxLod = 0.25f;
    } else { ci.minLod = lo; ci.maxLod = hi; }
    if (!m->normalized) {
        if (m->min_filter != m->mag_filter || m->mip_filter || an > 1 || m->compare ||
            (ci.addressModeU != VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE && ci.addressModeU != VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER) ||
            (ci.addressModeV != VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE && ci.addressModeV != VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER)) {
            nvg_say(why, n, "pixel coordinates (normalizedCoordinates NO) take one filter for min and mag, no mipmaps, no "
                    "anisotropy, no comparison and clamp address modes");
            return -1;
        }
        ci.unnormalizedCoordinates = VK_TRUE;
        ci.addressModeW = ci.addressModeU;
        ci.minLod = ci.maxLod = 0;
        ci.mipLodBias = 0;
    }
    VkSamplerReductionModeCreateInfo red = { VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO, NULL,
                                             VK_SAMPLER_REDUCTION_MODE_WEIGHTED_AVERAGE };
    if (m->reduction > 2) { nvg_say(why, n, "unknown MTLSamplerReductionMode %u", m->reduction); return -1; }
    if (m->reduction) {
        if (m->compare) { nvg_say(why, n, "a comparison sampler takes no min/max reduction"); return -1; }
        if (!ft.minmax) { nvg_say(why, n, "min/max reduction needs samplerFilterMinmax, which the device was not created with"); return -1; }
        red.reductionMode = m->reduction == 1 ? VK_SAMPLER_REDUCTION_MODE_MIN : VK_SAMPLER_REDUCTION_MODE_MAX;
        ci.pNext = &red;
    }
#ifndef NVG_TEX_HAVE_ARGS
    if (m->argument_buffers) {
        nvg_say(why, n, "supportArgumentBuffers: the set 2 heap (package \"argumentos\") is not in this build");
        return -1;
    }
#endif
    int r = create(d, &ci, m->argument_buffers ? 1 : 0, out);
    if (r) { nvg_say(why, n, r == VK_ERROR_TOO_MANY_OBJECTS ? "the set 2 heap has no sampler slot left" : "vkCreateSampler: %d", r); return r; }
    struct tdev *td = nvg_tex_dev(d);
    struct samp *sp = (struct samp *)*out;
    pthread_mutex_lock(&td->mu);
    if (!sp->has_m) { sp->m = *m; sp->has_m = 1; }
    pthread_mutex_unlock(&td->mu);
    return 0;
}

int nvg_sampler_with_lod_clamp(struct nvg_device *d, const struct nvg_sampler *s, float lod_min, float lod_max,
                               struct nvg_sampler **out, char *why, size_t n)
{
    *out = NULL;
    struct tdev *td = nvg_tex_dev(d);
    if (!td || !s) { nvg_say(why, n, "no sampler"); return -1; }
    const struct samp *sp = (const struct samp *)s;
    pthread_mutex_lock(&td->mu);
    struct nvg_sampler_desc m = sp->m;
    int has = sp->has_m;
    pthread_mutex_unlock(&td->mu);
    if (!has) { nvg_say(why, n, "lod clamps on a sampler that was not made from a MTLSamplerDescriptor"); return -1; }
    m.lod_min = lod_min; m.lod_max = lod_max;
    return nvg_sampler_from_metal(d, &m, out, why, n);
}
