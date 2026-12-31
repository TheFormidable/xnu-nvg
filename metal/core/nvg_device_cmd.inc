/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_device.c, part: command buffers, argument sets of the packages' hooks, compute and blit encoders. Included by nvg_device.c only, in this place: it shares that file's static helpers. */
/* ---- command buffers ----------------------------------------------------------------------------------------------- */
static void cmd_free(struct nvg_cmd *c)
{
    struct nvg_device *d = c->d;
    for (int i = NVG_EXT_SLOTS; i-- > 0;) if (c->ext[i] && c->ext_free[i]) c->ext_free[i](c, c->ext[i]);
    /* the argument sets' pools: the GPU is done with them (completed) or never saw them (never committed) */
    for (size_t i = 0; i < c->ndpools; i++) {
        d->vk.ResetDescriptorPool(d->dev, c->dpools[i], 0);
        pthread_mutex_lock(&d->mu);
        if (nvg_grow((void **)&d->free_dpools, &d->capfree_dpools, d->nfree_dpools + 1, sizeof *d->free_dpools))
            d->vk.DestroyDescriptorPool(d->dev, c->dpools[i], NULL);
        else d->free_dpools[d->nfree_dpools++] = c->dpools[i];
        pthread_mutex_unlock(&d->mu);
    }
    free(c->dpools); free(c->commits); free(c->asw);
    pthread_mutex_lock(&d->mu);
    if (c->uses && d->nfree_uses < NVG_FREE_USES) {
        memcpy(c->uses, &d->free_uses, sizeof d->free_uses);
        d->free_uses = c->uses; d->nfree_uses++; c->uses = NULL;
    }
    while (c->chunks) {
        struct chunk *k = c->chunks; c->chunks = k->next;
        if (k->dead) { free(k); continue; }   /* its buffer and memory went with a lost device */
        k->used = 0; k->next = d->free_chunks; d->free_chunks = k;
    }
    if (c->cprev) c->cprev->cnext = c->cnext; else d->cmds = c->cnext;
    if (c->cnext) c->cnext->cprev = c->cprev;
    pthread_mutex_unlock(&d->mu);
    free(c->uses);
    free(c);
}
static void cmd_unref(struct nvg_cmd *c)
{
    if (atomic_fetch_sub(&c->refs, 1) == 1) cmd_free(c);
}
static void on_done(void *ctx, struct nvg_cb *cb)
{
    (void)cb;
    cmd_unref(ctx);
}
struct nvg_cmd *nvg_cmd_create(struct nvg_device *d, struct nvg_cq *cq)
{
    NVG_GATE(d);
    struct nvg_cmd *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->d = d;
    atomic_init(&c->refs, 2);
    if (!(c->cb = nvg_cb_create(cq)) || nvg_cb_on_completed(c->cb, on_done, c)) {
        if (c->cb) nvg_cb_release(c->cb);
        free(c);
        return NULL;
    }
    pthread_mutex_lock(&d->mu);
    c->cnext = d->cmds; if (d->cmds) d->cmds->cprev = c; d->cmds = c;
    pthread_mutex_unlock(&d->mu);
    nvg_device_collect(d);
    return c;
}
struct nvg_cb *nvg_cmd_cb(struct nvg_cmd *c) { return c->cb; }
int nvg_cmd_error(const struct nvg_cmd *c) { return c->error; }
void nvg_cmd_abandon(struct nvg_cmd *c, const char *why) { nvg_cmd_fail(c, -1, "%s", why); }
const char *nvg_cmd_error_text(const struct nvg_cmd *c) { return c->error ? c->text : NULL; }
void nvg_cmd_release(struct nvg_cmd *c)
{
    enum nvg_cb_status s = nvg_cb_status(c->cb);
    nvg_cb_release(c->cb);
    if (s == NVG_CB_NOT_ENQUEUED) cmd_unref(c);   /* never committed: the completion handler will not run */
    cmd_unref(c);
}

