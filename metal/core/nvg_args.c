/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core, package "argumentos" (nvg_args.h). */
#include "nvg_args.h"
#include "nvg_device_internal.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ==== per-device state (slot NVG_EXT_ARGS) ========================================================================== */
struct space {                     /* one index space of the heap: 1..limit, freed indices reused after the GPU */
    uint32_t next, limit, live;
    uint32_t *free; size_t nfree, cap;
};
struct args_dev {
    pthread_mutex_t mu;            /* the heap's descriptor set (vkUpdateDescriptorSets is externally synchronized) */
    int tried;
    VkDescriptorSetLayout layout;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    struct nvg_args_heap_info info;
    struct space tex, smp;
    VkPipelineLayout heap_layouts[8]; unsigned nheap_layouts;
    PFN_vkCmdDispatchIndirect CmdDispatchIndirect;
    PFN_vkCmdDrawIndirect CmdDrawIndirect;
    PFN_vkCmdDrawIndexedIndirect CmdDrawIndexedIndirect;
    PFN_vkGetMemoryHostPointerPropertiesEXT GetMemoryHostPointerProperties;
};

static void *dev_make(struct nvg_device *d)
{
    struct args_dev *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    pthread_mutex_init(&a->mu, NULL);
    a->CmdDispatchIndirect = (PFN_vkCmdDispatchIndirect)d->gdpa(d->dev, "vkCmdDispatchIndirect");
    a->CmdDrawIndirect = (PFN_vkCmdDrawIndirect)d->gdpa(d->dev, "vkCmdDrawIndirect");
    a->CmdDrawIndexedIndirect = (PFN_vkCmdDrawIndexedIndirect)d->gdpa(d->dev, "vkCmdDrawIndexedIndirect");
    if (d->caps.external_memory_host)
        a->GetMemoryHostPointerProperties = (PFN_vkGetMemoryHostPointerPropertiesEXT)d->gdpa(d->dev, "vkGetMemoryHostPointerPropertiesEXT");
    return a;
}
static void dev_destroy(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    if (a->pool) d->vk.DestroyDescriptorPool(d->dev, a->pool, NULL);
    if (a->layout) d->vk.DestroyDescriptorSetLayout(d->dev, a->layout, NULL);
    free(a->tex.free); free(a->smp.free);
    pthread_mutex_destroy(&a->mu);
    free(a);
}
static struct args_dev *dev_state(struct nvg_device *d) { return nvg_dev_ext(d, NVG_EXT_ARGS, dev_make, dev_destroy); }

/* ==== set 2: the bindless heap ====================================================================================== */
static const VkDescriptorType heap_type[NVG_HEAP_BINDINGS] = {
    VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
    VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
};
static const uint32_t heap_abi[NVG_HEAP_BINDINGS] = {
    NVG_HEAP_SAMPLED_IMAGES, NVG_HEAP_SAMPLERS, NVG_HEAP_STORAGE_IMAGES, NVG_HEAP_UNIFORM_TEXELS, NVG_HEAP_STORAGE_TEXELS
};
static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* under a->mu: makes the heap once; its absence is remembered with the reason */
static int heap_ensure(struct nvg_device *d, struct args_dev *a)
{
    if (a->tried) return a->info.ok ? 0 : -1;
    a->tried = 1;
    struct nvg_args_heap_info *in = &a->info;
    const struct nvg_device_caps *c = &d->caps;
    if (!c->descriptor_indexing) {
        snprintf(in->why, sizeof in->why, "the device lacks the descriptor indexing features of a bindless heap");
        return -1;
    }
    /* the ABI's counts, within the device's update-after-bind limits: uniform texel buffers count as sampled images and
     * storage texel buffers as storage images, so each pair shares its limit */
    uint32_t n[NVG_HEAP_BINDINGS];
    for (int i = 0; i < NVG_HEAP_BINDINGS; i++) n[i] = heap_abi[i];
    n[NVG_HEAP_BIND_SAMPLED] = min32(n[NVG_HEAP_BIND_SAMPLED], c->uab_sampled_images / 2);
    n[NVG_HEAP_BIND_UNIFORM_TEXELS] = min32(n[NVG_HEAP_BIND_UNIFORM_TEXELS], c->uab_sampled_images / 2);
    n[NVG_HEAP_BIND_STORAGE] = min32(n[NVG_HEAP_BIND_STORAGE], c->uab_storage_images / 2);
    n[NVG_HEAP_BIND_STORAGE_TEXELS] = min32(n[NVG_HEAP_BIND_STORAGE_TEXELS], c->uab_storage_images / 2);
    n[NVG_HEAP_BIND_SAMPLERS] = min32(n[NVG_HEAP_BIND_SAMPLERS], c->uab_samplers);
    uint64_t total = 0;
    for (int i = 0; i < NVG_HEAP_BINDINGS; i++) total += n[i];
    if (total > c->uab_resources) {   /* scale every binding down to the device's total */
        for (int i = 0; i < NVG_HEAP_BINDINGS; i++) n[i] = (uint32_t)((uint64_t)n[i] * c->uab_resources / total);
    }
    for (int i = 0; i < NVG_HEAP_BINDINGS; i++)
        if (n[i] < 2) {
            snprintf(in->why, sizeof in->why, "the device's update-after-bind limits leave binding %d of the heap empty", i);
            return -1;
        }
    VkDescriptorSetLayoutBinding b[NVG_HEAP_BINDINGS];
    VkDescriptorBindingFlags f[NVG_HEAP_BINDINGS];
    VkDescriptorPoolSize ps[NVG_HEAP_BINDINGS];
    for (uint32_t i = 0; i < NVG_HEAP_BINDINGS; i++) {
        b[i] = (VkDescriptorSetLayoutBinding){ i, heap_type[i], n[i], VK_SHADER_STAGE_ALL, NULL };
        f[i] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
               VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
        ps[i] = (VkDescriptorPoolSize){ heap_type[i], n[i] };
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo fi = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL,
                                                       NVG_HEAP_BINDINGS, f };
    VkDescriptorSetLayoutCreateInfo li = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &fi,
                                           VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, NVG_HEAP_BINDINGS, b };
    VkResult r = d->vk.CreateDescriptorSetLayout(d->dev, &li, NULL, &a->layout);
    if (r) { a->layout = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap set layout: %d", r); return -1; }
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL,
                                      VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, 1, NVG_HEAP_BINDINGS, ps };
    if ((r = d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &a->pool))) {
        a->pool = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap descriptor pool: %d", r); return -1;
    }
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, a->pool, 1, &a->layout };
    if ((r = d->vk.AllocateDescriptorSets(d->dev, &ai, &a->set))) { snprintf(in->why, sizeof in->why, "heap descriptor set: %d", r); return -1; }
    memcpy(in->count, n, sizeof n);
    /* a texture's one index is valid in bindings 0, 2, 3 and 4; the mask is what the shader reads of a handle */
    uint32_t t = min32(min32(n[0], n[2]), min32(n[3], n[4]));
    a->tex.limit = min32(t - 1, NVG_ARGS_TEXTURE_INDEX_MASK);
    a->smp.limit = min32(n[1] - 1, NVG_ARGS_SAMPLER_INDEX_MASK);
    a->tex.next = a->smp.next = 1;   /* index 0 is "no resource" */
    in->textures = a->tex.limit; in->samplers = a->smp.limit;
    in->ok = 1;
    snprintf(in->why, sizeof in->why, "ok");
    return 0;
}

