/* nvg_args_heap.inc: trozo de nvg_args.c, que lo incluye; no se compila solo. */
/* ==== set 2: the bindless heap ====================================================================================== */
static const VkDescriptorType heap_type[NVG_HEAP_BINDINGS] = {
    VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
    VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER
};
static const uint32_t heap_abi[NVG_HEAP_BINDINGS] = {
    NVG_HEAP_SAMPLED_IMAGES, NVG_HEAP_SAMPLERS, NVG_HEAP_STORAGE_IMAGES, NVG_HEAP_UNIFORM_TEXELS, NVG_HEAP_STORAGE_TEXELS
};
static uint32_t min32(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* the placeholders of index 0: a 1x1 RGBA8 image (sampled and storage), a 64-byte R32_UINT texel buffer, a sampler */
static int placeholders_make(struct nvg_device *d, struct args_dev *a, char *why, size_t n)
{
    VkResult r;
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { 1, 1, 1 }, 1, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                             VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    if ((r = DEVFN(d, CreateImage)(d->dev, &ii, NULL, &a->ph_image))) { a->ph_image = VK_NULL_HANDLE; snprintf(why, n, "placeholder image: %d", r); return -1; }
    VkMemoryRequirements mr;
    DEVFN(d, GetImageMemoryRequirements)(d->dev, a->ph_image, &mr);
    int t = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)(t < 0 ? 0 : t) };
    if (t < 0 || (r = d->vk.AllocateMemory(d->dev, &ai, NULL, &a->ph_image_mem)) ||
        (r = DEVFN(d, BindImageMemory)(d->dev, a->ph_image, a->ph_image_mem, 0))) {
        snprintf(why, n, "placeholder image memory: %d", r); return -1;
    }
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, a->ph_image, VK_IMAGE_VIEW_TYPE_2D,
                                 VK_FORMAT_R8G8B8A8_UNORM, { 0, 0, 0, 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    if ((r = DEVFN(d, CreateImageView)(d->dev, &vi, NULL, &a->ph_view))) { a->ph_view = VK_NULL_HANDLE; snprintf(why, n, "placeholder view: %d", r); return -1; }
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 64,
                              VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &a->ph_buffer))) { a->ph_buffer = VK_NULL_HANDLE; snprintf(why, n, "placeholder buffer: %d", r); return -1; }
    d->vk.GetBufferMemoryRequirements(d->dev, a->ph_buffer, &mr);
    t = nvg_dev_pick_type(d, mr.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    ai.allocationSize = mr.size; ai.memoryTypeIndex = (uint32_t)(t < 0 ? 0 : t);
    if (t < 0 || (r = d->vk.AllocateMemory(d->dev, &ai, NULL, &a->ph_buffer_mem)) ||
        (r = d->vk.BindBufferMemory(d->dev, a->ph_buffer, a->ph_buffer_mem, 0))) {
        snprintf(why, n, "placeholder buffer memory: %d", r); return -1;
    }
    VkBufferViewCreateInfo bv = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, a->ph_buffer, VK_FORMAT_R32_UINT, 0, 64 };
    if ((r = DEVFN(d, CreateBufferView)(d->dev, &bv, NULL, &a->ph_texels))) { a->ph_texels = VK_NULL_HANDLE; snprintf(why, n, "placeholder texels: %d", r); return -1; }
    VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
                               .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                               .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    if ((r = DEVFN(d, CreateSampler)(d->dev, &si, NULL, &a->ph_sampler))) { a->ph_sampler = VK_NULL_HANDLE; snprintf(why, n, "placeholder sampler: %d", r); return -1; }
    return 0;
}

/* under a->mu: makes the heap once; its absence is remembered with the reason */
/* the heap's pool, set and placeholders, index 0 written (first use, and again on a rebuilt device: B5) */
static int heap_make(struct nvg_device *d, struct args_dev *a)
{
    struct nvg_args_heap_info *in = &a->info;
    VkDescriptorSetLayout layout = nvg_device_heap_layout(d);
    if (!layout) { snprintf(in->why, sizeof in->why, "the device has no heap layout (set 2)"); return -1; }
    VkDescriptorPoolSize ps[NVG_HEAP_BINDINGS];
    for (uint32_t i = 0; i < NVG_HEAP_BINDINGS; i++) { ps[i] = (VkDescriptorPoolSize){ heap_type[i], heap_abi[i] }; in->count[i] = heap_abi[i]; }
    VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL,
                                      VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, 1, NVG_HEAP_BINDINGS, ps };
    VkResult r;
    if ((r = d->vk.CreateDescriptorPool(d->dev, &pi, NULL, &a->pool))) {
        a->pool = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap descriptor pool: %d", r); return -1;
    }
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, a->pool, 1, &layout };
    if ((r = d->vk.AllocateDescriptorSets(d->dev, &ai, &a->set))) { a->set = VK_NULL_HANDLE; snprintf(in->why, sizeof in->why, "heap descriptor set: %d", r); return -1; }
    if (placeholders_make(d, a, in->why, sizeof in->why)) { placeholders_destroy(d, a); return -1; }
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkWriteDescriptorSet w[NVG_HEAP_BINDINGS] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
    d->vk.UpdateDescriptorSets(d->dev, NVG_HEAP_BINDINGS, w, 0, NULL);
    return 0;
}