/* size bytes of upload memory aligned to align, from the command buffer's chunks */
static int upload(struct nvg_cmd *c, uint32_t size, uint32_t align, struct chunk **ko, uint32_t *off)
{
    struct nvg_device *d = c->d;
    struct chunk *k = c->chunks;
    uint32_t o = k ? (k->used + align - 1) & ~(align - 1) : 0;
    if (!k || o + size > CHUNK_BYTES) {
        pthread_mutex_lock(&d->mu);
        if ((k = d->free_chunks)) d->free_chunks = k->next;
        pthread_mutex_unlock(&d->mu);
        if (!k) {
            if (!(k = calloc(1, sizeof *k))) return VK_ERROR_OUT_OF_HOST_MEMORY;
            void *map = NULL;
            VkResult r = make_buffer(d, CHUNK_BYTES, d->type_upload, BUFFER_USAGE | d->extra_usage,   /* setVertexBytes, staging copies, indirect */ &k->buffer, &k->al, &map, &k->address);
            if (r) { free(k); return r; }
            k->map = map;
            pthread_mutex_lock(&d->mu);
            if (!d->pool_left) {
                /* room for whole argument sets: the chunk writes only its table, a package may write the rest */
                VkDescriptorPoolSize ps[4]; VkMutableDescriptorTypeListEXT ml[4]; VkMutableDescriptorTypeCreateInfoEXT mci; const void *pn;
                pool_sizes(d, ps, ml, &mci, &pn);
                VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, pn, 0, SETS_PER_POOL, 4, ps };
                VkDescriptorPool p;
                if ((r = d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &p)) == VK_SUCCESS) {
                    if (!nvg_grow((void **)&d->pools, &d->cappools, d->npools + 1, sizeof *d->pools)) {
                        d->pools[d->npools++] = p; d->pool_left = SETS_PER_POOL;
                    } else { d->vk.DestroyDescriptorPool(d->dev, p, NULL); r = VK_ERROR_OUT_OF_HOST_MEMORY; }
                }
            }
            if (!r) {
                VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, d->pools[d->npools - 1], 1, &d->set0 };
                if (!(r = d->vk.AllocateDescriptorSets(d->dev, &ai, &k->set))) d->pool_left--;
            }
            pthread_mutex_unlock(&d->mu);
            if (r) { k->next = NULL; pthread_mutex_lock(&d->mu); chunk_destroy(d, k); pthread_mutex_unlock(&d->mu); return r; }
            VkDescriptorBufferInfo bi = { k->buffer, 0, TABLE_BYTES };
            VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, k->set, NVG_BIND_ADDRESS_TABLE, 0, 1,
                                       VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &bi, NULL };
            d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
        }
        /* a chunk taken by this command buffer is not bound in it yet: its set can still be written */
        if (!k->nulls) {
            VkWriteDescriptorSet nw[3]; VkDescriptorImageInfo nt[NVG_BIND_TEXTURE_COUNT], ns[NVG_BIND_SAMPLER_COUNT];
            uint32_t nn = args_null_writes(d, k->set, nw, nt, ns);
            if (nn) { d->vk.UpdateDescriptorSets(d->dev, nn, nw, 0, NULL); k->nulls = 1; }
        }
        k->used = 0;
        k->next = c->chunks;
        c->chunks = k;
        o = 0;
    }
    k->used = o + size;
    *ko = k; *off = o;
    return 0;
}

int nvg_cmd_upload(struct nvg_cmd *c, uint32_t size, uint32_t align, void **cpu, VkBuffer *buffer, uint64_t *offset,
                   VkDeviceAddress *address)
{
    if (!align || (align & (align - 1)) || align > 256 || size > CHUNK_BYTES) return VK_ERROR_FEATURE_NOT_PRESENT;
    struct chunk *k; uint32_t off;
    int r = upload(c, size, align, &k, &off);
    if (r) return r;
    if (cpu) *cpu = k->map + off;
    if (buffer) *buffer = k->buffer;
    if (offset) *offset = off;
    if (address) *address = k->address + off;
    return 0;
}

