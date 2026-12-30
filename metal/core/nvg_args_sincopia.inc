/* nvg_args_sincopia.inc: trozo de nvg_args.c, que lo incluye; no se compila solo. */
/* ==== no-copy buffers ================================================================================================ */
/* B5: the core's own second mapping of a no-copy buffer's pages, kept from the day the buffer is made. An import names
 * its pages by their address, and that address is the app's to give away: SkyLight lets go of the memory of its stand-in
 * buffers while the buffer object still lives. The lost device's import held the pages themselves; a rebuilt device
 * asked for the same address finds whatever is there now (reinicio30, 25-dic: a mapping of the facade, so the import was
 * refused and the whole rebuild with it). The second mapping shares the same pages, never a copy, and is this core's
 * until the buffer goes: a rebuilt device imports from it exactly what the lost one had. NULL where the host cannot
 * share the range or places it off the import's alignment: the rebuild then imports from the app's address. */
#ifdef __APPLE__
static void *nocopy_keep(void *p, uint64_t length, uint64_t al)
{
    mach_vm_address_t at = 0;
    vm_prot_t cur = 0, max = 0;
    if (mach_vm_remap(mach_task_self(), &at, length, al - 1, VM_FLAGS_ANYWHERE, mach_task_self(), (mach_vm_address_t)(uintptr_t)p,
                      FALSE, &cur, &max, VM_INHERIT_NONE) != KERN_SUCCESS) return NULL;
    if (!(cur & VM_PROT_READ) || !(cur & VM_PROT_WRITE) || (at % al)) { (void)mach_vm_deallocate(mach_task_self(), at, length); return NULL; }
    return (void *)(uintptr_t)at;
}
static void nocopy_unkeep(void *k, uint64_t length)
{
    if (k) (void)mach_vm_deallocate(mach_task_self(), (mach_vm_address_t)(uintptr_t)k, length);
}
#else
static void *nocopy_keep(void *p, uint64_t length, uint64_t al)
{
    void *k = mremap(p, 0, (size_t)length, MREMAP_MAYMOVE);   /* a second mapping: of shared pages only (private ones: EINVAL) */
    if (k == MAP_FAILED) return NULL;
    if ((uintptr_t)k % al) { (void)munmap(k, (size_t)length); return NULL; }
    return k;
}
static void nocopy_unkeep(void *k, uint64_t length) { if (k) (void)munmap(k, (size_t)length); }
#endif
static void nocopy_unlist(struct args_dev *a, struct nvg_nocopy *n)
{
    pthread_mutex_lock(&a->nmu);
    if (n->link) { *n->link = n->next; if (n->next) n->next->link = n->link; n->link = NULL; n->next = NULL; }
    pthread_mutex_unlock(&a->nmu);
}

static void nocopy_free(struct nvg_device *d, void *arg)
{
    struct nvg_nocopy *n = arg;
    d->vk.FreeMemory(d->dev, n->memory, NULL);
    nocopy_unkeep(n->keep, n->length);
    if (n->done) n->done(n->ctx);   /* the app's deallocator: its pages are no longer the GPU's */
    free(n);
}
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *), void *ctx)
{
    NVG_GATE(d);   /* B5: not while a rebuild is making the imports again */
    if (b) nvg_buffer_destroy(d, b);   /* foreign: its release leaves the imported memory alone */
    if (!nc) { if (done) done(ctx); return; }
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (a && !nc->internal) atomic_fetch_sub(&a->nocopy_live, 1);
    if (a) nocopy_unlist(a, nc);
    nc->done = done; nc->ctx = ctx;
    /* after the buffer's own release (queued first, same completion), once the GPU is done with the pages */
    if (nvg_dev_defer_fn(d, nocopy_free, nc)) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        nvg_device_collect(d);
        nocopy_free(d, nc);
    }
}

