/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_device.c, part: B5: rebuild after a device loss. Included by nvg_device.c only, in this place: it shares that file's static helpers. */
/* ---- B5: rebuild after a device loss (nvg_device.h) ------------------------------------------------------------------ */
void nvg_dev_ext_rebuild(struct nvg_device *d, int slot, int (*can)(struct nvg_device *, void *, char *, size_t),
                         void (*detach)(struct nvg_device *, void *), int (*attach)(struct nvg_device *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu);
    d->ext_can[slot] = can; d->ext_detach[slot] = detach; d->ext_attach[slot] = attach;
    pthread_mutex_unlock(&d->mu);
}
void nvg_dev_ext_rebuild_finish(struct nvg_device *d, int slot, int (*finish)(struct nvg_device *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu); d->ext_finish[slot] = finish; pthread_mutex_unlock(&d->mu);
}
void nvg_device_set_cpu_rebind(struct nvg_device *d, int (*fn)(uint64_t, uint64_t, uint64_t)) { d->cpu_rebind = fn; }
void nvg_device_set_cpu_hold(struct nvg_device *d, int (*hold)(uint64_t, uint64_t, int), int (*unbind)(uint64_t, uint64_t))
{
    d->cpu_hold = hold; d->cpu_unbind = unbind;
}
void nvg_device_set_fd_ops(struct nvg_device *d, int (*dup_fn)(int), int (*close_fn)(int))
{
    d->fd_dup = dup_fn && close_fn ? dup_fn : NULL;
    d->fd_close = dup_fn && close_fn ? close_fn : NULL;
}
uint32_t nvg_device_generation(const struct nvg_device *d) { return d->generation; }
int nvg_device_lost(struct nvg_device *d) { return nvg_pq_lost(d->pq); }
void nvg_device_mark_lost(struct nvg_device *d) { nvg_pq_test_lose(d->pq); }

static const int rebuild_order[NVG_EXT_SLOTS] = { NVG_EXT_APPS, NVG_EXT_PRESENT, NVG_EXT_RENDER, NVG_EXT_TEXTURE, NVG_EXT_ARGS,
                                                  NVG_EXT_SYNC, 6, 7 };

/* the new device's handles into d (the shell n is freed without destroying them) */
static void transplant(struct nvg_device *d, struct nvg_device *n)
{
    d->instance = n->instance; d->phys = n->phys; d->dev = n->dev; d->gdpa = n->gdpa;
    d->vk = n->vk; d->qf = n->qf;
    memcpy(d->set_layout, n->set_layout, sizeof d->set_layout);
    d->set0 = n->set0; d->heap_layout = n->heap_layout; d->empty_layout = n->empty_layout;
    d->layout = n->layout; d->glayout = n->glayout; d->olayout = n->olayout;
    d->mem_capture = n->mem_capture; d->buf_capture = n->buf_capture;
    d->set_priority = NULL;
    if (n->alloc) nvg_allocator_destroy(n->alloc);   /* empty: no block was made */
    if (n->rids) nvg_rid_table_destroy(n->rids);
    pthread_mutex_destroy(&n->mu); pthread_mutex_destroy(&n->rmu);
    pthread_mutex_destroy(&n->smu); pthread_mutex_destroy(&n->gm); pthread_cond_destroy(&n->gcv); pthread_mutex_destroy(&n->imu); pthread_cond_destroy(&n->icv);
    free(n->pools); free(n->maps); free(n->def); free(n->ready); free(n->free_dpools); free(n->rmem); free(n->bufs); free(n->info_app);
    free(n);
}

static int rebuild_locked(struct nvg_device *d, char *why, size_t why_len, int *closed);
/* what refuses a rebuild before anything is touched. recording: a command buffer still being recorded refuses too (it
 * passes: the next try may find none; the rest stays as it is for the process) */