/* ---- argument sets of the packages' hooks (nvg_device_internal.h) ---------------------------------------------------- */
void nvg_dev_set_args_hook(struct nvg_device *d, int slot, const struct nvg_args_hook *h)
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu);
    if (h) d->args_hook[slot] = *h; else memset(&d->args_hook[slot], 0, sizeof d->args_hook[slot]);
    pthread_mutex_unlock(&d->mu);
}
int nvg_cmd_args_bound(struct nvg_cmd *c, int stage)
{
    for (int i = 0; i < NVG_EXT_SLOTS; i++)
        if (c->d->args_hook[i].bound && c->d->args_hook[i].bound(c, stage)) return 1;
    return 0;
}
int nvg_cmd_args_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t n, size_t cap)
{
    for (int i = 0; i < NVG_EXT_SLOTS; i++) {
        const struct nvg_args_hook *h = &c->d->args_hook[i];
        if (!h->uses) continue;   /* asked whether or not bound(): useResource/useHeap live outside the argument set */
        int k = h->uses(c, stage, u + n, cap - n);
        if (k < 0) return -1;
        n += (size_t)k;
    }
    return (int)n;
}
int nvg_cmd_args_uses_since(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap, uint64_t *stamps, int all)
{
    size_t n = 0;
    for (int i = 0; i < NVG_EXT_SLOTS; i++) {
        const struct nvg_args_hook *h = &c->d->args_hook[i];
        if (!h->uses) continue;
        const uint64_t now = h->stamp ? h->stamp(c, stage) : 0, was = stamps[i];
        int k;
        if (!h->stamp || all) k = h->uses(c, stage, u + n, cap - n);
        else if (now == was) continue;
        else if (h->uses_from && now >> 32 == was >> 32 && (uint32_t)now > (uint32_t)was)
            k = h->uses_from(c, stage, u + n, cap - n, (uint32_t)was);
        else k = h->uses(c, stage, u + n, cap - n);
        if (k < 0) return -1;
        n += (size_t)k;
        stamps[i] = now;
    }
    return (int)n;
}
struct nvg_hz_use *nvg_cmd_uses(struct nvg_cmd *c)
{
    if (c->uses) return c->uses;
    struct nvg_device *d = c->d;
    pthread_mutex_lock(&d->mu);
    if ((c->uses = d->free_uses)) { memcpy(&d->free_uses, c->uses, sizeof d->free_uses); d->nfree_uses--; }
    pthread_mutex_unlock(&d->mu);
    if (!c->uses && !(c->uses = malloc(NVG_CMD_USES * sizeof *c->uses)))
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "hazard uses");
    return c->uses;
}
int nvg_cmd_args_prepare(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp)
{
    for (int i = 0; i < NVG_EXT_SLOTS; i++) {
        const struct nvg_args_hook *h = &c->d->args_hook[i];
        if (h->prepare && h->prepare(c, stage, cb, layout, bp)) return -1;
    }
    return 0;
}
void nvg_cmd_args_encoder_end(struct nvg_cmd *c)
{
    for (int i = 0; i < NVG_EXT_SLOTS; i++)
        if (c->d->args_hook[i].encoder_end) c->d->args_hook[i].encoder_end(c);
}
int nvg_cmd_on_commit(struct nvg_cmd *c, int (*fn)(struct nvg_cmd *, void *), void *arg)
{
    if (nvg_grow((void **)&c->commits, &c->capcommits, c->ncommits + 1, sizeof *c->commits)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "commit hook"); return -1;
    }
    c->commits[c->ncommits++] = (struct commit_hook){ fn, arg };
    return 0;
}
void nvg_dev_commit_hook(struct nvg_device *d, int slot, int (*fn)(struct nvg_cmd *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu);
    d->commit_hook[slot] = fn;
    pthread_mutex_unlock(&d->mu);
}
int nvg_cmd_commit_hooks(struct nvg_cmd *c)
{
    if (c->committed_hooks) return c->error ? -1 : 0;
    c->committed_hooks = 1;
    for (int i = 0; i < NVG_EXT_SLOTS; i++)
        if (c->d->commit_hook[i] && c->d->commit_hook[i](c)) {
            if (!c->error) nvg_cmd_fail(c, -1, "a commit hook failed");
            return -1;
        }
    size_t n = c->ncommits;
    c->ncommits = 0;   /* each runs once, even if -commit is called again after an error */
    for (size_t i = 0; i < n; i++)
        if (c->commits[i].fn(c, c->commits[i].arg)) {
            if (!c->error) nvg_cmd_fail(c, -1, "a commit hook failed");
            return -1;
        }
    return c->error ? -1 : 0;
}
static VkDescriptorPool make_pool(struct nvg_device *d)
{
    VkDescriptorPoolSize ps[4]; VkMutableDescriptorTypeListEXT ml[4]; VkMutableDescriptorTypeCreateInfoEXT mci; const void *pn;
    pool_sizes(d, ps, ml, &mci, &pn);
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, pn, 0, SETS_PER_POOL, 4, ps };
    VkDescriptorPool p = VK_NULL_HANDLE;
    if (d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &p)) return VK_NULL_HANDLE;
    return p;
}
/* a new argument set of the command buffer's pools (one more pool when the last is used up) */
/* the null descriptors (the heap's index-0 placeholders) for every texture, sampler and storage binding of a new set,
 * as 3 writes into w (tex and smp their infos), to go before anything else written to the set in the same update:
 * what a package binds then replaces them, and what nothing binds stays a valid null descriptor (Metal's nil).
 * 0 writes when the device has no placeholders yet (no heap). */
static uint32_t args_null_writes(struct nvg_device *d, VkDescriptorSet set, VkWriteDescriptorSet w[3],
                                 VkDescriptorImageInfo tex[NVG_BIND_TEXTURE_COUNT], VkDescriptorImageInfo smp[NVG_BIND_SAMPLER_COUNT])
{
    pthread_mutex_lock(&d->mu);
    VkImageView v = d->null_view; VkSampler s = d->null_sampler;
    pthread_mutex_unlock(&d->mu);
    if (!v || !s) return 0;
    for (unsigned i = 0; i < NVG_BIND_TEXTURE_COUNT; i++) tex[i] = (VkDescriptorImageInfo){ VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL };
    for (unsigned i = 0; i < NVG_BIND_SAMPLER_COUNT; i++) smp[i] = (VkDescriptorImageInfo){ s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    /* one write per band: the bindings of a band are consecutive, of one type, one descriptor each, same stages */
    w[0] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_TEXTURE_FIRST, 0, NVG_BIND_TEXTURE_COUNT, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, tex, NULL, NULL };
    w[1] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_SAMPLER_FIRST, 0, NVG_BIND_SAMPLER_COUNT, VK_DESCRIPTOR_TYPE_SAMPLER, smp, NULL, NULL };
    w[2] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_STORAGE_FIRST, 0, NVG_BIND_STORAGE_COUNT, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, tex, NULL, NULL };
    return 3;
}
static VkDescriptorSet args_set_alloc(struct nvg_cmd *c, int stage)
{
    struct nvg_device *d = c->d;
    if (!c->dpool_left) {
        VkDescriptorPool p = VK_NULL_HANDLE;
        pthread_mutex_lock(&d->mu);
        if (d->nfree_dpools) p = d->free_dpools[--d->nfree_dpools];
        pthread_mutex_unlock(&d->mu);
        if (!p && !(p = make_pool(d))) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_DEVICE_MEMORY, "descriptor pool"); return VK_NULL_HANDLE; }
        if (nvg_grow((void **)&c->dpools, &c->capdpools, c->ndpools + 1, sizeof *c->dpools)) {
            d->vk.DestroyDescriptorPool(d->dev, p, NULL);
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "descriptor pool list"); return VK_NULL_HANDLE;
        }
        c->dpools[c->ndpools++] = p;
        c->dpool_left = SETS_PER_POOL;
    }
    VkDescriptorSet set;
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, c->dpools[c->ndpools - 1], 1, &d->set_layout[stage] };
    VkResult r = d->vk.AllocateDescriptorSets(d->dev, &ai, &set);
    if (r) { nvg_cmd_fail(c, r, "argument set: %d", r); return VK_NULL_HANDLE; }
    c->dpool_left--;
    return set;
}
static uint64_t mix(uint64_t h, uint64_t v) { h ^= v; h *= 0x9e3779b97f4a7c15ull; return h ^ h >> 29; }
/* The packages' writes as plain content (one image or sampler descriptor each, the only kind the hooks give today):
 * n of them in *sw; -1 when one is of another shape (then the set is made as before and not remembered). */