VkDescriptorSetLayout nvg_args_heap_layout(struct nvg_device *d)
{
    struct args_dev *a = dev_state(d);
    if (!a) return VK_NULL_HANDLE;
    pthread_mutex_lock(&a->mu);
    VkDescriptorSetLayout l = heap_ensure(d, a) ? VK_NULL_HANDLE : a->layout;
    pthread_mutex_unlock(&a->mu);
    return l;
}
VkDescriptorSet nvg_args_heap_set(struct nvg_device *d)
{
    struct args_dev *a = dev_state(d);
    if (!a) return VK_NULL_HANDLE;
    pthread_mutex_lock(&a->mu);
    VkDescriptorSet s = heap_ensure(d, a) ? VK_NULL_HANDLE : a->set;
    pthread_mutex_unlock(&a->mu);
    return s;
}
struct nvg_args_heap_info nvg_args_heap_info(struct nvg_device *d)
{
    struct nvg_args_heap_info in = { 0 };
    struct args_dev *a = dev_state(d);
    if (!a) { snprintf(in.why, sizeof in.why, "out of memory"); return in; }
    pthread_mutex_lock(&a->mu);
    heap_ensure(d, a);
    in = a->info;
    in.live_textures = a->tex.live; in.live_samplers = a->smp.live;
    pthread_mutex_unlock(&a->mu);
    return in;
}

static uint32_t space_take(struct space *s)
{
    uint32_t i = 0;
    if (s->nfree) i = s->free[--s->nfree];
    else if (s->next <= s->limit) i = s->next++;
    if (i) s->live++;
    return i;
}
static int space_give(struct space *s, uint32_t i)
{
    if (nvg_grow((void **)&s->free, &s->cap, s->nfree + 1, sizeof *s->free)) return -1;
    s->free[s->nfree++] = i;
    return 0;
}

/* writes the views of one index under a->mu; kind 0 images, 1 texel buffers, 2 sampler */
static uint32_t heap_put(struct nvg_device *d, int kind, VkImageView v0, VkImageView v1, VkBufferView t0, VkBufferView t1,
                         VkSampler smp, char *why, size_t why_len)
{
    struct args_dev *a = dev_state(d);
    if (!a) { nvg_say(why, why_len, "out of memory"); return 0; }
    pthread_mutex_lock(&a->mu);
    if (heap_ensure(d, a)) { nvg_say(why, why_len, "no bindless heap: %s", a->info.why); pthread_mutex_unlock(&a->mu); return 0; }
    struct space *s = kind == 2 ? &a->smp : &a->tex;
    uint32_t i = space_take(s);
    if (!i) {
        nvg_say(why, why_len, "the bindless heap has no free %s index (%u in use)", kind == 2 ? "sampler" : "texture", s->live);
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, v0, VK_IMAGE_LAYOUT_GENERAL }, { VK_NULL_HANDLE, v1, VK_IMAGE_LAYOUT_GENERAL } };
    VkDescriptorImageInfo si = { smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkBufferView tv[2] = { t0, t1 };
    VkWriteDescriptorSet w[2];
    uint32_t nw = 0;
    if (kind == 0) {
        if (v0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1,
                                                  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL };
        if (v1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL };
    } else if (kind == 1) {
        if (t0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &tv[0] };
        if (t1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &tv[1] };
    } else {
        w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, i, 1,
                                          VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
    }
    if (!nw) {
        s->live--; space_give(s, i);
        nvg_say(why, why_len, "no view to put in the heap");
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
    return i;
}
uint32_t nvg_args_heap_texture(struct nvg_device *d, VkImageView sampled, VkImageView storage, char *why, size_t why_len)
{
    return heap_put(d, 0, sampled, storage, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, why, why_len);
}
uint32_t nvg_args_heap_texel_buffer(struct nvg_device *d, VkBufferView uniform, VkBufferView storage, char *why, size_t why_len)
{
    return heap_put(d, 1, VK_NULL_HANDLE, VK_NULL_HANDLE, uniform, storage, VK_NULL_HANDLE, why, why_len);
}
uint32_t nvg_args_heap_sampler(struct nvg_device *d, VkSampler s, char *why, size_t why_len)
{
    if (!s) { nvg_say(why, why_len, "no sampler"); return 0; }
    return heap_put(d, 2, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, s, why, why_len);
}

#define REL_SAMPLER 0x80000000u
static void heap_reuse(struct nvg_device *d, void *arg)
{
    uint32_t v = (uint32_t)(uintptr_t)arg;
    struct args_dev *a = dev_state(d);
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    struct space *s = (v & REL_SAMPLER) ? &a->smp : &a->tex;
    if (!space_give(s, v & ~REL_SAMPLER)) s->live--;   /* no memory: the index is lost, never handed out twice */
    pthread_mutex_unlock(&a->mu);
}
void nvg_args_heap_release(struct nvg_device *d, int kind, uint32_t index)
{
    if (!index || (kind != NVG_ARGS_HEAP_TEXTURE && kind != NVG_ARGS_HEAP_SAMPLER)) return;
    uint32_t v = index | (kind == NVG_ARGS_HEAP_SAMPLER ? REL_SAMPLER : 0);
    if (nvg_dev_defer_fn(d, heap_reuse, (void *)(uintptr_t)v)) {
        /* no memory to park it: the index stays taken (a leak of one slot, never a reuse while the GPU reads it) */
    }
}

/* ==== per-command-buffer state ======================================================================================= */
struct bound { VkCommandBuffer cb; VkPipelineBindPoint bp; VkPipelineLayout layout; };
struct args_cmd {
    struct nvg_hz_use *u; size_t n, cap;
    struct bound b[16]; unsigned nb;
};
static void *cmd_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct args_cmd)); }
static void cmd_release(struct nvg_cmd *c, void *p)
{
    (void)c;
    struct args_cmd *x = p;
    free(x->u);
    free(x);
}
static struct args_cmd *cmd_state(struct nvg_cmd *c) { return nvg_cmd_ext(c, NVG_EXT_ARGS, cmd_make, cmd_release); }

