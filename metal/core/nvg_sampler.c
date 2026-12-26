/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures package: samplers (MTLSamplerState). MTLSamplerDescriptor is translated here, so the rules are
 * tested on the host; equal descriptors share one VkSampler (counted), released once the GPU is done with it. A mode
 * the device was not created with (anisotropy, mirror-clamp-to-edge, min/max reduction) is refused with the reason,
 * never approximated by a neighbour mode. */
#include "nvg_texture_pkg.h"
#include <float.h>
#include <stdio.h>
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
    VkSamplerCreateInfo ci;           /* B5: made again with these on a rebuilt device */
    VkSamplerReductionModeCreateInfo red;
};
/* B5 (nvg_texture.c): the samplers' Vulkan objects on a lost device go, and are made again on the new one */
void nvg_sampler_rebuild_detach(struct nvg_device *d, struct tdev *td);
int nvg_sampler_rebuild_attach(struct nvg_device *d, struct tdev *td);
void nvg_sampler_rebuild_detach(struct nvg_device *d, struct tdev *td)
{
    pthread_mutex_lock(&td->mu);
    for (struct samp *s = td->samplers; s; s = s->next) { td->vk.DestroySampler(d->dev, s->s.sampler, NULL); s->s.sampler = VK_NULL_HANDLE; }
    pthread_mutex_unlock(&td->mu);
}
int nvg_sampler_rebuild_attach(struct nvg_device *d, struct tdev *td)
{
    int bad = 0;
    pthread_mutex_lock(&td->mu);
    for (struct samp *s = td->samplers; s && !bad; s = s->next) {
        s->ci.pNext = s->red.sType ? &s->red : NULL;
        if (td->vk.CreateSampler(d->dev, &s->ci, NULL, &s->s.sampler)) { s->s.sampler = VK_NULL_HANDLE; bad = 1; break; }
#ifdef NVG_TEX_HAVE_ARGS
        if (s->s.id) nvg_args_heap_update_sampler(d, (uint32_t)s->s.id, s->s.sampler);
#endif
    }
    pthread_mutex_unlock(&td->mu);
    return bad ? -1 : 0;
}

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
    s->ci = *ci; s->ci.pNext = NULL;
    for (const VkBaseInStructure *q = ci->pNext; q; q = q->pNext)
        if (q->sType == VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO) { s->red = *(const VkSamplerReductionModeCreateInfo *)q; s->red.pNext = NULL; }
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
    if (!d) { *out = NULL; return -1; }
    NVG_GATE(d);
    return create(d, ci, 0, out);
}