static int args_set_content(const VkWriteDescriptorSet *w, size_t n, struct args_set_write *sw)
{
    for (size_t i = 0; i < n; i++) {
        if (w[i].descriptorCount != 1 || w[i].dstArrayElement != 0 || !w[i].pImageInfo || w[i].pNext) return -1;
        if (w[i].descriptorType != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && w[i].descriptorType != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE &&
            w[i].descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER) return -1;
        sw[i] = (struct args_set_write){ w[i].dstBinding, (uint32_t)w[i].descriptorType, (uint32_t)w[i].pImageInfo->imageLayout, 0,
                                         (uint64_t)w[i].pImageInfo->sampler, (uint64_t)w[i].pImageInfo->imageView };
    }
    return 0;
}
/* M11: an object function's texture, storage texture and sampler slot n at the far end of its band (air2nvvm --slot-mirror) */
uint32_t nvg_args_object_mirror(uint32_t b)
{
    if (b >= NVG_BIND_TEXTURE_FIRST && b < NVG_BIND_TEXTURE_FIRST + NVG_BIND_TEXTURE_COUNT) return 2 * NVG_BIND_TEXTURE_FIRST + NVG_BIND_TEXTURE_COUNT - 1 - b;
    if (b >= NVG_BIND_STORAGE_FIRST && b < NVG_BIND_STORAGE_FIRST + NVG_BIND_STORAGE_COUNT) return 2 * NVG_BIND_STORAGE_FIRST + NVG_BIND_STORAGE_COUNT - 1 - b;
    if (b >= NVG_BIND_SAMPLER_FIRST && b < NVG_BIND_SAMPLER_FIRST + 16) return 2 * NVG_BIND_SAMPLER_FIRST + 15 - b;   /* constexpr samplers (16+) stay */
    return b;
}
VkDescriptorSet nvg_cmd_args_set(struct nvg_cmd *c, int stage, VkBuffer table) { return nvg_cmd_args_set_merged(c, stage, table, -1); }
/* also >= 0: the writes the packages keep for layout `also` join the set at the bindings `stage` leaves free (M11: the
 * NVIDIA driver hands a task stage the mesh stage's set 0 descriptors, ronda 63 mesh-object-tex-diag, so an object
 * function's textures and samplers are written into the mesh's set at their own indices) */