void nvg_args_layout_has_heap(struct nvg_device *d, VkPipelineLayout layout)
{
    struct args_dev *a = dev_state(d);
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    if (a->nheap_layouts < sizeof a->heap_layouts / sizeof a->heap_layouts[0]) a->heap_layouts[a->nheap_layouts++] = layout;
    pthread_mutex_unlock(&a->mu);
}
int nvg_args_layout_heap(struct nvg_device *d, VkPipelineLayout layout)
{
    struct args_dev *a = dev_state(d);
    if (!a) return 0;
    int r = 0;
    pthread_mutex_lock(&a->mu);
    for (unsigned i = 0; i < a->nheap_layouts; i++) r |= a->heap_layouts[i] == layout;
    pthread_mutex_unlock(&a->mu);
    return r;
}

int nvg_args_bind_heap(struct nvg_cmd *c, VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout layout)
{
    struct nvg_device *d = c->d;
    struct args_cmd *x = cmd_state(c);
    if (!x) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "argument state"); return -1; }
    for (unsigned i = 0; i < x->nb; i++)
        if (x->b[i].cb == cb && x->b[i].bp == bp && x->b[i].layout == layout) return 0;
    VkDescriptorSet s = nvg_args_heap_set(d);
    if (!s) {
        nvg_cmd_fail(c, -1, "a pipeline needs the bindless heap and the device has none: %s", nvg_args_heap_info(d).why);
        return -1;
    }
    d->vk.CmdBindDescriptorSets(cb, bp, layout, NVG_SET_HEAP, 1, &s, 0, NULL);
    if (x->nb < sizeof x->b / sizeof x->b[0]) x->b[x->nb++] = (struct bound){ cb, bp, layout };
    return 0;
}

/* ==== useResource / useHeap ========================================================================================= */
int nvg_args_use(struct nvg_cmd *c, nvg_rid rid, uint32_t usage, uint64_t stages)
{
    if (!rid) return 0;   /* untracked: the app orders it with fences and events */
    struct args_cmd *x = cmd_state(c);
    if (!x) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "argument state"); return -1; }
    uint32_t mips = 0, layers = 0;
    struct nvg_hz *h = nvg_pq_hazards_lock(c->d->pq);
    int known = nvg_hz_shape(h, rid, &mips, &layers);
    nvg_pq_hazards_unlock(c->d->pq);
    if (known) { nvg_cmd_fail(c, -1, "useResource of a resource the device does not track (0x%llx)", (unsigned long long)rid); return -1; }
    uint64_t access = 0;
    if (usage & (NVG_USAGE_READ | NVG_USAGE_SAMPLE) || !usage) access |= NVG_ACCESS_SHADER_READ;
    if (usage & NVG_USAGE_WRITE) access |= NVG_ACCESS_SHADER_WRITE;
    for (size_t i = 0; i < x->n; i++)
        if (x->u[i].rid == rid) { x->u[i].stages |= stages; x->u[i].access |= access; return 0; }
    if (nvg_grow((void **)&x->u, &x->cap, x->n + 1, sizeof *x->u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "useResource"); return -1; }
    x->u[x->n++] = (struct nvg_hz_use){ rid, 0, mips, 0, layers, stages, access, mips ? NVG_LAYOUT_GENERAL : 0 };
    return 0;
}
size_t nvg_args_encoder_uses(struct nvg_cmd *c, const struct nvg_hz_use **u)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    *u = x ? x->u : NULL;
    return x ? x->n : 0;
}
void nvg_args_encoder_end(struct nvg_cmd *c)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    if (x) x->n = 0;
}

/* ==== argument encoders ============================================================================================= */
static uint32_t vec_size(uint32_t scalar, uint32_t n) { return scalar * (n == 3 ? 4 : n); }
uint32_t nvg_args_type_size(uint32_t t, uint32_t *align)
{
    uint32_t s = 0, a = 0;
    /* scalar and vector families: base type, scalar size */
    static const struct { uint32_t base, size; } fam[] = {
        { 3, 4 }, { 16, 2 }, { 29, 4 }, { 33, 4 }, { 37, 2 }, { 41, 2 }, { 45, 1 }, { 49, 1 }, { 53, 1 }, { 81, 8 }, { 85, 8 }, { 121, 2 }
    };
    for (unsigned i = 0; i < sizeof fam / sizeof fam[0] && !s; i++)
        if (t >= fam[i].base && t < fam[i].base + 4) { s = a = vec_size(fam[i].size, t - fam[i].base + 1); }
    /* matrices: floatCxR 7..15 and halfCxR 20..28, C columns of R-vectors */
    if (!s && ((t >= 7 && t <= 15) || (t >= 20 && t <= 28))) {
        uint32_t k = t >= 20 ? t - 20 : t - 7, cols = 2 + k / 3, rows = 2 + k % 3, sc = t >= 20 ? 2 : 4;
        a = vec_size(sc, rows); s = cols * a;
    }
    /* packed pixel types (r8unorm<T> ... rgb9e5<T>) */
    static const uint8_t px[] = { 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 8, 8, 4, 4, 4 };
    if (!s && t >= NVG_DT_R8UNORM && t <= NVG_DT_RGB9E5FLOAT) s = a = px[t - NVG_DT_R8UNORM];
    if (align) *align = a;
    return s;
}