static int rebuild_can(struct nvg_device *d, int recording, char *why, size_t why_len)
{
    if (!d->recover) { nvg_say(why, why_len, "device lost; rebuild off (NVG_RECOVER=0, or a driver without it)"); return -1; }
    if (atomic_load(&d->recover_off)) { nvg_say(why, why_len, "device lost; rebuild off: the card was full and plain memory was used"); return -1; }
    pthread_mutex_lock(&d->mu);
    int open = 0;
    for (struct nvg_cmd *c = d->cmds; recording && c && !open; c = c->cnext) open = nvg_cb_status(c->cb) < NVG_CB_COMMITTED;
    int slot = -1;
    for (int i = 0; i < NVG_EXT_SLOTS && slot < 0; i++) if (d->ext[i] && (!d->ext_detach[i] || !d->ext_attach[i])) slot = i;
    pthread_mutex_unlock(&d->mu);
    if (open) { nvg_say(why, why_len, "a command buffer is still being recorded"); return -1; }
    if (slot >= 0) { nvg_say(why, why_len, "package slot %d cannot be rebuilt", slot); return -1; }
    /* every package's reason, not the first one's: what a check before a fault is asked for (nvg_device_rebuild_check)
     * tells in one go */
    char all[400] = "", one[200];
    size_t at = 0;
    int refused = 0;
    for (int i = 0; i < NVG_EXT_SLOTS; i++) {
        one[0] = 0;
        if (!d->ext[i] || !d->ext_can[i] || d->ext_can[i](d, d->ext[i], one, sizeof one)) continue;
        refused = 1;
        const int w = snprintf(all + at, sizeof all - at, "%s%s", at ? "; " : "", one[0] ? one : "a package cannot be rebuilt");
        if (w > 0) at = at + (size_t)w < sizeof all ? at + (size_t)w : sizeof all - 1;
    }
    if (refused) { nvg_say(why, why_len, "%s", all); return -1; }
    if (!d->gdpa(d->dev, "vkGetMemoryFdKHR")) { nvg_say(why, why_len, "no vkGetMemoryFdKHR"); return -1; }
    return 0;
}
int nvg_device_rebuild_check(struct nvg_device *d, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    return rebuild_can(d, 0, why, why_len);
}
/* one rebuild or one idle tick at a time: the tick reaches the packages and the allocator a rebuild moves */
int nvg_device_rebuild(struct nvg_device *d, char *why, size_t why_len)
{
    pthread_mutex_lock(&d->smu);
    int closed = 0;
    const int r = rebuild_locked(d, why, why_len, &closed);
    if (closed) nvg_gate_open(d);
    pthread_mutex_unlock(&d->smu);
    return r;
}
static int rebuild_locked(struct nvg_device *d, char *why, size_t why_len, int *closed)
{
    nvg_say(why, why_len, "ok");
    if (!nvg_pq_lost(d->pq)) return 1;
    if (rebuild_can(d, 1, why, why_len)) return -1;
    PFN_vkGetMemoryFdKHR get_fd = (PFN_vkGetMemoryFdKHR)d->gdpa(d->dev, "vkGetMemoryFdKHR");
    /* 1. what is still queued ends in error; every deferred release runs (they name objects of the lost device) */
    nvg_pq_wait_idle_lost(d->pq, d->vk.DeviceWaitIdle);
    if (nvg_gate_close(d)) { nvg_say(why, why_len, "resources are being made or released"); return -1; }
    *closed = 1;
    /* again, now that none can be made: one made between the look above and the gate's close records on this device */
    int open = 0;
    pthread_mutex_lock(&d->mu);
    for (struct nvg_cmd *c = d->cmds; c && !open; c = c->cnext) open = nvg_cb_status(c->cb) < NVG_CB_COMMITTED;
    pthread_mutex_unlock(&d->mu);
    if (open) { nvg_say(why, why_len, "a command buffer is still being recorded"); return -1; }
    if (nvg_pq_detach(d->pq)) { nvg_say(why, why_len, "queue not lost"); return -1; }
    pthread_mutex_lock(&d->mu); collect_locked(d, UINT64_MAX, UINT64_MAX); pthread_mutex_unlock(&d->mu);
    run_ready(d);
    /* 2. the packages' objects, users before what they use */
    for (int j = 0; j < NVG_EXT_SLOTS; j++) { int i = rebuild_order[j]; if (d->ext[i]) d->ext_detach[i](d, d->ext[i]); }
    pthread_mutex_lock(&d->mu); collect_locked(d, UINT64_MAX, UINT64_MAX); pthread_mutex_unlock(&d->mu);
    run_ready(d);
    /* 3. the core's: kernel variants (made again at their next use), chunks, argument pools, buffers */
    pthread_mutex_lock(&d->mu);
    for (struct nvg_kernel *k = d->kernels; k; k = k->knext) {
        pthread_mutex_lock(&k->mu);
        for (unsigned i = 0; i < k->n; i++) d->vk.DestroyPipeline(d->dev, k->v[i].pipe, NULL);
        k->n = 0;
        pthread_mutex_unlock(&k->mu);
    }
    while (d->free_chunks) { struct chunk *k = d->free_chunks; d->free_chunks = k->next; chunk_destroy(d, k); }
    for (struct nvg_cmd *c = d->cmds; c; c = c->cnext) {
        for (struct chunk *k = c->chunks; k; k = k->next)
            if (!k->dead) { d->vk.DestroyBuffer(d->dev, k->buffer, NULL); nvg_free(d->alloc, &k->al); k->buffer = VK_NULL_HANDLE; k->dead = 1; }
        c->ndpools = 0;   /* destroyed below with the device's */
    }
    for (size_t i = 0; i < d->npools; i++) d->vk.DestroyDescriptorPool(d->dev, d->pools[i], NULL);
    for (size_t i = 0; i < d->nfree_dpools; i++) d->vk.DestroyDescriptorPool(d->dev, d->free_dpools[i], NULL);
    d->npools = d->nfree_dpools = 0; d->pool_left = 0;
    for (size_t i = 0; i < d->nbufs; i++) { d->vk.DestroyBuffer(d->dev, d->bufs[i]->buffer, NULL); d->bufs[i]->buffer = VK_NULL_HANDLE; }
    pthread_mutex_unlock(&d->mu);
    /* 4. the allocator's memory: one descriptor each, then the lost device ends (its VAs too: the new device's imports
     * take the same addresses in the same address space) */
    pthread_mutex_lock(&d->rmu);
    size_t nm = d->nrmem;
    int *fds = calloc(nm ? nm : 1, sizeof *fds);
    int bad = !fds;
    for (size_t i = 0; i < nm && !bad; i++) {
        VkMemoryGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, d->rmem[i].cur, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        fds[i] = -1;
        if (d->rmem[i].fd >= 0) { if ((fds[i] = fd_dup_(d, d->rmem[i].fd)) < 0) bad = 1; }
        else if (get_fd(d->dev, &gi, &fds[i]) || fds[i] < 0) bad = 1;
    }
    pthread_mutex_unlock(&d->rmu);
    if (bad) {
        nvg_say(why, why_len, "memory export failed: the device stays lost");
        for (size_t i = 0; fds && i < nm; i++) fd_close_(d, fds[i]);
        free(fds);
        return -1;   /* objects already destroyed: the device is lost for good, as before */
    }
    /* each mapped memory's CPU range is reserved as soon as it is free: until its import is mapped there again nothing
     * else may land in it (the new device's own mappings, another thread's, or another of these memories' new mapping) */
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < nm; i++) {
        struct rmem *m = &d->rmem[i];
        d->vk.FreeMemory(d->dev, m->cur, NULL);
        if (m->map && d->cpu_rebind && d->cpu_hold) (void)d->cpu_hold((uint64_t)(uintptr_t)m->map, m->size, m->alias);
    }
    pthread_mutex_unlock(&d->rmu);
    for (int s = 0; s < NVG_LAYOUT_STAGES; s++) if (d->set_layout[s]) d->vk.DestroyDescriptorSetLayout(d->dev, d->set_layout[s], NULL);
    if (d->heap_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->heap_layout, NULL);
    if (d->empty_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->empty_layout, NULL);
    if (d->layout) d->vk.DestroyPipelineLayout(d->dev, d->layout, NULL);
    if (d->glayout) d->vk.DestroyPipelineLayout(d->dev, d->glayout, NULL);
    if (d->olayout) d->vk.DestroyPipelineLayout(d->dev, d->olayout, NULL);
    d->vk.DestroyDevice(d->dev, NULL);
    d->dev = VK_NULL_HANDLE;   /* the instance stays: the new device is made on it */
    /* 5. the new device, made as the first was */
    char nwhy[256];
    struct nvg_device_info ninfo = d->info;
    ninfo.flags |= d->recover == 1 ? NVG_DEV_REBUILT_SAME : NVG_DEV_REBUILT_MOVED;
    rebuild_instance = d->instance;
    struct nvg_device *n = nvg_device_create(&ninfo, nwhy, sizeof nwhy);
    rebuild_instance = VK_NULL_HANDLE;
    int fail = !n;
    if (n && (n->type_private != d->type_private || n->type_shared != d->type_shared || n->type_upload != d->type_upload ||
              n->mem.memoryTypeCount != d->mem.memoryTypeCount || n->recover != d->recover)) fail = 2;
    if (fail) {
        nvg_say(why, why_len, "new device: %s", fail == 1 ? nwhy : "not the same memory types");
        if (n) nvg_device_destroy(n);
        for (size_t i = 0; i < nm; i++) fd_close_(d, fds[i]);
        free(fds);
        return -1;
    }
    nvg_pq_destroy(n->pq); n->pq = NULL;   /* the device's own queue goes on (nvg_pq_attach) */
    transplant(d, n);
    /* 6. the memory again, at the same GPU addresses, mapped at the app's old CPU addresses */
    pthread_mutex_lock(&d->mu);
    pthread_mutex_lock(&d->rmu);
    size_t moved = 0;
    for (size_t i = 0; i < nm && !bad; i++) {
        struct rmem *m = &d->rmem[i];
        /* an import only: with VkExportMemoryAllocateInfo in the chain NVIDIA's driver made new memory at the captured
         * address and left the fd unused (K1 16-dic rebuild_core_probe r2/r3: same addresses, the bytes gone). The import
         * cannot be exported again (VUID-VkMemoryGetFdInfoKHR-handleType-00671): the first fd is kept and dup'd. */
        if (m->fd < 0 && (m->fd = fd_dup_(d, fds[i])) < 0) { bad = 1; break; }
        VkImportMemoryFdInfoKHR im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fds[i] };
        VkMemoryOpaqueCaptureAddressAllocateInfo ca = { VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO, &im, m->capture };
        VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, d->recover == 1 ? (void *)&ca : (void *)&im,
                                         VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT |
                                         (d->recover == 1 ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, m->size, m->type };
        VkDeviceMemory nm_ = VK_NULL_HANDLE;
        VkResult ir = d->vk.AllocateMemory(d->dev, &ai, NULL, &nm_);
        if (ir) { bad = (int)ir; break; }
        fds[i] = -1;   /* the import owns it */
        m->cur = nm_;
        if (m->map) {
            void *p = NULL;
            if (d->vk.MapMemory(d->dev, nm_, 0, VK_WHOLE_SIZE, 0, &p)) { bad = 1; break; }
            if (p == m->map) m->alias = 0;
            else if (d->cpu_rebind && !d->cpu_rebind((uint64_t)(uintptr_t)m->map, (uint64_t)(uintptr_t)p, m->size)) m->alias = 1;
            else {
                /* the old address cannot show it: CPU pointers move (host tests; a rebuild without the facade's entry).
                 * With the facade this is a pointer the app may still hold: counted and said below. A range that was
                 * held stays reserved, so that pointer faults instead of reaching someone else's pages. */
                for (size_t k = 0; k < d->nmaps; k++) if (d->maps[k].memory == m->key) d->maps[k].ptr = p;
                for (size_t k = 0; k < d->nbufs; k++) {
                    struct nvg_buffer *b = d->bufs[k];
                    if (!b->foreign && b->al.memory == m->key && b->contents) b->contents = (uint8_t *)p + b->al.offset;
                }
                m->map = p; m->alias = 0;
                moved++;
            }
        }
    }
    /* said, not acted on: how many of the new handles are the value of another memory's key (its handle on a device
     * that is gone). Keys and live handles are looked up apart, so this is harmless here; a count above 0 tells that
     * the driver hands old handle values out again. A memory made from now on with the value of a key is asked again
     * (block_alloc), and whose memory a buffer or a texture is on was said when it was made (NVG_BUF_*, rb_dev) */
    size_t reused = 0;
    for (size_t i = 0; i < nm && !bad; i++)
        for (size_t k = 0; k < nm; k++) if (k != i && (uint64_t)d->rmem[i].cur == d->rmem[k].key) { reused++; break; }
    d->generation++;
    pthread_mutex_unlock(&d->rmu);
    pthread_mutex_unlock(&d->mu);
    for (size_t i = 0; i < nm; i++) fd_close_(d, fds[i]);
    free(fds);
    if (bad) { nvg_say(why, why_len, "memory import failed (%d)", bad); return -1; }
    /* 7. the queue, then the core's buffers at their addresses, then the packages */
    VkQueue q;
    d->vk.GetDeviceQueue(d->dev, nvg_pq_family(d->pq), 0, &q);
    VkResult r = nvg_pq_attach(d->pq, d->dev, &d->qf, q);
    if (!r && d->caps.sparse) (void)nvg_pq_set_sparse(d->pq, (PFN_vkQueueBindSparse)nvg_dev_iproc(d, "vkQueueBindSparse"));
    if (r) { nvg_say(why, why_len, "queue: %d", r); return -1; }
    pthread_mutex_lock(&d->mu);
    for (size_t i = 0; i < d->nbufs && !bad; i++) {
        struct nvg_buffer *b = d->bufs[i];
        if (b->foreign == NVG_BUF_IMPORT) continue;   /* its owner makes it again (never by al.memory's value: a handle of the old device) */
        struct buf_ci ci; buffer_info(d, b->length, BUFFER_USAGE | d->extra_usage, b->capture, &ci);
        VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, VK_NULL_HANDLE };
        if (b->sp) { ci.bi.flags |= NVG_SPARSE_BUFFER_FLAGS; nvg_psparse_forget(b->sp); }   /* made again unmapped */
        if (d->vk.CreateBuffer(d->dev, &ci.bi, NULL, &b->buffer) ||
            (!b->sp && d->vk.BindBufferMemory(d->dev, b->buffer, nvg_dev_memory(d, b->al.memory), b->al.offset))) { bad = 1; break; }
        ai.buffer = b->buffer;
        const VkDeviceAddress a = d->vk.GetBufferDeviceAddress(d->dev, &ai);
        if (d->recover == 1 && a != b->address) bad = 2;
        b->address = a;
    }
    pthread_mutex_unlock(&d->mu);
    if (bad) { nvg_say(why, why_len, bad == 2 ? "a buffer moved: GPU addresses not kept" : "buffer remake failed"); return -1; }
    for (int j = NVG_EXT_SLOTS; j-- > 0;) {
        int i = rebuild_order[j];
        if (d->ext[i] && d->ext_attach[i](d, d->ext[i])) { nvg_say(why, why_len, "package slot %d: rebuild failed", i); nvg_pq_test_lose(d->pq); return -1; }
    }
    for (int j = NVG_EXT_SLOTS; j-- > 0;) {
        int i = rebuild_order[j];
        if (d->ext[i] && d->ext_finish[i] && d->ext_finish[i](d, d->ext[i])) {
            nvg_say(why, why_len, "package slot %d: an object was not made again", i); nvg_pq_test_lose(d->pq); return -1;
        }
    }
    fprintf(stderr, "nvg: device rebuilt (generation %u, %zu memories, %zu buffers, %zu CPU mappings moved, %zu handle values seen before)\n",
            d->generation, nm, d->nbufs, moved, reused);
#ifdef __APPLE__
    nvg_log("NVGMetal: device rebuilt after a loss (generation %u, %zu memories, %zu buffers)", d->generation, nm, d->nbufs);
    if (moved && d->cpu_rebind)
        nvg_log("NVGMetal: device rebuilt, but %zu of its CPU mappings could not stay at their address: buffer contents pointers taken before the loss are stale", moved);
#endif
    return 0;
}