VkDescriptorSet nvg_cmd_args_set_merged(struct nvg_cmd *c, int stage, VkBuffer table, int also)
{
    struct nvg_device *d = c->d;
    if (stage < 0 || stage >= NVG_LAYOUT_STAGES || !d->set_layout[stage]) { nvg_cmd_fail(c, -1, "argument set of stage %d", stage); return VK_NULL_HANDLE; }
    VkWriteDescriptorSet w[NVG_ARGS_BINDINGS + 3];
    struct args_set_write sw[NVG_ARGS_BINDINGS];
    VkDescriptorImageInfo ii[NVG_ARGS_BINDINGS];
    VkDescriptorBufferInfo bi = { table, 0, TABLE_BYTES };
    /* 1. what the packages bind for the stage, as content (the hooks fill dstSet with what they are given: nothing yet) */
    size_t n = 0;
    int plain = 1;
    for (int i = 0; i < NVG_EXT_SLOTS && plain; i++) {
        const struct nvg_args_hook *h = &d->args_hook[i];
        if (!h->bound || !h->writes || !h->bound(c, stage)) continue;
        int k = h->writes(c, stage, VK_NULL_HANDLE, w, NVG_ARGS_BINDINGS - 1 - n);
        if (k < 0) return VK_NULL_HANDLE;
        if (args_set_content(w, (size_t)k, sw + n)) plain = 0;
        else n += (size_t)k;
    }
    for (int i = 0; also >= 0 && also < NVG_LAYOUT_STAGES && i < NVG_EXT_SLOTS && plain; i++) {
        const struct nvg_args_hook *h = &d->args_hook[i];
        if (!h->bound || !h->writes || !h->bound(c, also)) continue;
        struct args_set_write aw[NVG_ARGS_BINDINGS];
        int k = h->writes(c, also, VK_NULL_HANDLE, w, NVG_ARGS_BINDINGS - 1);
        if (k < 0) return VK_NULL_HANDLE;
        if (args_set_content(w, (size_t)k, aw)) continue;   /* not described: the object's writes stay out */
        if (also == NVG_LAYOUT_OBJECT)   /* where the object function reads them (--slot-mirror): clear of the mesh's slots */
            for (int j = 0; j < k; j++) aw[j].binding = nvg_args_object_mirror(aw[j].binding);
        for (int j = 0; j < k && n < NVG_ARGS_BINDINGS - 1; j++) {
            int taken = 0;
            for (size_t q = 0; q < n && !taken; q++) taken = sw[q].binding == aw[j].binding;
            if (!taken) sw[n++] = aw[j];
        }
    }
    uint64_t hash = 0;
    if (plain) {
        /* 2. a set of this command buffer with the same content: bind it again */
        hash = mix(mix(14695981039346656037ull, (uint64_t)stage), (uint64_t)table);
        for (size_t i = 0; i < n; i++)
            hash = mix(mix(hash, (uint64_t)sw[i].binding << 32 | sw[i].type), sw[i].view ^ sw[i].sampler << 1 ^ sw[i].layout);
        for (unsigned i = 0; i < c->naset; i++) {
            const struct args_set_entry *e = &c->aset[i];
            if (e->hash == hash && e->stage == (uint32_t)stage && e->table == table && e->n == n &&
                (!n || !memcmp(c->asw + e->first, sw, n * sizeof *sw)))
                return e->set;
        }
    }
    VkDescriptorSet set = args_set_alloc(c, stage);
    if (!set) return VK_NULL_HANDLE;
    /* the null descriptors first, in the same update as the table (bench_frame's budget of updates per frame) */
    VkWriteDescriptorSet nw[4]; VkDescriptorImageInfo nt[NVG_BIND_TEXTURE_COUNT], ns[NVG_BIND_SAMPLER_COUNT];
    uint32_t nn = args_null_writes(d, set, nw, nt, ns);
    nw[nn] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, NVG_BIND_ADDRESS_TABLE, 0, 1,
                                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &bi, NULL };
    if (!plain) {
        d->vk.UpdateDescriptorSets(d->dev, nn + 1, nw, 0, NULL);   /* before the hooks' writes, which replace them */
        /* a write the content above does not describe: the hooks write into the set itself, as they always did */
        for (int i = 0; i < NVG_EXT_SLOTS; i++) {
            const struct nvg_args_hook *h = &d->args_hook[i];
            if (!h->bound || !h->writes || !h->bound(c, stage)) continue;
            int k = h->writes(c, stage, set, w + 1, NVG_ARGS_BINDINGS - 1);
            if (k < 0) return VK_NULL_HANDLE;
            /* each hook applies its own writes before the next one reuses its info storage */
            d->vk.UpdateDescriptorSets(d->dev, (uint32_t)k, w + 1, 0, NULL);
        }
        return set;
    }
    /* 3. one update with the null descriptors, the table and every write, in that order */
    for (uint32_t i = 0; i <= nn; i++) w[i] = nw[i];
    for (size_t i = 0; i < n; i++) {
        ii[i] = (VkDescriptorImageInfo){ (VkSampler)sw[i].sampler, (VkImageView)sw[i].view, (VkImageLayout)sw[i].layout };
        w[nn + 1 + i] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, sw[i].binding, 0, 1,
                                                (VkDescriptorType)sw[i].type, &ii[i], NULL, NULL };
    }
    d->vk.UpdateDescriptorSets(d->dev, (uint32_t)(nn + 1 + n), w, 0, NULL);
    /* 4. remembered (the oldest entry gives way; the content memory starts over when full, forgetting every entry) */
    if (c->nasw + n > NVG_ARGS_SET_WRITES) { c->nasw = 0; c->naset = 0; c->aset_next = 0; }
    if (n && nvg_grow((void **)&c->asw, &c->capasw, c->nasw + n, sizeof *c->asw)) return set;   /* not remembered */
    unsigned slot = c->aset_next;
    c->aset_next = (c->aset_next + 1) % NVG_ARGS_SET_CACHE;
    if (c->naset < NVG_ARGS_SET_CACHE) c->naset++;
    if (n) memcpy(c->asw + c->nasw, sw, n * sizeof *sw);
    c->aset[slot] = (struct args_set_entry){ set, table, hash, (uint32_t)stage, (uint32_t)n, c->nasw };
    c->nasw += n;
    return set;
}