uint64_t nvg_args_nocopy_capture(const struct nvg_nocopy *nc) { return nc ? nc->mem_capture : 0; }
/* B5: a no-copy buffer the core's packages own and drop on a rebuild (present's CPU route): it does not hold it back */
void nvg_args_nocopy_internal(struct nvg_device *d, struct nvg_nocopy *nc)
{
    NVG_GATE(d);
    struct args_dev *a = nvg_dev_ext(d, NVG_EXT_ARGS, NULL, NULL);
    if (!nc || nc->internal) return;
    nc->internal = 1;
    if (a) { atomic_fetch_sub(&a->nocopy_live, 1); nocopy_unlist(a, nc); }
    nocopy_unkeep(nc->keep, nc->length); nc->keep = NULL;   /* its owner imports the pages again from where they are then */
}
/* The import of the pages at p and a buffer bound to it. replay: with capture replay (B5), so that a rebuilt device can
 * make both again at the same GPU address: there m_capture and b_capture are the addresses the first ones answered, 0 for
 * the first ones. On failure nothing is left and why says where. */
static VkResult nocopy_make(struct nvg_device *d, struct args_dev *a, void *p, uint64_t length, int replay, uint64_t m_capture,
                            uint64_t b_capture, VkBuffer *buffer, VkDeviceMemory *memory, uint32_t *type_out, char *why, size_t why_len)
{
    *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
    VkMemoryHostPointerPropertiesEXT hp = { VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT, NULL, 0 };
    VkResult r = a->GetMemoryHostPointerProperties(d->dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p, &hp);
    if (r || !hp.memoryTypeBits) { nvg_say(why, why_len, "the driver cannot import this pointer (%d)", r); return r ? r : -1; }
    /* the buffer must name the handle type it will be bound to (VUID-vkBindBufferMemory-memory-02985): that is why
     * this is not nvg_buffer_create_on_memory */
    VkBufferOpaqueCaptureAddressCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO, NULL, b_capture };
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, replay && b_capture ? &bc : NULL,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, replay ? VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0, length,
                              VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                              VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, buffer))) { *buffer = VK_NULL_HANDLE; nvg_say(why, why_len, "vkCreateBuffer: %d", r); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, *buffer, &mr);
    uint32_t candidates = mr.memoryTypeBits & hp.memoryTypeBits;
    const VkMemoryPropertyFlags required = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    int type = nvg_dev_pick_type(d, candidates, required, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
    if (type < 0 || mr.size > length || (mr.alignment && (uintptr_t)p % mr.alignment)) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); *buffer = VK_NULL_HANDLE;
        nvg_say(why, why_len, "no coherent memory type can hold this buffer over the imported pages");
        return -1;
    }
    VkImportMemoryHostPointerInfoEXT im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, NULL,
                                           VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p };
    VkMemoryOpaqueCaptureAddressAllocateInfo mc = { VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO, &im, m_capture };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, replay && m_capture ? (void *)&mc : (void *)&im,
                                     VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT | (replay ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, length, (uint32_t)type };
    /* A compatible memory type can reject an import with OUT_OF_DEVICE_MEMORY
     * even when another compatible coherent type can import the same pages.
     * Retry only that error, never broaden the memory type or pointer contract. */
    uint32_t tried = 0;
    for (;;) {
        ai.memoryTypeIndex = (uint32_t)type;
        tried |= UINT32_C(1) << (unsigned)type;
        r = d->vk.AllocateMemory(d->dev, &ai, NULL, memory);
        if (r != VK_ERROR_OUT_OF_DEVICE_MEMORY) break;
        int next = nvg_dev_pick_type(d, candidates & ~tried, required, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0);
        if (next < 0) break;
        type = next;
    }
    if (r) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
        nvg_say(why, why_len, "importing the pages: %d (host mask 0x%x, buffer mask 0x%x, tried 0x%x, bytes %llu)",
                r, hp.memoryTypeBits, mr.memoryTypeBits, tried, (unsigned long long)length);
        return r;
    }
    if ((r = d->vk.BindBufferMemory(d->dev, *buffer, *memory, 0))) {
        d->vk.DestroyBuffer(d->dev, *buffer, NULL); d->vk.FreeMemory(d->dev, *memory, NULL);
        *buffer = VK_NULL_HANDLE; *memory = VK_NULL_HANDLE;
        nvg_say(why, why_len, "vkBindBufferMemory: %d", r); return r;
    }
    *type_out = (uint32_t)type;
    return 0;
}
/* with capture replay when the device rebuilds at the same addresses and the driver takes it for an import of host
 * pages; else plain as before (*replayed 0). m_capture and b_capture: see nocopy_make. */