static int cmp_desc(const void *x, const void *y)
{
    const struct nvg_arg_desc *a = x, *b = y;
    return a->index < b->index ? -1 : a->index > b->index;
}
struct nvg_arg_layout *nvg_args_layout(const struct nvg_arg_desc *in, uint32_t n, char *why, size_t why_len)
{
    if (!n) { nvg_say(why, why_len, "an argument encoder with no arguments"); return NULL; }
    struct nvg_arg_desc *a = malloc(n * sizeof *a);
    struct nvg_arg_layout *l = calloc(1, sizeof *l + n * sizeof l->m[0]);
    if (!a || !l) { free(a); free(l); nvg_say(why, why_len, "out of memory"); return NULL; }
    memcpy(a, in, n * sizeof *a);
    qsort(a, n, sizeof *a, cmp_desc);
    uint64_t off = 0;
    uint32_t maxa = 1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t count = a[i].array_length ? a[i].array_length : 1, size, al;
        switch (a[i].data_type) {
        case NVG_DT_POINTER: case NVG_DT_TEXTURE: case NVG_DT_SAMPLER: size = al = 8; break;
        case NVG_DT_INDIRECT_COMMAND_BUFFER:
            nvg_say(why, why_len, "argument %u: indirect command buffers are not supported", a[i].index); goto fail;
        case NVG_DT_RENDER_PIPELINE: case NVG_DT_COMPUTE_PIPELINE:
            nvg_say(why, why_len, "argument %u: pipeline states in argument buffers are not supported", a[i].index); goto fail;
        case NVG_DT_VISIBLE_FUNCTION_TABLE: case NVG_DT_INTERSECTION_FUNCTION_TABLE:
            nvg_say(why, why_len, "argument %u: function tables are not supported (no function pointers)", a[i].index); goto fail;
        case NVG_DT_PRIMITIVE_ACCELERATION_STRUCTURE: case NVG_DT_INSTANCE_ACCELERATION_STRUCTURE:
            nvg_say(why, why_len, "argument %u: acceleration structures are not supported", a[i].index); goto fail;
        case NVG_DT_STRUCT: case NVG_DT_ARRAY:
            nvg_say(why, why_len, "argument %u: an inline %s has no size in an MTLArgumentDescriptor (encode it from the "
                    "function's reflection)", a[i].index, a[i].data_type == NVG_DT_STRUCT ? "struct" : "array");
            goto fail;
        default:
            if (!(size = nvg_args_type_size(a[i].data_type, &al))) {
                nvg_say(why, why_len, "argument %u: MTLDataType %u is not a type an argument buffer holds", a[i].index, a[i].data_type);
                goto fail;
            }
            if (a[i].constant_block_alignment > al) {
                uint32_t cb = a[i].constant_block_alignment;
                if (cb & (cb - 1)) { nvg_say(why, why_len, "argument %u: constantBlockAlignment %u is not a power of two", a[i].index, cb); goto fail; }
                al = cb;
            }
        }
        if (i && (uint64_t)a[i - 1].index + (a[i - 1].array_length ? a[i - 1].array_length : 1) > a[i].index) {
            nvg_say(why, why_len, "arguments %u and %u overlap", a[i - 1].index, a[i].index); goto fail;
        }
        off = (off + al - 1) & ~(uint64_t)(al - 1);
        uint32_t stride = (size + al - 1) & ~(al - 1);
        l->m[i] = (struct nvg_arg_member){ a[i].index, count, a[i].data_type, (uint32_t)off, stride, size };
        off += (uint64_t)stride * count;
        if (off > UINT32_MAX / 2) { nvg_say(why, why_len, "argument buffer larger than 2 GiB"); goto fail; }
        if (al > maxa) maxa = al;
    }
    l->count = n;
    l->alignment = maxa;
    l->length = (uint32_t)((off + maxa - 1) & ~(uint64_t)(maxa - 1));
    free(a);
    nvg_say(why, why_len, "ok");
    return l;
fail:
    free(a); free(l);
    return NULL;
}
const struct nvg_arg_member *nvg_args_find(const struct nvg_arg_layout *l, uint32_t index, uint32_t *offset)
{
    for (uint32_t i = 0; i < l->count; i++) {
        const struct nvg_arg_member *m = &l->m[i];
        if (index >= m->index && index - m->index < m->count) {
            if (offset) *offset = m->offset + (index - m->index) * m->stride;
            return m;
        }
    }
    return NULL;
}

/* ==== indirect work ================================================================================================= */
void nvg_args_indirect_push(const uint32_t tg[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = 0x80000000u | tg[i];   /* threads_per_grid = nctaid x tg (air2nvvm) */
        w[3 + i] = 0;                 /* thread_base */
        w[6 + i] = 0;                 /* threadgroup_base */
        w[9 + i] = 0x80000000u;       /* threadgroups_per_grid = nctaid */
    }
}
struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b)
{
    return (struct nvg_hz_use){ b ? b->rid : 0, 0, 0, 0, 0, NVG_STAGE_DRAW_INDIRECT, NVG_ACCESS_INDIRECT_COMMAND_READ, 0 };
}
static int indirect_ok(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, uint64_t bytes, const char *what)
{
    if (c->error) return 0;
    if (!b || (off & 3) || off > b->length || bytes > b->length - off) {
        nvg_cmd_fail(c, -1, "%s: %llu bytes at offset %llu are not inside the indirect buffer, or the offset is not a "
                     "multiple of 4", what, (unsigned long long)bytes, (unsigned long long)off);
        return 0;
    }
    return 1;
}