/* ---- compute encoder ----------------------------------------------------------------------------------------------- */
int nvg_compute_begin(struct nvg_cmd *c)
{
    if (c->in_compute) return -1;
    c->in_compute = 1;
    c->kernel = NULL; c->bound = VK_NULL_HANDLE;
    memset(c->addr, 0, sizeof c->addr); memset(c->buf, 0, sizeof c->buf); memset(c->off, 0, sizeof c->off);
    memset(c->tg_len, 0, sizeof c->tg_len);
    return 0;
}
void nvg_compute_end(struct nvg_cmd *c)
{
    if (!c->in_compute) return;
    c->in_compute = 0; c->kernel = NULL;
    nvg_cmd_args_encoder_end(c);
}
void nvg_compute_set_kernel(struct nvg_cmd *c, struct nvg_kernel *k) { c->kernel = k; }
void nvg_compute_set_buffer(struct nvg_cmd *c, uint32_t i, const struct nvg_buffer *b, uint64_t offset)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "buffer index %u is past the table (%u entries)", i, NVG_ADDRESS_TABLE_ENTRIES); return; }
    if (b && (offset > b->length || offset > UINT64_MAX - b->address)) {
        nvg_cmd_fail(c, -1, "buffer offset exceeds allocation"); return;
    }
    c->buf[i] = b; c->off[i] = offset;
    c->addr[i] = b ? b->address + offset : 0;
}
void nvg_compute_set_offset(struct nvg_cmd *c, uint32_t i, uint64_t offset)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || !c->buf[i]) { nvg_cmd_fail(c, -1, "setBufferOffset on index %u with no buffer", i); return; }
    if (offset > c->buf[i]->length || offset > UINT64_MAX - c->buf[i]->address) {
        nvg_cmd_fail(c, -1, "buffer offset exceeds allocation"); return;
    }
    c->off[i] = offset; c->addr[i] = c->buf[i]->address + offset;
}
int nvg_compute_set_bytes(struct nvg_cmd *c, uint32_t i, const void *data, size_t len)
{
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || len > MAX_BYTES_ARG) { nvg_cmd_fail(c, -1, "setBytes of %zu bytes at index %u", len, i); return -1; }
    /* 0 bytes is legal in Metal (WindowServer sends it while rotated, K1 14-dic): a zeroed 16-byte slot, never a failed CB */
    struct chunk *k; uint32_t off;
    int r = upload(c, len ? (uint32_t)len : 16u, 16, &k, &off);
    if (r) { nvg_cmd_fail(c, r, "upload memory for setBytes: %d", r); return -1; }
    if (len) memcpy(k->map + off, data, len); else memset(k->map + off, 0, 16);
    c->buf[i] = NULL; c->off[i] = 0;
    c->addr[i] = k->address + off;
    return 0;
}
void nvg_compute_set_threadgroup_bytes(struct nvg_cmd *c, uint32_t i, uint32_t len)
{
    if (i >= NVG_TG_SLOTS) { nvg_cmd_fail(c, -1, "threadgroup memory index %u", i); return; }
    c->tg_len[i] = (len + 15) & ~15u;   /* Metal: a multiple of 16 */
}

int nvg_cmd_point(struct nvg_cmd *c, const struct nvg_hz_use *u, size_t n)
{
    struct nvg_hz *h = nvg_cb_hazards(c->cb);
    if (!h) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "hazard tracker"); return -1; }
    struct nvg_hz_image_barrier one[16], *ib = one;
    struct nvg_hz_barriers b = { .image = one, .image_cap = 16 };
    int r = nvg_hz_point(h, u, n, &b);
    if (r == 1) {   /* more image transitions than fit: nothing was committed, grow and ask again */
        if (!(ib = malloc(b.image_needed * sizeof *ib))) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "image barriers"); return -1; }
        b = (struct nvg_hz_barriers){ .image = ib, .image_cap = b.image_needed };
        r = nvg_hz_point(h, u, n, &b);
    }
    if (r) {
        if (ib != one) free(ib);
        char which[200] = "";   /* the longest form: GCC refuses a snprintf that may truncate */
        if (r < 0) {   /* K1 24H241 (16:47): name the use that failed, not only that one did */
            struct nvg_hz *qh = nvg_pq_hazards_lock(c->d->pq);
            for (size_t i = 0; i < n && !which[0]; i++) {
                uint32_t m = 0, l = 0;
                if (nvg_hz_shape(qh, u[i].rid, &m, &l)) snprintf(which, sizeof which, "; use %zu of %zu: resource %u is not tracked (destroyed?)", i, n, (unsigned)u[i].rid);
                else if (m && (!u[i].mip_count || !u[i].layer_count || u[i].base_mip + u[i].mip_count > m || u[i].base_layer + u[i].layer_count > l || !u[i].layout))
                    snprintf(which, sizeof which, "; use %zu of %zu: resource %u mips %u+%u layers %u+%u of %ux%u, layout %u", i, n,
                             (unsigned)u[i].rid, u[i].base_mip, u[i].mip_count, u[i].base_layer, u[i].layer_count, m, l, u[i].layout);
            }
            nvg_pq_hazards_unlock(c->d->pq);
        }
        nvg_cmd_fail(c, -1, "hazards: %s (%d)%s", r < 0 ? "a resource the device does not know, a range outside it or two layouts"
                                                       : "image barriers", r, which);
        return -1;
    }
    int e = nvg_cb_barrier(c->cb, &b);
    if (ib != one) free(ib);
    if (e) { nvg_cmd_fail(c, -1, "barrier"); return -1; }
    return 0;
}