static VkResult nocopy_make_any(struct nvg_device *d, struct args_dev *a, void *p, uint64_t length, uint64_t m_capture, uint64_t b_capture,
                                int want_replay, VkBuffer *buffer, VkDeviceMemory *memory, uint32_t *type, int *replayed, char *why, size_t why_len)
{
    VkResult r = -1;
    *replayed = 0;
    if (want_replay && !(r = nocopy_make(d, a, p, length, 1, m_capture, b_capture, buffer, memory, type, why, why_len))) { *replayed = 1; return 0; }
    r = nocopy_make(d, a, p, length, 0, 0, 0, buffer, memory, type, why, why_len);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && want_replay) {
        /* right after an import the driver refused, an allocation can be answered -2 with memory to spare (block_alloc,
         * nvg_device_mem.inc): one round trip of plain memory, then once more */
        VkMemoryAllocateInfo prime = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, 8ull << 20, d->type_shared };
        VkDeviceMemory pm = VK_NULL_HANDLE;
        if (!d->vk.AllocateMemory(d->dev, &prime, NULL, &pm)) d->vk.FreeMemory(d->dev, pm, NULL);
        r = nocopy_make(d, a, p, length, 0, 0, 0, buffer, memory, type, why, why_len);
    }
    return r;
}
static uint64_t nocopy_mem_capture(struct nvg_device *d, VkDeviceMemory m)
{
    VkDeviceMemoryOpaqueCaptureAddressInfo ci = { VK_STRUCTURE_TYPE_DEVICE_MEMORY_OPAQUE_CAPTURE_ADDRESS_INFO, NULL, m };
    return d->mem_capture ? d->mem_capture(d->dev, &ci) : 0;
}
static uint64_t nocopy_buf_capture(struct nvg_device *d, VkBuffer b)
{
    VkBufferDeviceAddressInfo bi = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b };
    return d->buf_capture ? d->buf_capture(d->dev, &bi) : 0;
}
int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, struct nvg_buffer **out, struct nvg_nocopy **nc,
                           char *why, size_t why_len)
{
    NVG_GATE(d);   /* B5: not while a rebuild is making the imports again */
    *out = NULL; *nc = NULL;
    const struct nvg_device_caps *c = &d->caps;
    struct args_dev *a = dev_state(d);
    if (!a) { nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (!c->external_memory_host || !a->GetMemoryHostPointerProperties || !c->host_pointer_alignment) {
        nvg_say(why, why_len, "the device cannot import host memory (VK_EXT_external_memory_host)"); return -1;
    }
    uint64_t al = c->host_pointer_alignment;
    if (!p || !length || length - 1 > UINTPTR_MAX - (uintptr_t)p || ((uintptr_t)p % al) || (length % al)) {
        /* C-006: where the pointer falls in its page and what the length leaves over, so the log says which is off */
        nvg_say(why, why_len, "pointer %p and length %llu must be multiples of %llu bytes (a page): the pointer is %llu byte(s) "
                "into its page, the length %llu byte(s) past a page", p, (unsigned long long)length, (unsigned long long)al,
                (unsigned long long)((uintptr_t)p % al), (unsigned long long)(length % al));
        return -1;
    }
    struct nvg_nocopy *n = calloc(1, sizeof *n);
    struct nvg_buffer *b = calloc(1, sizeof *b);   /* freed by the device's buffer release (foreign) */
    if (!n || !b) { free(n); free(b); nvg_say(why, why_len, "out of memory"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    /* B5: with capture replay where a rebuilt device keeps its GPU addresses. A driver that refuses it for host pages
     * is asked once: every import after that one is plain, as all of them were before. */
    pthread_mutex_lock(&a->nmu);
    const int want = d->recover == 1 && d->mem_capture && d->buf_capture && a->nocopy_replay;
    pthread_mutex_unlock(&a->nmu);
    uint32_t type = 0;
    int replayed = 0;
    VkResult r = nocopy_make_any(d, a, p, length, 0, 0, want, &b->buffer, &n->memory, &type, &replayed, why, why_len);
    if (r) { free(n); free(b); return r; }
    if (replayed) {
        n->mem_capture = nocopy_mem_capture(d, n->memory);
        b->capture = nocopy_buf_capture(d, b->buffer);
    }
    if (want && !n->mem_capture && !b->capture) {
        pthread_mutex_lock(&a->nmu);
        if (a->nocopy_replay) {
            a->nocopy_replay = 0;
            fprintf(stderr, "nvg: the driver %s capture replay for an import of host pages: no-copy buffers are imported plain\n",
                    replayed ? "answers no capture address with" : "refused");
        }
        pthread_mutex_unlock(&a->nmu);
    }
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &bai);
    b->contents = p;
    b->length = length;
    b->storage = NVG_STORAGE_SHARED;
    b->foreign = NVG_BUF_IMPORT;
    b->al.memory = (uint64_t)n->memory; b->al.offset = 0; b->al.size = length; b->al.memory_type = type;
    if ((r = nvg_dev_buffer_register(d, b))) {   /* on failure it destroyed the VkBuffer and freed b */
        d->vk.FreeMemory(d->dev, n->memory, NULL); free(n);
        nvg_say(why, why_len, "out of resource ids");
        return r;
    }
    n->b = b; n->p = p; n->length = length;
    if (d->recover) n->keep = nocopy_keep(p, length, al);   /* only a device that rebuilds imports twice */
    pthread_mutex_lock(&a->nmu);
    n->next = a->nocopies; n->link = &a->nocopies;
    if (n->next) n->next->link = &n->next;
    a->nocopies = n;
    pthread_mutex_unlock(&a->nmu);
    *out = b; *nc = n;
    atomic_fetch_add(&a->nocopy_live, 1);
    nvg_say(why, why_len, "ok");
    return 0;
}
/* ---- B5: the app's no-copy buffers on a rebuilt device ---------------------------------------------------------------- *
 * The pages are the app's: only their import and the buffer over it belonged to the lost device.
 * detach frees each import (the core destroys the buffers with its own); attach imports the same pages (through the
 * core's own mapping of them, nocopy_keep: the app's address is only where they were) and makes the
 * buffer again, at the same GPU address when both were made with capture replay; finish has the textures package make
 * again the images that were bound to an import (newTextureWithBytesNoCopy, a texture over a no-copy buffer).
 * Without capture replay the buffer answers a new address: nothing the device keeps names the old one (bindings are
 * written per command buffer), so that is only wrong for an address somebody else kept (address_named), which rb_can
 * refuses beforehand. */
static void nocopy_detach(struct nvg_device *d, struct args_dev *a)
{
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n; n = n->next) {
        d->vk.FreeMemory(d->dev, n->memory, NULL);
        n->old = (uint64_t)n->memory; n->memory = VK_NULL_HANDLE;
    }
    pthread_mutex_unlock(&a->nmu);
}
static int nocopy_attach(struct nvg_device *d, struct args_dev *a)
{
    unsigned made = 0, moved = 0, kept = 0;
    int bad = 0;
    char why[200];
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n && !bad; n = n->next) {
        struct nvg_buffer *b = n->b;
        const int want = d->recover == 1 && (n->mem_capture || b->capture);
        uint32_t type = 0;
        int replayed = 0;
        VkBuffer nb; VkDeviceMemory nm;
        /* from the core's own mapping of the pages (nocopy_keep): the app's address may hold something else by now */
        void *from = n->keep ? n->keep : n->p;
        VkResult r = nocopy_make_any(d, a, from, n->length, n->mem_capture, b->capture, want, &nb, &nm, &type, &replayed, why, sizeof why);
        if (r && from != n->p)
            r = nocopy_make_any(d, a, from = n->p, n->length, n->mem_capture, b->capture, want, &nb, &nm, &type, &replayed, why, sizeof why);
        if (r) {
            fprintf(stderr, "nvg: rebuild: a no-copy buffer of %llu bytes was not imported again: %s\n", (unsigned long long)n->length, why);
            bad = 1; break;
        }
        if (from != n->p) kept++;
        VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, nb };
        const VkDeviceAddress at = d->vk.GetBufferDeviceAddress(d->dev, &bai);
        if (at != b->address) {
            moved++;
            if (d->recover == 1 && b->address_named) {
                fprintf(stderr, "nvg: rebuild: a no-copy buffer whose GPU address the app holds moved (0x%llx, was 0x%llx)\n",
                        (unsigned long long)at, (unsigned long long)b->address);
                bad = 1;
            }
        }
        /* what the next rebuild replays: this import's own answers (the same ones when the address was kept) */
        n->mem_capture = replayed ? nocopy_mem_capture(d, nm) : 0;
        b->capture = replayed ? nocopy_buf_capture(d, nb) : 0;
        n->memory = nm;
        b->buffer = nb; b->address = at;
        b->al.memory = (uint64_t)nm; b->al.memory_type = type;
        made++;
    }
    pthread_mutex_unlock(&a->nmu);
    if (made || bad)
        fprintf(stderr, "nvg: rebuild: %u no-copy buffers imported again (%u from the core's own mapping of their pages), %u at a new "
                "GPU address%s\n", made, kept, moved, bad ? " (failed)" : "");
    return bad ? -1 : 0;
}
int nvg_tex_rebind_memory(struct nvg_device *d, uint64_t was, VkDeviceMemory memory) __attribute__((weak));
static int rb_finish(struct nvg_device *d, void *p)
{
    struct args_dev *a = p;
    int bad = 0;
    pthread_mutex_lock(&a->nmu);
    for (struct nvg_nocopy *n = a->nocopies; n && !bad; n = n->next)
        if (n->old && nvg_tex_rebind_memory) { bad = nvg_tex_rebind_memory(d, n->old, n->memory) != 0; n->old = 0; }
    pthread_mutex_unlock(&a->nmu);
    return bad ? -1 : 0;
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

int nvg_reflect_arg_pointer(const struct nvg_reflect_arg *a, struct nvg_reflect_pointer *out)
{
    if (!a || !out || a->kind != NVG_ARG_BUFFER) return -1;
    out->element_type = a->data_type ? a->data_type : (a->indirect || a->nmembers) ? (uint32_t)NVG_DT_STRUCT : 0;
    out->data_size = a->data_size; out->alignment = a->alignment; out->access = a->access;
    out->is_argument_buffer = a->indirect != 0;
    return 0;
}
int nvg_reflect_member_pointer(const struct nvg_reflect_member *m, struct nvg_reflect_pointer *out)
{
    if (!m || !out || m->kind != NVG_ARG_BUFFER) return -1;
    /* air.struct_type_info gives the pointee's spelling only: its size and alignment are those of that type, none when
     * it is a struct (reflection does not say whether a pointed struct is itself an argument buffer) */
    uint32_t al = 0;
    out->element_type = m->data_type ? m->data_type : m->nmembers ? (uint32_t)NVG_DT_STRUCT : 0;
    out->data_size = m->data_type ? nvg_args_type_size(m->data_type, &al) : 0;
    out->alignment = al; out->access = m->access; out->is_argument_buffer = 0;
    return 0;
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
/* C-119: the element of a metal::array of textures ("array<texture2d<half, sample>, 3>" -> "texture2d<half, sample>, 3>") */
static const char *texture_element(const char *t)
{
    if (!t) return t;
    if (!strncmp(t, "metal::", 7)) t += 7;
    if (!strncmp(t, "array<", 6)) { t += 6; while (*t == ' ') t++; if (!strncmp(t, "metal::", 7)) t += 7; }
    return t;
}
uint32_t nvg_reflect_texture_type(const char *t)
{
    t = texture_element(t);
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
uint32_t nvg_reflect_texture_data_type(const char *t)
{
    static const struct { const char *name; uint32_t type; } ct[] = {   /* MTLDataType */
        { "float", 3 }, { "half", 16 }, { "uint", 33 }, { "int", 29 }, { "ushort", 41 }, { "short", 37 } };
    t = texture_element(t);
    if (nvg_reflect_texture_type(t) == UINT32_MAX) return 0;
    const char *a = strchr(t, '<');
    if (!a) return 0;
    a++;
    while (*a == ' ') a++;
    for (unsigned i = 0; i < sizeof ct / sizeof ct[0]; i++) {
        size_t n = strlen(ct[i].name);
        if (!strncmp(a, ct[i].name, n) && (a[n] == ',' || a[n] == '>' || a[n] == ' ')) return ct[i].type;
    }
    return 0;
}
uint32_t nvg_reflect_member_array_length(const struct nvg_reflect_member *m, uint32_t *stride)
{   /* C-119: the same reading as the argument encoder's layout (a metal::array of handles: count 1, whole size) */
    if (!m) return 0;
    if (m->array) { if (stride) *stride = m->size; return m->count; }
    int handle = m->kind == NVG_ARG_BUFFER || m->kind == NVG_ARG_TEXTURE || m->kind == NVG_ARG_SAMPLER;
    if (handle && m->size > 8 && m->size % 8 == 0) { if (stride) *stride = 8; return m->size / 8; }
    return 0;
}
int nvg_reflect_texture_is_depth(const char *t) { t = texture_element(t); return t && !strncmp(t, "depth", 5) && nvg_reflect_texture_type(t) != UINT32_MAX; }
static uint32_t kind_of(const char *k)
{
    return !strcmp(k, "buffer") ? NVG_ARG_BUFFER : !strcmp(k, "threadgroup") ? NVG_ARG_THREADGROUP : !strcmp(k, "texture") ? NVG_ARG_TEXTURE
         : !strcmp(k, "sampler") ? NVG_ARG_SAMPLER : NVG_ARG_DATA;
}
static uint32_t access_of(const char *a) { return !strcmp(a, "read_write") ? NVG_BIND_READ_WRITE : !strcmp(a, "write") ? NVG_BIND_WRITE : NVG_BIND_READ; }

static void members_free(struct nvg_reflect_member *m, uint32_t n)
{
    for (uint32_t i = 0; m && i < n; i++) members_free(m[i].members, m[i].nmembers);
    free(m);
}
/* the members of a struct ("argbuf" or "members"), nested structs' too (depth bounded by the JSON parser's) */
static int members_parse(const struct jv *m, struct nvg_reflect_member **out, uint32_t *n)
{
    *out = NULL; *n = 0;
    if (!m || m->t != J_ARR || !m->n) return 0;
    if (!(*out = calloc(m->n, sizeof **out))) return -1;
    for (size_t j = 0; j < m->n; j++) {
        const struct jv *e = &m->kid[j];
        struct nvg_reflect_member *y = &(*out)[(*n)++];
        char k[24], acc[24];
        jcpy(e, "name", y->name, sizeof y->name);
        jcpy(e, "type_name", y->type_name, sizeof y->type_name);
        jcpy(e, "kind", k, sizeof k); jcpy(e, "access", acc, sizeof acc);
        y->kind = k[0] ? kind_of(k) : NVG_ARG_DATA; y->access = access_of(acc);
        y->id = jint(e, "id", -1);
        y->offset = jnum(e, "offset", 0); y->count = jnum(e, "count", 1); y->size = jnum(e, "size", 0);
        y->array = jnum(e, "array", 0);
        y->data_type = nvg_reflect_data_type(y->type_name);
        y->texture_type = nvg_reflect_texture_type(y->type_name);
        if (members_parse(jget(e, "members"), &y->members, &y->nmembers)) return -1;
    }
    return 0;
}

void nvg_reflect_free(struct nvg_reflect *r)
{
    if (!r) return;
    for (uint32_t i = 0; i < r->nargs; i++) members_free(r->args[i].members, r->args[i].nmembers);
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
            const struct jv *m = jget(a, "argbuf");   /* an argument buffer's; a plain buffer's struct is "members" */
            if (members_parse(m && m->t == J_ARR && m->n ? m : jget(a, "members"), &x->members, &x->nmembers)) {
                nvg_say(why, why_len, "out of memory"); jv_free(&root); nvg_reflect_free(out); return -1;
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