int nvg_args_dispatch_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3])
{
    struct nvg_device *d = c->d;
    if (!c->in_compute || !c->kernel) { nvg_cmd_fail(c, -1, "indirect dispatch with no compute pipeline"); return -1; }
    if (!indirect_ok(c, b, off, 12, "dispatchThreadgroupsWithIndirectBuffer")) return -1;
    struct args_dev *a = dev_state(d);
    if (!a || !a->CmdDispatchIndirect) { nvg_cmd_fail(c, -1, "the device has no vkCmdDispatchIndirect"); return -1; }
    VkPipeline pipe;
    VkResult r = nvg_kernel_variant(c->kernel, tg, c->tg_len, &pipe);
    if (r) { nvg_cmd_fail(c, r, "kernel for threadgroup %ux%ux%u: %d", tg[0], tg[1], tg[2], r); return -1; }
    /* hazards: the bound buffers (read and written, as nvg_compute_dispatch_*), the encoder's useResource set, and the
     * indirect arguments read by the dispatch itself */
    const struct nvg_hz_use *eu;
    size_t ne = nvg_args_encoder_uses(c, &eu);
    struct nvg_hz_use *u = malloc((NVG_ADDRESS_TABLE_ENTRIES + ne + 1) * sizeof *u);
    if (!u) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "indirect dispatch"); return -1; }
    size_t nu = 0;
    for (unsigned i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++)
        if (c->buf[i])
            u[nu++] = (struct nvg_hz_use){ c->buf[i]->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER,
                                           NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE, 0 };
    for (size_t i = 0; i < ne; i++) {
        u[nu] = eu[i];
        u[nu++].stages = (eu[i].stages & NVG_STAGE_COMPUTE_SHADER) ? eu[i].stages : NVG_STAGE_COMPUTE_SHADER;
    }
    u[nu++] = nvg_args_indirect_use(b);
    int e = nvg_cmd_point(c, u, nu);
    free(u);
    if (e) return -1;
    if (d->ubo_align > 256) { nvg_cmd_fail(c, -1, "uniform offset alignment %llu above 256", (unsigned long long)d->ubo_align); return -1; }
    void *cpu; VkBuffer tb; uint64_t toff; VkDeviceAddress ta;
    if ((e = nvg_cmd_upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &cpu, &tb, &toff, &ta))) {
        nvg_cmd_fail(c, e, "upload memory for the address table: %d", e); return -1;
    }
    memcpy(cpu, c->addr, sizeof c->addr);
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    uint32_t dyn = (uint32_t)toff;
    d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout, NVG_SET_ARGS, 1, &c->chunks->set, 1, &dyn);
    if (nvg_args_layout_heap(d, d->layout) && nvg_args_bind_heap(c, cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout)) return -1;
    if (pipe != c->bound) { d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe); c->bound = pipe; }
    uint32_t w[12];
    nvg_args_indirect_push(tg, w);
    d->vk.CmdPushConstants(cb, d->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof w, w);
    a->CmdDispatchIndirect(cb, b->buffer, off);
    return 0;
}

static int draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, int indexed)
{
    const char *what = indexed ? "drawIndexedPrimitives:indirectBuffer:" : "drawPrimitives:indirectBuffer:";
    if (!indirect_ok(c, b, off, indexed ? 20 : 16, what)) return -1;
    if (!c->d->caps.draw_indirect_first_instance) {
        nvg_cmd_fail(c, -1, "%s: the device lacks drawIndirectFirstInstance (baseInstance of the arguments)", what);
        return -1;
    }
    struct args_dev *a = dev_state(c->d);
    if (!a || !a->CmdDrawIndirect || !a->CmdDrawIndexedIndirect) { nvg_cmd_fail(c, -1, "%s: no entry point", what); return -1; }
    if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off, 1, 20);
    else a->CmdDrawIndirect(cb, b->buffer, off, 1, 16);
    return 0;
}
int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 0);
}
int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 1);
}

/* ==== no-copy buffers ================================================================================================ */
struct nocopy { struct nvg_buffer b; VkDeviceMemory memory; void (*done)(void *); void *ctx; };

static void nocopy_free(struct nvg_device *d, void *arg)
{
    struct nocopy *n = arg;
    struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
    nvg_hz_remove(h, n->b.rid);
    nvg_pq_hazards_unlock(d->pq);
    pthread_mutex_lock(&d->mu);
    nvg_rid_free(d->rids, n->b.rid, 0);
    d->live_buffers--; d->live_bytes -= n->b.length;
    pthread_mutex_unlock(&d->mu);
    d->vk.DestroyBuffer(d->dev, n->b.buffer, NULL);
    d->vk.FreeMemory(d->dev, n->memory, NULL);
    if (n->done) n->done(n->ctx);   /* the app's deallocator: its pages are no longer the GPU's */
    free(n);
}
static void nocopy_release(struct nvg_device *d, struct nvg_buffer *b)
{
    struct nocopy *n = (struct nocopy *)b;
    if (nvg_dev_defer_fn(d, nocopy_free, n)) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        nocopy_free(d, n);
    }
}