static int dispatch(struct nvg_cmd *c, const uint32_t threads[3], const uint32_t tg[3], const uint32_t groups_total[3])
{
    struct nvg_device *d = c->d;
    if (!c->in_compute || !c->kernel) { nvg_cmd_fail(c, -1, "dispatch with no compute pipeline"); return -1; }
    if (c->error) return -1;
    struct nvg_region reg[8];
    unsigned nr = nvg_dispatch_regions(threads, tg, reg);
    if (!nr) return 0;                         /* an empty grid runs nothing */
    VkPipeline pipe[8];
    for (unsigned i = 0; i < nr; i++) {
        VkResult r = nvg_kernel_variant(c->kernel, reg[i].local, c->tg_len, &pipe[i]);
        if (r) {
            nvg_cmd_fail(c, r, "kernel for threadgroup %ux%ux%u: %d", reg[i].local[0], reg[i].local[1], reg[i].local[2], r);
            return -1;
        }
    }
    /* hazards: every bound buffer is read and written by this dispatch, and whatever the packages bound */
    struct nvg_hz_use *u = nvg_cmd_uses(c);
    if (!u) return -1;
    size_t nu = 0;
    int extra = nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE);
    for (unsigned i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++)
        if (c->buf[i]) {
            u[nu++] = (struct nvg_hz_use){ c->buf[i]->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER,
                                           NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE | (c->buf[i]->accel ? NVG_ACCESS_AS_READ : 0), 0 };
        }
    {
        int n2 = nvg_cmd_args_uses(c, NVG_LAYOUT_COMPUTE, u, nu, NVG_CMD_USES);
        if (n2 < 0) return -1;
        nu = (size_t)n2;
    }
    if (nvg_cmd_point(c, u, nu)) return -1;
    uint64_t lva = 0;   /* entry 31: the levels table of the storage textures bound (nvg_texture_levels_table), or 0 */
    if (nvg_texture_levels_gen && nvg_texture_levels_gen(c, NVG_LAYOUT_COMPUTE) && nvg_texture_levels_table(c, NVG_LAYOUT_COMPUTE, &lva)) return -1;
    struct chunk *k; uint32_t off;
    int r = upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &k, &off);
    if (r) { nvg_cmd_fail(c, r, "upload memory for the address table: %d", r); return -1; }
    memcpy(k->map + off, c->addr, sizeof c->addr);
    memcpy(k->map + off + sizeof c->addr, &lva, 8);
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    VkDescriptorSet set = k->set;
    if (extra && !(set = nvg_cmd_args_set(c, NVG_LAYOUT_COMPUTE, k->buffer))) return -1;
    d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout, NVG_SET_ARGS, 1, &set, 1, &off);
    if (nvg_cmd_args_prepare(c, NVG_LAYOUT_COMPUTE, cb, d->layout, VK_PIPELINE_BIND_POINT_COMPUTE)) return -1;
    for (unsigned n = 0; n < nr; n++) {
        unsigned i = n;
        if (pipe[i] != c->bound) { d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe[i]); c->bound = pipe[i]; }
        /* a region with more groups than maxComputeWorkGroupCount in a dimension (Metal allows 2 x 70000 groups, the
         * hardware 65535 in y and z) runs in slices, each with its own group and thread base: K1 24H241 MetalTest
         * dispatch_nonuniform_shapes' bigGrid wrote only the first 4464 rows of a 2 x 70000 dispatch */
        uint32_t mx[3];
        for (int k = 0; k < 3; k++) mx[k] = d->caps.max_group_count[k] ? d->caps.max_group_count[k] : 65535u;
        for (uint32_t z0 = 0; z0 < reg[i].groups[2]; z0 += mx[2])
            for (uint32_t y0 = 0; y0 < reg[i].groups[1]; y0 += mx[1])
                for (uint32_t x0 = 0; x0 < reg[i].groups[0]; x0 += mx[0]) {
                    struct nvg_region s = reg[i];
                    const uint32_t o[3] = { x0, y0, z0 };
                    for (int k = 0; k < 3; k++) {
                        uint32_t left = reg[i].groups[k] - o[k];
                        s.groups[k] = left < mx[k] ? left : mx[k];
                        s.group_base[k] += o[k];
                        s.thread_base[k] += o[k] * reg[i].local[k];
                    }
                    uint32_t w[12];
                    nvg_dispatch_push(&s, threads, groups_total, w);
                    d->vk.CmdPushConstants(cb, d->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof w, w);
                    d->vk.CmdDispatch(cb, s.groups[0], s.groups[1], s.groups[2]);
                }
    }
    return 0;
}
int nvg_compute_dispatch_groups(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t tg[3])
{
    uint32_t threads[3];
    for (int i = 0; i < 3; i++) {
        if ((uint64_t)groups[i] * tg[i] > UINT32_MAX) { nvg_cmd_fail(c, -1, "grid larger than 2^32 threads"); return -1; }
        threads[i] = groups[i] * tg[i];
    }
    return dispatch(c, threads, tg, groups);
}
int nvg_compute_dispatch_threads(struct nvg_cmd *c, const uint32_t threads[3], const uint32_t tg[3])
{
    uint32_t groups[3];
    for (int i = 0; i < 3; i++) groups[i] = tg[i] ? (uint32_t)(((uint64_t)threads[i] + tg[i] - 1) / tg[i]) : 0;
    return dispatch(c, threads, tg, groups);
}