static int heap_ensure(struct nvg_device *d, struct args_dev *a)
{
    if (a->tried) return a->info.ok ? 0 : -1;
    a->tried = 1;
    struct nvg_args_heap_info *in = &a->info;
    if (heap_make(d, a)) return -1;
    /* a texture's one index is valid in bindings 0, 2, 3 and 4; the mask is what the shader reads of a handle */
    uint32_t t = min32(min32(heap_abi[0], heap_abi[2]), min32(heap_abi[3], heap_abi[4]));
    a->tex.limit = min32(t - 1, NVG_ARGS_TEXTURE_INDEX_MASK);
    a->smp.limit = min32(heap_abi[1] - 1, NVG_ARGS_SAMPLER_INDEX_MASK);
    a->tex.next = a->smp.next = 1;   /* index 0 is "no resource" (NVG_HEAP_NULL_INDEX) */
    in->textures = a->tex.limit; in->samplers = a->smp.limit;
    in->ok = 1;
    snprintf(in->why, sizeof in->why, "ok");
    return 0;
}

/* the placeholders' contents (zero) and layout (GENERAL), once, before the heap is handed out: a submission of its
 * own on the device's queue, followed by a barrier to everything after it */
static int placeholders_init(struct nvg_device *d, struct args_dev *a)
{
    pthread_mutex_lock(&a->init_mu);
    if (a->initialized) { pthread_mutex_unlock(&a->init_mu); return a->initialized > 0 ? 0 : -1; }
    a->initialized = -1;
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_cmd *c = q ? nvg_cmd_create(d, q) : NULL;
    if (c) {
        VkCommandBuffer cb = nvg_cb_vk(c->cb);
        VkImageMemoryBarrier2 ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_NONE, 0,
                                     VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                                     VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, a->ph_image,
                                     { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 0, NULL, 0, NULL, 1, &ib };
        d->qf.CmdPipelineBarrier2(cb, &di);
        VkClearColorValue zero = { .uint32 = { 0, 0, 0, 0 } };
        VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        DEVFN(d, CmdClearColorImage)(cb, a->ph_image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
        d->vk.CmdFillBuffer(cb, a->ph_buffer, 0, VK_WHOLE_SIZE, 0);
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
        VkDependencyInfo d2 = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
        d->qf.CmdPipelineBarrier2(cb, &d2);
        struct nvg_cb *qcb = nvg_cmd_cb(c);
        nvg_cb_retain(qcb);
        int e = nvg_cmd_commit_hooks(c) || nvg_cb_commit(qcb);
        nvg_cmd_release(c);
        if (!e) nvg_cb_wait_completed(qcb);
        if (!e && nvg_cb_status(qcb) == NVG_CB_COMPLETED) a->initialized = 1;
        nvg_cb_release(qcb);
    }
    if (q) nvg_cq_destroy(q);
    pthread_mutex_unlock(&a->init_mu);
    return a->initialized > 0 ? 0 : -1;
}

/* the heap, made and initialized; NULL (reason in a->info.why) when it cannot be */
static struct args_dev *heap(struct nvg_device *d)
{
    struct args_dev *a = dev_state(d);
    if (!a) return NULL;
    pthread_mutex_lock(&a->mu);
    int e = heap_ensure(d, a);
    pthread_mutex_unlock(&a->mu);
    if (e) return NULL;
    if (placeholders_init(d, a)) {
        pthread_mutex_lock(&a->mu);
        if (a->info.ok) { a->info.ok = 0; snprintf(a->info.why, sizeof a->info.why, "the placeholders of index 0 could not be written"); }
        pthread_mutex_unlock(&a->mu);
        return NULL;
    }
    hook_register(d, a);
    pthread_mutex_lock(&d->mu);
    d->null_view = a->ph_view; d->null_sampler = a->ph_sampler;
    pthread_mutex_unlock(&d->mu);
    return a;
}

/* ---- B5: the heap on a rebuilt device ----
 * The indices handed out stay what they were (an argument buffer of the app holds them): the new set gets index 0's
 * placeholders, the placeholders again at every free index, and the packages that own an index (textures, samplers)
 * write theirs in their own attach, which runs after this one. */
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    struct args_dev *a = p;
    unsigned k = 0;
    pthread_mutex_lock(&a->nmu);
    /* the app's pages are imported again whatever happens; only an address somebody keeps (the app's gpuAddress, an
     * argument buffer, an indirect command buffer) holds the rebuild back, and only when the import cannot be replayed */
    for (struct nvg_nocopy *x = a->nocopies; d->recover == 1 && x; x = x->next) k += x->b->address_named && !(x->mem_capture || x->b->capture);
    pthread_mutex_unlock(&a->nmu);
    if (k) { nvg_say(why, n, "%u no-copy buffers whose GPU address the app holds (their import of host pages cannot keep it)", k); return 0; }
    return 1;
}
static void nocopy_detach(struct nvg_device *d, struct args_dev *a);
static int nocopy_attach(struct nvg_device *d, struct args_dev *a);
static void rb_detach(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    nocopy_detach(d, a);
    pthread_mutex_lock(&a->mu);
    if (a->pool) d->vk.DestroyDescriptorPool(d->dev, a->pool, NULL);
    a->pool = VK_NULL_HANDLE; a->set = VK_NULL_HANDLE;
    placeholders_destroy(d, a);
    pthread_mutex_unlock(&a->mu);
    pthread_mutex_lock(&d->mu);
    d->null_view = VK_NULL_HANDLE; d->null_sampler = VK_NULL_HANDLE;
    pthread_mutex_unlock(&d->mu);
}
static void rb_fill_free(struct nvg_device *d, struct args_dev *a)
{
    VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    for (size_t k = 0; k < a->tex.nfree; k++) {
        uint32_t i = a->tex.free[k];
        VkWriteDescriptorSet w[4] = {
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
        d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    }
    for (size_t k = 0; k < a->smp.nfree; k++) {
        VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, a->smp.free[k], 1,
                                   VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
        d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    }
}
static int rb_attach(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    dev_fns(d, a);
    if (nocopy_attach(d, a)) return -1;   /* before the textures package's attach: its texel views name these buffers */
    pthread_mutex_lock(&a->mu);
    if (!a->info.ok) { a->tried = 0; pthread_mutex_unlock(&a->mu); return 0; }   /* never made: made at its first use */
    int e = heap_make(d, a);
    if (!e) rb_fill_free(d, a);
    else a->info.ok = 0;
    pthread_mutex_unlock(&a->mu);
    if (e) return -1;
    pthread_mutex_lock(&a->init_mu); a->initialized = 0; pthread_mutex_unlock(&a->init_mu);
    if (placeholders_init(d, a)) return -1;
    pthread_mutex_lock(&d->mu);
    d->null_view = a->ph_view; d->null_sampler = a->ph_sampler;
    pthread_mutex_unlock(&d->mu);
    return 0;
}

VkDescriptorSet nvg_args_heap_set(struct nvg_device *d)
{
    struct args_dev *a = heap(d);
    return a ? a->set : VK_NULL_HANDLE;
}
void nvg_args_attach(struct nvg_device *d) { (void)heap(d); }
struct nvg_args_heap_info nvg_args_heap_info(struct nvg_device *d)
{
    struct nvg_args_heap_info in = { 0 };
    struct args_dev *a = dev_state(d);
    if (!a) { snprintf(in.why, sizeof in.why, "out of memory"); return in; }
    (void)heap(d);
    pthread_mutex_lock(&a->mu);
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
/* n consecutive indices (a texture's storage views of its levels): from the never-used end only, so freed single
 * indices are not searched for a run; 0 when the space has no such run */
static uint32_t space_take_run(struct space *s, uint32_t n)
{
    if (n <= 1) return space_take(s);
    if (s->next + (n - 1) > s->limit || s->next + (n - 1) < s->next) return 0;
    uint32_t i = s->next;
    s->next += n; s->live += n;
    return i;
}
static int space_give(struct space *s, uint32_t i)
{
    if (nvg_grow((void **)&s->free, &s->cap, s->nfree + 1, sizeof *s->free)) return -1;
    s->free[s->nfree++] = i;
    return 0;
}

/* writes the views of one index; kind 0 images, 1 texel buffers, 2 sampler */
static uint32_t heap_put(struct nvg_device *d, int kind, VkImageView v0, VkImageView v1, VkBufferView t0, VkBufferView t1,
                         VkSampler smp, char *why, size_t why_len)
{
    struct args_dev *a = heap(d);
    if (!a) {
        struct args_dev *x = dev_state(d);
        nvg_say(why, why_len, "no bindless heap: %s", x ? x->info.why : "out of memory");
        return 0;
    }
    if (kind == 0 ? !v0 && !v1 : kind == 1 ? !t0 && !t1 : !smp) { nvg_say(why, why_len, "no view to put in the heap"); return 0; }
    pthread_mutex_lock(&a->mu);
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
    uint32_t nw = 0;
    /* audit 14-dic: a texture index is one index in bindings 0, 2, 3 and 4. What this resource does not fill gets the
     * placeholders of index 0, never what the index's last owner left there (a view since destroyed): a shader that
     * reads a handle through another binding than its kind's reads a valid empty descriptor. */
    VkWriteDescriptorSet w[4];
    if (kind == 0) { if (!v0) v0 = a->ph_view; if (!v1) v1 = a->ph_view; t0 = t1 = a->ph_texels; }
    else if (kind == 1) { if (!t0) t0 = a->ph_texels; if (!t1) t1 = a->ph_texels; v0 = v1 = a->ph_view; }
    ii[0].imageView = v0; ii[1].imageView = v1; tv[0] = t0; tv[1] = t1;
    if (kind != 2) {
        if (v0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1,
                                                  VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL };
        if (v1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL };
        if (t0) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &tv[0] };
        if (t1) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1,
                                                  VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &tv[1] };
    } else {
        w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, i, 1,
                                          VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
    }
    d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
    return i;
}
uint32_t nvg_args_heap_texture(struct nvg_device *d, VkImageView sampled, VkImageView storage, char *why, size_t why_len)
{
    return heap_put(d, 0, sampled, storage, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, why, why_len);
}
/* the storage views of levels 1..n at index + 1..n of binding 2 (the placeholders in the other bindings) */
static void put_levels(struct args_dev *a, struct nvg_device *d, uint32_t index, const VkImageView *lv, uint32_t n)
{
    for (uint32_t k = 0; k < n; k++) {
        VkDescriptorImageInfo ph = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo st = { VK_NULL_HANDLE, lv[k] ? lv[k] : a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet w[4] = {
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ph, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &st, NULL, NULL },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
            { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, index + 1 + k, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
        d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    }
}
uint32_t nvg_args_heap_texture_levels(struct nvg_device *d, VkImageView sampled, VkImageView storage, const VkImageView *lv,
                                      uint32_t nlv, char *why, size_t why_len)
{
    if (!nlv) return nvg_args_heap_texture(d, sampled, storage, why, why_len);
    struct args_dev *a = heap(d);
    if (!a) {
        struct args_dev *x = dev_state(d);
        nvg_say(why, why_len, "no bindless heap: %s", x ? x->info.why : "out of memory");
        return 0;
    }
    pthread_mutex_lock(&a->mu);
    uint32_t i = space_take_run(&a->tex, 1 + nlv);
    if (!i) {
        nvg_say(why, why_len, "the bindless heap has no run of %u free texture indices (%u in use)", 1 + nlv, a->tex.live);
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, sampled ? sampled : a->ph_view, VK_IMAGE_LAYOUT_GENERAL },
                                    { VK_NULL_HANDLE, storage ? storage : a->ph_view, VK_IMAGE_LAYOUT_GENERAL } };
    VkWriteDescriptorSet w[4] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, i, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, i, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels } };
    d->vk.UpdateDescriptorSets(d->dev, 4, w, 0, NULL);
    put_levels(a, d, i, lv, nlv);
    pthread_mutex_unlock(&a->mu);
    return i;
}
void nvg_args_heap_update_levels(struct nvg_device *d, uint32_t index, const VkImageView *lv, uint32_t nlv)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index || !nlv) return;
    pthread_mutex_lock(&a->mu);
    put_levels(a, d, index, lv, nlv);
    pthread_mutex_unlock(&a->mu);
}
/* The views of an index that exists (the pager moved the image): no command buffer holds the index. */
void nvg_args_heap_update_texture(struct nvg_device *d, uint32_t index, VkImageView sampled, VkImageView storage)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index) return;
    VkDescriptorImageInfo ii[2] = { { VK_NULL_HANDLE, sampled, VK_IMAGE_LAYOUT_GENERAL }, { VK_NULL_HANDLE, storage, VK_IMAGE_LAYOUT_GENERAL } };
    VkWriteDescriptorSet w[2];
    uint32_t nw = 0;
    if (sampled) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, index, 1,
                                                   VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii[0], NULL, NULL };
    if (storage) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, index, 1,
                                                   VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL };
    if (!nw) return;
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
/* B5: an index that exists written again after a device rebuild (texel buffer views, or a sampler) */
void nvg_args_heap_update_texel(struct nvg_device *d, uint32_t index, VkBufferView uniform, VkBufferView storage)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index) return;
    VkBufferView tv[2] = { uniform ? uniform : a->ph_texels, storage ? storage : a->ph_texels };
    VkWriteDescriptorSet w[2] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, index, 1, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &tv[0] },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, index, 1, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &tv[1] } };
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, 2, w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
void nvg_args_heap_update_sampler(struct nvg_device *d, uint32_t index, VkSampler smp)
{
    struct args_dev *a = dev_state(d);
    if (!a || !a->set || !index || !smp) return;
    VkDescriptorImageInfo si = { smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, index, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
    pthread_mutex_lock(&a->mu);
    d->vk.UpdateDescriptorSets(d->dev, 1, &w, 0, NULL);
    pthread_mutex_unlock(&a->mu);
}
uint32_t nvg_args_heap_texel_buffer(struct nvg_device *d, VkBufferView uniform, VkBufferView storage, char *why, size_t why_len)
{
    return heap_put(d, 1, VK_NULL_HANDLE, VK_NULL_HANDLE, uniform, storage, VK_NULL_HANDLE, why, why_len);
}
uint32_t nvg_args_heap_sampler(struct nvg_device *d, VkSampler s, char *why, size_t why_len)
{
    return heap_put(d, 2, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, s, why, why_len);
}

#define REL_SAMPLER 0x80000000u
static void heap_reuse(struct nvg_device *d, void *arg)
{
    uint32_t v = (uint32_t)(uintptr_t)arg;
    /* look up, never make: an index can only come from a heap this state made. When the device is being destroyed
     * the slots go from the last one down, so a texture another package still held (NVG_EXT_PRESENT keeps the
     * IOSurface textures the frontal never destroyed) is released after this state is gone; making it again here
     * leaked it (ASan in test_pkg_present). With the heap gone the index means nothing. */
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (!a) return;
    pthread_mutex_lock(&a->mu);
    struct space *s = (v & REL_SAMPLER) ? &a->smp : &a->tex;
    /* audit 14-dic: the freed index points at the placeholders again (its views are destroyed after this): a stale
     * handle an argument buffer still holds reads an empty descriptor, not a destroyed view */
    const uint32_t idx = v & ~REL_SAMPLER;
    if (a->set && idx) {
        VkDescriptorImageInfo ii = { VK_NULL_HANDLE, a->ph_view, VK_IMAGE_LAYOUT_GENERAL };
        VkDescriptorImageInfo si = { a->ph_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED };
        VkWriteDescriptorSet w[4];
        uint32_t nw = 0;
        if (v & REL_SAMPLER) {
            if (a->ph_sampler) w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLERS, idx, 1,
                                                                 VK_DESCRIPTOR_TYPE_SAMPLER, &si, NULL, NULL };
        } else if (a->ph_view && a->ph_texels) {
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_SAMPLED, idx, 1,
                                              VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, NULL, NULL };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE, idx, 1,
                                              VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii, NULL, NULL };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_UNIFORM_TEXELS, idx, 1,
                                              VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, &a->ph_texels };
            w[nw++] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, a->set, NVG_HEAP_BIND_STORAGE_TEXELS, idx, 1,
                                              VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, NULL, NULL, &a->ph_texels };
        }
        if (nw) d->vk.UpdateDescriptorSets(d->dev, nw, w, 0, NULL);
    }
    if (!space_give(s, idx)) s->live--;   /* no memory: the index is lost, never handed out twice */
    pthread_mutex_unlock(&a->mu);
}
void nvg_args_heap_release(struct nvg_device *d, int kind, uint32_t index)
{
    if (!index || (kind != NVG_ARGS_HEAP_TEXTURE && kind != NVG_ARGS_HEAP_SAMPLER)) return;
    uint32_t v = index | (kind == NVG_ARGS_HEAP_SAMPLER ? REL_SAMPLER : 0);
    /* no memory to park it: the index stays taken (a leak of one slot, never a reuse while the GPU reads it) */
    (void)nvg_dev_defer_fn(d, heap_reuse, (void *)(uintptr_t)v);
}