int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, void (*done)(void *ctx), void *ctx,
                           struct nvg_buffer **out, char *why, size_t why_len)
{
    *out = NULL;
    const struct nvg_device_caps *c = &d->caps;
    struct args_dev *a = dev_state(d);
    if (!a) { nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!c->external_memory_host || !a->GetMemoryHostPointerProperties) {
        nvg_say(why, why_len, "the device cannot import host memory (VK_EXT_external_memory_host)"); return -1;
    }
    uint64_t al = c->host_pointer_align;
    if (!p || !length || ((uintptr_t)p % al) || (length % al)) {
        nvg_say(why, why_len, "pointer %p and length %llu must be multiples of %llu bytes (a page)", p,
                (unsigned long long)length, (unsigned long long)al);
        return -1;
    }
    VkMemoryHostPointerPropertiesEXT hp = { VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT, NULL, 0 };
    VkResult r = a->GetMemoryHostPointerProperties(d->dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p, &hp);
    if (r || !hp.memoryTypeBits) { nvg_say(why, why_len, "the driver cannot import this pointer (%d)", r); return r ? r : -1; }
    struct nocopy *n = calloc(1, sizeof *n);
    if (!n) { nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, length,
                              VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &n->b.buffer))) { free(n); nvg_say(why, why_len, "vkCreateBuffer: %d", r); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, n->b.buffer, &mr);
    int type = nvg_dev_pick_type(d, mr.memoryTypeBits & hp.memoryTypeBits,
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                 VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
    if (type < 0 || mr.size > length || (mr.alignment && (uintptr_t)p % mr.alignment)) {
        d->vk.DestroyBuffer(d->dev, n->b.buffer, NULL); free(n);
        nvg_say(why, why_len, "no coherent memory type can hold this buffer over the imported pages");
        return -1;
    }
    VkImportMemoryHostPointerInfoEXT im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, NULL,
                                           VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, &im, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, length, (uint32_t)type };
    if ((r = d->vk.AllocateMemory(d->dev, &ai, NULL, &n->memory))) {
        d->vk.DestroyBuffer(d->dev, n->b.buffer, NULL); free(n);
        nvg_say(why, why_len, "importing the pages: %d", r); return r;
    }
    if ((r = d->vk.BindBufferMemory(d->dev, n->b.buffer, n->memory, 0))) {
        d->vk.DestroyBuffer(d->dev, n->b.buffer, NULL); d->vk.FreeMemory(d->dev, n->memory, NULL); free(n);
        nvg_say(why, why_len, "vkBindBufferMemory: %d", r); return r;
    }
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, n->b.buffer };
    n->b.address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
    n->b.contents = p;
    n->b.length = length;
    n->b.storage = NVG_STORAGE_SHARED;
    n->b.al = (struct nvg_allocation){ (uint64_t)n->memory, 0, length, (uint32_t)type, 1, 0, 0 };
    n->b.release = nocopy_release;
    n->done = done; n->ctx = ctx;
    pthread_mutex_lock(&d->mu);
    n->b.rid = nvg_rid_alloc(d->rids, &n->b);
    if (n->b.rid) { d->live_buffers++; d->live_bytes += length; }
    pthread_mutex_unlock(&d->mu);
    int hz = -1;
    if (n->b.rid) {
        struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
        hz = nvg_hz_add_buffer(h, n->b.rid);
        nvg_pq_hazards_unlock(d->pq);
    }
    if (hz) {
        pthread_mutex_lock(&d->mu);
        if (n->b.rid) { nvg_rid_free(d->rids, n->b.rid, 0); d->live_buffers--; d->live_bytes -= length; }
        pthread_mutex_unlock(&d->mu);
        d->vk.DestroyBuffer(d->dev, n->b.buffer, NULL); d->vk.FreeMemory(d->dev, n->memory, NULL); free(n);
        nvg_say(why, why_len, "out of resource ids");
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    *out = &n->b;
    nvg_say(why, why_len, "ok");
    return 0;
}

/* ==== reflection ======================================================================================================= */
/* a small JSON reader: objects, arrays, strings, numbers, true/false/null; enough for air2nvvm's reflection */
enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
struct jv { int t; double num; char *str; struct jv *kid; char **key; size_t n; };
struct jp { const char *s, *e; int depth; const char *err; };
static void jv_free(struct jv *v)
{
    if (!v) return;
    free(v->str);
    for (size_t i = 0; i < v->n; i++) { jv_free(&v->kid[i]); if (v->key) free(v->key[i]); }
    free(v->kid); free(v->key);
}
static void ws(struct jp *p) { while (p->s < p->e && (*p->s == ' ' || *p->s == '\n' || *p->s == '\r' || *p->s == '\t')) p->s++; }
static int jparse(struct jp *p, struct jv *v);
static char *jstr(struct jp *p)
{
    if (p->s >= p->e || *p->s != '"') { p->err = "expected a string"; return NULL; }
    p->s++;
    size_t cap = 16, n = 0;
    char *o = malloc(cap);
    while (o && p->s < p->e && *p->s != '"') {
        char ch = *p->s++;
        if (ch == '\\') {
            if (p->s >= p->e) break;
            ch = *p->s++;
            if (ch == 'n') ch = '\n'; else if (ch == 't') ch = '\t'; else if (ch == 'r') ch = '\r';
            else if (ch == 'b') ch = '\b'; else if (ch == 'f') ch = '\f';
            else if (ch == 'u') {   /* \uXXXX: kept as '?' (names are ASCII) */
                if (p->e - p->s < 4) break;
                p->s += 4; ch = '?';
            }
        }
        if (n + 2 > cap) { char *q = realloc(o, cap *= 2); if (!q) { free(o); o = NULL; break; } o = q; }
        o[n++] = ch;
    }
    if (!o || p->s >= p->e) { free(o); p->err = o ? "unterminated string" : "out of memory"; return NULL; }
    p->s++;
    o[n] = 0;
    return o;
}
static int jlist(struct jp *p, struct jv *v, int obj)
{
    char close = obj ? '}' : ']';
    p->s++;
    v->t = obj ? J_OBJ : J_ARR;
    size_t cap = 0;
    ws(p);
    if (p->s < p->e && *p->s == close) { p->s++; return 0; }
    for (;;) {
        if (nvg_grow((void **)&v->kid, &cap, v->n + 1, sizeof *v->kid)) { p->err = "out of memory"; return -1; }
        if (obj) {
            size_t kc = cap;   /* keys grow with the kids */
            char **k = realloc(v->key, kc * sizeof *k);
            if (!k) { p->err = "out of memory"; return -1; }
            v->key = k;
            ws(p);
            if (!(v->key[v->n] = jstr(p))) return -1;
            ws(p);
            if (p->s >= p->e || *p->s != ':') { free(v->key[v->n]); p->err = "expected ':'"; return -1; }
            p->s++;
        }
        memset(&v->kid[v->n], 0, sizeof v->kid[0]);
        if (jparse(p, &v->kid[v->n])) { if (obj) free(v->key[v->n]); jv_free(&v->kid[v->n]); return -1; }
        v->n++;
        ws(p);
        if (p->s < p->e && *p->s == ',') { p->s++; continue; }
        if (p->s < p->e && *p->s == close) { p->s++; return 0; }
        p->err = obj ? "expected ',' or '}'" : "expected ',' or ']'";
        return -1;
    }
}
static int jparse(struct jp *p, struct jv *v)
{
    ws(p);
    if (p->s >= p->e) { p->err = "unexpected end"; return -1; }
    if (++p->depth > 32) { p->err = "nested too deep"; return -1; }
    int r = 0;
    char ch = *p->s;
    if (ch == '{' || ch == '[') r = jlist(p, v, ch == '{');
    else if (ch == '"') { v->t = J_STR; r = (v->str = jstr(p)) ? 0 : -1; }
    else if (p->e - p->s >= 4 && !strncmp(p->s, "true", 4)) { v->t = J_BOOL; v->num = 1; p->s += 4; }
    else if (p->e - p->s >= 5 && !strncmp(p->s, "false", 5)) { v->t = J_BOOL; p->s += 5; }
    else if (p->e - p->s >= 4 && !strncmp(p->s, "null", 4)) { v->t = J_NULL; p->s += 4; }
    else if (ch == '-' || (ch >= '0' && ch <= '9')) {
        char buf[48]; size_t n = 0;
        while (p->s < p->e && n < sizeof buf - 1 && strchr("+-0123456789.eE", *p->s)) buf[n++] = *p->s++;
        buf[n] = 0;
        char *end;
        v->t = J_NUM; v->num = strtod(buf, &end);
        if (*end) { p->err = "bad number"; r = -1; }
    } else { p->err = "unexpected character"; r = -1; }
    p->depth--;
    return r;
}
static const struct jv *jget(const struct jv *o, const char *k)
{
    if (!o || o->t != J_OBJ) return NULL;
    for (size_t i = 0; i < o->n; i++) if (!strcmp(o->key[i], k)) return &o->kid[i];
    return NULL;
}
static uint32_t jnum(const struct jv *o, const char *k, uint32_t dflt)
{
    const struct jv *v = jget(o, k);
    if (!v || (v->t != J_NUM && v->t != J_BOOL) || v->num < 0 || v->num > UINT32_MAX) return dflt;
    return (uint32_t)v->num;
}
static int32_t jint(const struct jv *o, const char *k, int32_t dflt)
{
    const struct jv *v = jget(o, k);
    if (!v || v->t != J_NUM || v->num < INT32_MIN || v->num > INT32_MAX) return dflt;
    return (int32_t)v->num;
}
static void jcpy(const struct jv *o, const char *k, char *dst, size_t n)
{
    const struct jv *v = jget(o, k);
    snprintf(dst, n, "%s", v && v->t == J_STR ? v->str : "");
}