/* NVGMetal's own kernel between two segments of a render encoder (M12 phase 2), or anywhere outside an encoder: the
 * compute state of the command is saved and put back, the packages' per-encoder state (useResource) is not touched.
 * full: a memory barrier from every earlier command first (the kernel reads memory through addresses the tracker does
 * not see). */
int nvg_cmd_builtin_dispatch(struct nvg_cmd *c, struct nvg_kernel *k, const struct nvg_buffer *const *bufs, uint32_t nbuf,
                             const uint32_t threads[3], const uint32_t tg[3], int full)
{
    if (c->error) return -1;
    if (!k || nbuf > NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "NVGMetal kernel: none, or too many buffers"); return -1; }
    const int in = c->in_compute; struct nvg_kernel *kernel = c->kernel; VkPipeline bound = c->bound;
    uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES], off[NVG_ADDRESS_TABLE_ENTRIES]; uint32_t tg_len[NVG_TG_SLOTS];
    const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
    memcpy(addr, c->addr, sizeof addr); memcpy(off, c->off, sizeof off); memcpy(buf, c->buf, sizeof buf); memcpy(tg_len, c->tg_len, sizeof tg_len);
    c->in_compute = 1; c->kernel = k; c->bound = VK_NULL_HANDLE;
    memset(c->addr, 0, sizeof c->addr); memset(c->buf, 0, sizeof c->buf); memset(c->off, 0, sizeof c->off); memset(c->tg_len, 0, sizeof c->tg_len);
    for (uint32_t i = 0; i < nbuf; i++) nvg_compute_set_buffer(c, i, bufs[i], 0);
    if (full) {
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_MEMORY_READ_BIT };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
        PFN_vkCmdPipelineBarrier2 pb = (PFN_vkCmdPipelineBarrier2)c->d->gdpa(c->d->dev, "vkCmdPipelineBarrier2");
        if (pb) pb(nvg_cb_vk(c->cb), &di);
    }
    int r = c->error ? -1 : nvg_compute_dispatch_threads(c, threads, tg);
    (void)bound;   /* the kernel's pipeline is the one bound now: the encoder's next dispatch binds its own again */
    c->in_compute = in; c->kernel = kernel; c->bound = VK_NULL_HANDLE;
    memcpy(c->addr, addr, sizeof addr); memcpy(c->off, off, sizeof off); memcpy(c->buf, buf, sizeof buf); memcpy(c->tg_len, tg_len, sizeof tg_len);
    return r || c->error ? -1 : 0;
}

/* ---- blit encoder -------------------------------------------------------------------------------------------------- */
int nvg_blit_copy_buffer(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t so, const struct nvg_buffer *dst,
                         uint64_t dof, uint64_t size)
{
    if (c->error) return -1;
    if (!src || !dst || so > src->length || size > src->length - so || dof > dst->length || size > dst->length - dof) {
        nvg_cmd_fail(c, -1, "copy of %llu bytes outside a buffer", (unsigned long long)size); return -1;
    }
    if (!size) return 0;
    if (src->buffer == dst->buffer && so < dof + size && dof < so + size) {
        nvg_cmd_fail(c, -1, "overlapping Vulkan buffer copy"); return -1;
    }
    struct nvg_hz_use u[2] = { { src->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 },
                               { dst->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, 2)) return -1;
    VkBufferCopy r = { so, dof, size };
    c->d->vk.CmdCopyBuffer(nvg_cb_vk(c->cb), src->buffer, dst->buffer, 1, &r);
    return 0;
}
int nvg_blit_fill_buffer(struct nvg_cmd *c, const struct nvg_buffer *dst, uint64_t off, uint64_t size, uint8_t value)
{
    if (c->error) return -1;
    if (!dst || (off & 3) || (size & 3) || off > dst->length || size > dst->length - off) {
        nvg_cmd_fail(c, -1, "fill of %llu bytes at %llu: outside the buffer or not a multiple of 4", (unsigned long long)size,
                 (unsigned long long)off);
        return -1;
    }
    if (!size) return 0;
    struct nvg_hz_use u = { dst->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 };
    if (nvg_cmd_point(c, &u, 1)) return -1;
    c->d->vk.CmdFillBuffer(nvg_cb_vk(c->cb), dst->buffer, off, size, value * 0x01010101u);
    return 0;
}