void nvg_sampler_destroy(struct nvg_device *d, struct nvg_sampler *ns)
{
    NVG_GATE(d);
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
    /* Metal takes any float here and the hardware clamps: a bias past the device's range is clamped to it, NaN is 0;
     * clamps below 0 are level 0 (the same floor in Vulkan), a NaN or inverted pair keeps what is valid of it. These
     * were refused (every sampler of such an app failed and it drew without textures). */
    float bias = m->lod_bias == m->lod_bias ? m->lod_bias : 0;
    if (bias > lim->maxSamplerLodBias) bias = lim->maxSamplerLodBias;
    if (bias < -lim->maxSamplerLodBias) bias = -lim->maxSamplerLodBias;
    ci.mipLodBias = bias;
    float lo = m->lod_min, hi = m->lod_max;
    if (lo != lo || lo < 0) lo = 0;
    if (hi != hi) hi = VK_LOD_CLAMP_NONE;
    if (hi < 0) hi = 0;
    if (hi > VK_LOD_CLAMP_NONE) hi = VK_LOD_CLAMP_NONE;   /* Metal's default FLT_MAX: no clamp */
    if (lo > hi) lo = hi;
    if (m->mip_filter == 0) {   /* not mipmapped: the base level only (Vulkan's way: maxLod 0.25 with nearest mipmaps) */
        ci.minLod = 0; ci.maxLod = 0.25f;
    } else { ci.minLod = lo; ci.maxLod = hi; }
    if (!m->normalized) {
        /* pixel coordinates read level 0 only: a mip filter or anisotropy there changes nothing and is dropped, as
         * Metal's drivers do; what would change the texels read (two filters, wrapping, comparison) stays refused */
        an = 1; ci.anisotropyEnable = VK_FALSE; ci.maxAnisotropy = 1; ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        if (m->min_filter != m->mag_filter || m->compare ||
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

/* ---- constexpr samplers ------------------------------------------------------------------------------------------- */
/* AIR's __air_sampler_state, word 0 (measured with Apple's metal compiler on 25G342, 05-dic, one function per value:
 * metal/frontal/tools/constexpr-samplers/):
 *   bits  0-2   s address      0 clamp_to_zero or clamp_to_border (the border color says which), 1 clamp_to_edge,
 *   bits  3-5   t address        2 repeat, 3 mirrored_repeat
 *   bits  6-8   r address
 *   bits  9-10  mag filter     0 nearest, 1 linear
 *   bits 11-12  min filter
 *   bits 13-14  mip filter     0 none, 1 nearest, 2 linear
 *   bit  15     coord::pixel
 *   bits 16-19  compare        1 less, 2 less_equal, 3 greater, 4 greater_equal, 5 equal, 6 not_equal, 7 always,
 *                              8 never (also what a sampler without compare_func gets: MSL has no compare_func::none)
 *   bits 20-23  max_anisotropy - 1
 *   bits 24-39  lod_clamp min  as a half
 *   bits 40-55  lod_clamp max  as a half (0x7bff, the largest half, when not given)
 *   bits 56-57  border color   0 transparent black, 1 opaque black, 2 opaque white
 * Word 1 was 0 in every one of them. Any value outside these, or any other bit set, is refused: it is not measured. */
static float half_to_float(uint16_t h)   /* exact: every half is a float */
{
    uint32_t sign = (uint32_t)(h >> 15) << 31, e = (h >> 10) & 31u, f = h & 1023u, bits;
    if (e == 31) bits = sign | 0x7f800000u | (f << 13);                    /* inf, nan */
    else if (e) bits = sign | ((e + 112u) << 23) | (f << 13);              /* normal */
    else if (!f) bits = sign;                                                /* zero */
    else {                                                                   /* subnormal: normalize */
        e = 113;
        while (!(f & 1024u)) { f <<= 1; e--; }
        bits = sign | (e << 23) | ((f & 1023u) << 13);
    }
    float v;
    memcpy(&v, &bits, sizeof v);
    return v;
}
int nvg_sampler_desc_from_air(uint64_t w0, uint64_t w1, struct nvg_sampler_desc *m, char *why, size_t n)
{
    static const uint32_t addr[4] = { 4 /* ClampToZero, or ClampToBorderColor: below */, 0 /* ClampToEdge */, 2 /* Repeat */,
                                      3 /* MirrorRepeat */ };
    static const uint32_t cmp[9] = { UINT32_MAX, 1 /* Less */, 3 /* LessEqual */, 4 /* Greater */, 6 /* GreaterEqual */,
                                     2 /* Equal */, 5 /* NotEqual */, 7 /* Always */, 0 /* Never */ };
    memset(m, 0, sizeof *m);
    nvg_say(why, n, "ok");
    uint32_t s = w0 & 7, t = (w0 >> 3) & 7, r = (w0 >> 6) & 7, mag = (w0 >> 9) & 3, min = (w0 >> 11) & 3, mip = (w0 >> 13) & 3;
    uint32_t c = (w0 >> 16) & 15, an = (uint32_t)((w0 >> 20) & 15) + 1, border = (w0 >> 56) & 3;
    if (w1 || (w0 >> 58)) {
        nvg_say(why, n, "constexpr sampler 0x%016llx 0x%016llx: bits nobody measured (only word 0, bits 0-57, are known)",
                (unsigned long long)w0, (unsigned long long)w1);
        return -1;
    }
    if (s > 3 || t > 3 || r > 3) { nvg_say(why, n, "constexpr sampler 0x%016llx: address mode %u not measured", (unsigned long long)w0, s > 3 ? s : t > 3 ? t : r); return -1; }
    if (mag > 1 || min > 1) { nvg_say(why, n, "constexpr sampler 0x%016llx: filter %u (bicubic or unknown) is not supported", (unsigned long long)w0, mag > 1 ? mag : min); return -1; }
    if (mip > 2) { nvg_say(why, n, "constexpr sampler 0x%016llx: mip filter %u not measured", (unsigned long long)w0, mip); return -1; }
    if (c == 0 || c > 8) { nvg_say(why, n, "constexpr sampler 0x%016llx: compare function %u not measured", (unsigned long long)w0, c); return -1; }
    if (border > 2) { nvg_say(why, n, "constexpr sampler 0x%016llx: border color %u not measured", (unsigned long long)w0, border); return -1; }
    m->s = addr[s]; m->t = addr[t]; m->r = addr[r];
    if (border) {   /* clamp_to_border with a color that is not transparent black */
        if (!s) m->s = 5;
        if (!t) m->t = 5;
        if (!r) m->r = 5;
    }
    m->border = border;
    m->mag_filter = mag; m->min_filter = min; m->mip_filter = mip;
    m->normalized = !((w0 >> 15) & 1);
    m->compare = cmp[c];
    m->max_anisotropy = an;
    uint16_t lo = (uint16_t)(w0 >> 24), hi = (uint16_t)(w0 >> 40);
    m->lod_min = half_to_float(lo);
    m->lod_max = hi == 0x7bff ? FLT_MAX : half_to_float(hi);   /* not given: Metal's FLT_MAX, no clamp */
    return 0;
}

/* the value of "key": in one reflection object [o, e) (a number, or the first one of an array) */
static int json_u64(const char *o, const char *e, const char *key, unsigned idx, uint64_t *v)
{
    char k[32];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(o, k);
    if (!p || p >= e) return -1;
    p += strlen(k);
    if (*p == '[') {
        p++;
        for (unsigned i = 0; i < idx; i++) { p = strchr(p, ','); if (!p || p >= e) return -1; p++; }
    } else if (idx) return -1;
    char *end;
    *v = strtoull(p, &end, 10);
    return end == p || end > e ? -1 : 0;
}
int nvg_static_samplers_from_reflection(struct nvg_device *d, const char *json, struct nvg_static_samplers *out, char *why,
                                        size_t n)
{
    memset(out, 0, sizeof *out);
    nvg_say(why, n, "ok");
    const char *rs = json ? strstr(json, "\"resources\":[") : NULL;
    if (!rs) { nvg_say(why, n, "the reflection has no resources"); return -1; }
    /* inside an object an array ("words") ends with "]}"; the list ends with "]," and the next key, or "]}" at the end */
    const char *re = strstr(rs, "],\"");
    if (!re) re = strrchr(rs, ']');
    if (!re) { nvg_say(why, n, "the reflection's resources do not end"); return -1; }
    for (const char *o = rs; (o = strstr(o, "{\"kind\":\"")) && o < re; o++) {
        const char *e = strchr(o, '}');
        if (!e || e > re) { nvg_say(why, n, "a resource of the reflection does not end"); goto fail; }
        if (strncmp(o + 9, "sampler\"", 8)) continue;
        uint64_t slot, binding, w0, w1;
        if (json_u64(o, e, "slot", 0, &slot) || json_u64(o, e, "binding", 0, &binding)) {
            nvg_say(why, n, "a sampler of the reflection has no slot or binding"); goto fail;
        }
        if (slot < NVG_STATIC_SAMPLER_FIRST) continue;   /* a [[sampler(n)]] argument: the app binds it */
        if (slot >= NVG_BIND_SAMPLER_COUNT || binding != NVG_BIND_SAMPLER_FIRST + slot) {
            nvg_say(why, n, "constexpr sampler %llu at binding %llu: past the %u sampler bindings of a stage", (unsigned long long)(slot - NVG_STATIC_SAMPLER_FIRST),
                    (unsigned long long)binding, NVG_BIND_SAMPLER_COUNT - NVG_STATIC_SAMPLER_FIRST);
            goto fail;
        }
        if (json_u64(o, e, "words", 0, &w0) || json_u64(o, e, "words", 1, &w1)) { nvg_say(why, n, "a constexpr sampler without its words"); goto fail; }
        struct nvg_sampler_desc m;
        if (nvg_sampler_desc_from_air(w0, w1, &m, why, n)) goto fail;
        struct nvg_sampler *sm;
        char sub[200];
        int r = nvg_sampler_from_metal(d, &m, &sm, sub, sizeof sub);
        if (r) { nvg_say(why, n, "constexpr sampler 0x%016llx: %s", (unsigned long long)w0, sub); goto fail; }
        out->e[out->n].slot = (uint32_t)slot;
        out->e[out->n].s = sm;
        out->e[out->n].air = w0;
        out->n++;
        if (out->n == NVG_BIND_SAMPLER_COUNT - NVG_STATIC_SAMPLER_FIRST) break;
    }
    return 0;
fail:
    nvg_static_samplers_release(d, out);
    return -1;
}
void nvg_static_samplers_release(struct nvg_device *d, struct nvg_static_samplers *ss)
{
    for (uint32_t i = 0; i < ss->n; i++) nvg_sampler_destroy(d, ss->e[i].s);
    memset(ss, 0, sizeof *ss);
}