uint32_t nvg_reflect_data_type(const char *t)
{
    static const struct { const char *name; uint32_t base; } fam[] = {
        { "float", 3 }, { "half", 16 }, { "int", 29 }, { "uint", 33 }, { "short", 37 }, { "ushort", 41 }, { "char", 45 },
        { "uchar", 49 }, { "bool", 53 }, { "long", 81 }, { "ulong", 85 }, { "bfloat", 121 }
    };
    if (!t) return 0;
    for (unsigned i = 0; i < sizeof fam / sizeof fam[0]; i++) {
        size_t n = strlen(fam[i].name);
        if (strncmp(t, fam[i].name, n)) continue;
        const char *s = t + n;
        if (!*s) return fam[i].base;
        if (s[0] >= '2' && s[0] <= '4' && !s[1]) return fam[i].base + (uint32_t)(s[0] - '1');
        if ((fam[i].base == 3 || fam[i].base == 16) && s[0] >= '2' && s[0] <= '4' && s[1] == 'x' && s[2] >= '2' && s[2] <= '4' && !s[3])
            return (fam[i].base == 3 ? 7 : 20) + (uint32_t)(s[0] - '2') * 3 + (uint32_t)(s[2] - '2');
    }
    return 0;
}
uint32_t nvg_reflect_texture_type(const char *t)
{
    static const struct { const char *name; uint32_t type; } tt[] = {   /* longest spelling first */
        { "texture2d_ms_array", 8 }, { "texturecube_array", 6 }, { "texture1d_array", 1 }, { "texture2d_array", 3 },
        { "texture2d_ms", 4 }, { "texture_buffer", 9 }, { "texturecube", 5 }, { "texture1d", 0 }, { "texture2d", 2 },
        { "texture3d", 7 }, { "depth2d_ms_array", 8 }, { "depthcube_array", 6 }, { "depth2d_array", 3 }, { "depth2d_ms", 4 },
        { "depthcube", 5 }, { "depth2d", 2 }
    };
    if (!t) return UINT32_MAX;
    for (unsigned i = 0; i < sizeof tt / sizeof tt[0]; i++) {
        size_t n = strlen(tt[i].name);
        if (!strncmp(t, tt[i].name, n) && (t[n] == '<' || !t[n])) return tt[i].type;
    }
    return UINT32_MAX;
}
static uint32_t kind_of(const char *k)
{
    return !strcmp(k, "buffer") ? NVG_ARG_BUFFER : !strcmp(k, "threadgroup") ? NVG_ARG_THREADGROUP : !strcmp(k, "texture") ? NVG_ARG_TEXTURE
         : !strcmp(k, "sampler") ? NVG_ARG_SAMPLER : NVG_ARG_DATA;
}
static uint32_t access_of(const char *a) { return !strcmp(a, "read_write") ? NVG_BIND_READ_WRITE : !strcmp(a, "write") ? NVG_BIND_WRITE : NVG_BIND_READ; }

void nvg_reflect_free(struct nvg_reflect *r)
{
    if (!r) return;
    for (uint32_t i = 0; i < r->nargs; i++) free(r->args[i].members);
    free(r->args);
    memset(r, 0, sizeof *r);
}
int nvg_reflect_parse(const char *json, size_t len, struct nvg_reflect *out, char *why, size_t why_len)
{
    memset(out, 0, sizeof *out);
    struct jp p = { json, json + len, 0, NULL };
    struct jv root = { 0 };
    if (!json || jparse(&p, &root)) { nvg_say(why, why_len, "reflection: %s", p.err ? p.err : "no input"); jv_free(&root); return -1; }
    const struct jv *st = jget(&root, "status");
    if (root.t != J_OBJ || !st || st->t != J_STR || strcmp(st->str, "ok")) {
        nvg_say(why, why_len, "reflection: not an ok reflection object"); jv_free(&root); return -1;
    }
    jcpy(&root, "stage", out->stage, sizeof out->stage);
    const struct jv *ls = jget(&root, "local_size");
    for (unsigned i = 0; ls && ls->t == J_ARR && i < 3 && i < ls->n; i++) out->local[i] = (uint32_t)ls->kid[i].num;
    out->buffer_mask = jnum(&root, "buffer_mask", 0);
    out->shared_bytes = jnum(&root, "shared_bytes", 0);
    out->own_shared_bytes = jnum(&root, "own_shared_bytes", 0);
    out->max_total_threads = jnum(&root, "max_total_threads_per_threadgroup", 0);
    const struct jv *args = jget(&root, "arguments");
    if (args && args->t == J_ARR) {
        out->has_arguments = 1;
        out->args = calloc(args->n ? args->n : 1, sizeof *out->args);
        if (!out->args) { nvg_say(why, why_len, "out of memory"); jv_free(&root); return -1; }
        for (size_t i = 0; i < args->n; i++) {
            const struct jv *a = &args->kid[i];
            struct nvg_reflect_arg *x = &out->args[out->nargs++];
            char k[24], acc[24];
            jcpy(a, "name", x->name, sizeof x->name);
            jcpy(a, "type_name", x->type_name, sizeof x->type_name);
            jcpy(a, "kind", k, sizeof k); jcpy(a, "access", acc, sizeof acc);
            x->kind = kind_of(k); x->access = access_of(acc);
            int32_t idx = jint(a, "index", -1);
            x->index = idx < 0 ? UINT32_MAX : (uint32_t)idx;
            x->count = jnum(a, "count", 1);
            x->address_space = jnum(a, "address_space", 0);
            x->data_size = jnum(a, "data_size", 0); x->alignment = jnum(a, "alignment", 0);
            x->buffer_size = jnum(a, "buffer_size", 0); x->indirect = jnum(a, "indirect", 0);
            x->data_type = nvg_reflect_data_type(x->type_name);
            x->texture_type = nvg_reflect_texture_type(x->type_name);
            const struct jv *m = jget(a, "argbuf");
            if (m && m->t == J_ARR && m->n) {
                if (!(x->members = calloc(m->n, sizeof *x->members))) { nvg_say(why, why_len, "out of memory"); jv_free(&root); nvg_reflect_free(out); return -1; }
                for (size_t j = 0; j < m->n; j++) {
                    const struct jv *e = &m->kid[j];
                    struct nvg_reflect_member *y = &x->members[x->nmembers++];
                    jcpy(e, "name", y->name, sizeof y->name);
                    jcpy(e, "type_name", y->type_name, sizeof y->type_name);
                    jcpy(e, "kind", k, sizeof k); jcpy(e, "access", acc, sizeof acc);
                    y->kind = kind_of(k); y->access = access_of(acc);
                    y->id = jint(e, "id", -1);
                    y->offset = jnum(e, "offset", 0); y->count = jnum(e, "count", 1); y->size = jnum(e, "size", 0);
                    y->array = jnum(e, "array", 0);
                    y->data_type = nvg_reflect_data_type(y->type_name);
                    y->texture_type = nvg_reflect_texture_type(y->type_name);
                }
            }
        }
    }
    jv_free(&root);
    nvg_say(why, why_len, "ok");
    return 0;
}

struct nvg_arg_layout *nvg_reflect_arg_layout(const struct nvg_reflect *r, uint32_t buffer_index, char *why, size_t why_len)
{
    if (!r->has_arguments) { nvg_say(why, why_len, "the reflection has no named arguments (air2nvvm before 8677801)"); return NULL; }
    const struct nvg_reflect_arg *x = NULL;
    for (uint32_t i = 0; i < r->nargs && !x; i++)
        if (r->args[i].kind == NVG_ARG_BUFFER && r->args[i].index == buffer_index) x = &r->args[i];
    if (!x) { nvg_say(why, why_len, "the function has no [[buffer(%u)]]", buffer_index); return NULL; }
    if (!x->indirect || !x->nmembers) { nvg_say(why, why_len, "[[buffer(%u)]] (%s) is not an argument buffer", buffer_index, x->name); return NULL; }
    struct nvg_arg_layout *l = calloc(1, sizeof *l + x->nmembers * sizeof l->m[0]);
    if (!l) { nvg_say(why, why_len, "out of memory"); return NULL; }
    uint32_t end = 0, maxa = 1;
    for (uint32_t i = 0; i < x->nmembers; i++) {
        const struct nvg_reflect_member *y = &x->members[i];
        struct nvg_arg_member *m = &l->m[l->count];
        if (y->id < 0) {   /* plain data: written with constantDataAtIndex only when it has an id; it keeps its place */
            uint32_t e = y->offset + y->size * (y->count ? y->count : 1);
            if (e > end) end = e;
            continue;
        }
        uint32_t count = y->count ? y->count : 1, size = y->size;
        if (y->kind == NVG_ARG_BUFFER || y->kind == NVG_ARG_TEXTURE || y->kind == NVG_ARG_SAMPLER) {
            /* handles are 8 bytes; a metal::array of handles has count 1 and the whole array's size */
            if (!y->array && size > 8 && size % 8 == 0) { count = size / 8; size = 8; }
            if (size != 8) {
                free(l); nvg_say(why, why_len, "member %s of [[buffer(%u)]]: a handle of %u bytes", y->name, buffer_index, size); return NULL;
            }
            m->data_type = y->kind == NVG_ARG_BUFFER ? NVG_DT_POINTER : y->kind == NVG_ARG_TEXTURE ? NVG_DT_TEXTURE : NVG_DT_SAMPLER;
            if (maxa < 8) maxa = 8;
        } else m->data_type = y->data_type;
        m->index = (uint32_t)y->id; m->count = count; m->offset = y->offset; m->size = size; m->stride = size;
        uint32_t e = y->offset + size * count;
        if (e > end) end = e;
        l->count++;
    }
    if (x->alignment > maxa) maxa = x->alignment;
    l->alignment = maxa;
    l->length = x->data_size >= end ? x->data_size : (end + maxa - 1) & ~(maxa - 1);   /* sizeof the struct */
    nvg_say(why, why_len, "ok");
    return l;
}
