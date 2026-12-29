/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_device.c, part: memory: the allocator's types, the VRAM gate with the RM's figures, the unified memory manager. Included by nvg_device.c only, in this place: it shares that file's static helpers. */
/* ---- memory -------------------------------------------------------------------------------------------------------- */
static int map_put(struct nvg_device *d, uint64_t memory, void *ptr)
{
    if (nvg_grow((void **)&d->maps, &d->capmaps, d->nmaps + 1, sizeof *d->maps)) return -1;
    d->maps[d->nmaps++] = (struct mapping){ memory, ptr };
    return 0;
}
static void *map_get(struct nvg_device *d, uint64_t memory)
{
    for (size_t i = d->nmaps; i-- > 0;) if (d->maps[i].memory == memory) return d->maps[i].ptr;
    return NULL;
}
static void map_drop(struct nvg_device *d, uint64_t memory)
{
    for (size_t i = 0; i < d->nmaps; i++)
        if (d->maps[i].memory == memory) { d->maps[i] = d->maps[--d->nmaps]; return; }
}
static int fd_dup_(struct nvg_device *d, int fd) { return d->fd_dup ? d->fd_dup(fd) : dup(fd); }
static void fd_close_(struct nvg_device *d, int fd) { if (fd >= 0) (void)(d->fd_close ? d->fd_close(fd) : close(fd)); }
static int rmem_put(struct nvg_device *d, struct rmem x)
{
    pthread_mutex_lock(&d->rmu);
    int e = nvg_grow((void **)&d->rmem, &d->caprmem, d->nrmem + 1, sizeof *d->rmem);
    if (!e) d->rmem[d->nrmem++] = x;
    pthread_mutex_unlock(&d->rmu);
    return e;
}
static VkDeviceMemory rmem_drop(struct nvg_device *d, uint64_t key)
{
    VkDeviceMemory m = (VkDeviceMemory)key;
    void *alias = NULL;
    uint64_t size = 0;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem; i++)
        if (d->rmem[i].key == key) {
            m = d->rmem[i].cur;
            if (d->rmem[i].alias) { alias = d->rmem[i].map; size = d->rmem[i].size; }
            fd_close_(d, d->rmem[i].fd);
            d->rmem[i] = d->rmem[--d->nrmem];
            break;
        }
    pthread_mutex_unlock(&d->rmu);
    /* the alias a rebuild left at the app's old address ends before the mapping it shows (nvg_api.h cpu_unbind) */
    if (alias && d->cpu_unbind) (void)d->cpu_unbind((uint64_t)(uintptr_t)alias, size);
    return m;
}
/* key names a memory of the table. By its key only: a key is the handle the memory had when it was made, and after a
 * rebuild the driver gives those values out again (RTX 5050, reinicio34: a memory of the new device with the handle value
 * an IOSurface import had on the old one), so a handle is never looked for among the keys nor a key among the handles. */
static int rmem_has(struct nvg_device *d, uint64_t key)
{
    int found = 0;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem && !found; i++) found = d->rmem[i].key == key;
    pthread_mutex_unlock(&d->rmu);
    return found;
}
int nvg_dev_memory_rebuildable(struct nvg_device *d, uint64_t key) { return d->recover && rmem_has(d, key); }
int nvg_dev_memory_live(struct nvg_device *d, uint64_t value)
{
    int found = 0;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem && !found; i++) found = (uint64_t)d->rmem[i].cur == value;
    pthread_mutex_unlock(&d->rmu);
    return found;
}
VkDeviceMemory nvg_dev_memory(struct nvg_device *d, uint64_t key)
{
    if (!d->generation) return (VkDeviceMemory)key;
    VkDeviceMemory m = VK_NULL_HANDLE;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem; i++) if (d->rmem[i].key == key) { m = d->rmem[i].cur; break; }
    pthread_mutex_unlock(&d->rmu);
    return m ? m : (VkDeviceMemory)key;   /* not the allocator's (a package's own memory): its own handle */
}
static int host_visible(const struct nvg_device *d, uint32_t type)
{
    return (d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
}
/* K1 24H241 18:03: WindowServer's allocations of 16.5 MB and up answered -2 without a call to the RM (8 MB ones and the
 * 64 MB blocks of startup did not). Which sizes of this type the driver takes now, and whether the device address flag
 * matters: each is freed at once. At the first refusal and, for the comparison, when the device is made. */
static void size_probe(struct nvg_device *d, uint32_t type, const char *when)
{
    static const uint32_t mib[] = { 8, 16, 18, 32, 64, 96 };
    char line[200] = "";
    size_t at = 0;
    for (uint32_t i = 0; i < sizeof mib / sizeof *mib && at < sizeof line; i++) {
        for (int plain = 0; plain < 2 && at < sizeof line; plain++) {
            VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
            VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, plain ? NULL : &fl, (uint64_t)mib[i] << 20, type };
            VkDeviceMemory m = VK_NULL_HANDLE;
            const VkResult r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m);
            if (!r) d->vk.FreeMemory(d->dev, m, NULL);
            at += (size_t)snprintf(line + at, sizeof line - at, " %u%s:%d", mib[i], plain ? "p" : "", r);
        }
    }
    fprintf(stderr, "nvg: sizes of type %u %s (MiB, p: no device address):%s\n", type, when, line);
#ifdef __APPLE__
    nvg_log("NVGMetal: sizes of type %u %s (MiB, p: no device address):%s", type, when, line);
#endif
}
/* K1 24H241 (16:03-16:47): a 63 MiB buffer and a 4K RGBA16F image were refused with no refusal of the facade. Say what
 * the driver answered, what it believes is free, and the facade's last calls (the first 8 refusals). */
static void block_refused(struct nvg_device *d, uint32_t type, uint64_t size, VkResult r)
{
    static atomic_int said;
    if (atomic_fetch_add(&said, 1) >= 8) return;
    char heaps[200] = "no budget query";
    PFN_vkGetPhysicalDeviceMemoryProperties2 q =
        (PFN_vkGetPhysicalDeviceMemoryProperties2)d->gipa(d->instance, "vkGetPhysicalDeviceMemoryProperties2");
    if (q) {
        VkPhysicalDeviceMemoryBudgetPropertiesEXT b = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
        VkPhysicalDeviceMemoryProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &b };
        q(d->phys, &p2);
        size_t at = 0;
        for (uint32_t i = 0; i < p2.memoryProperties.memoryHeapCount && at < sizeof heaps; i++)
            at += (size_t)snprintf(heaps + at, sizeof heaps - at, " heap%u size %llu budget %llu used %llu;", i,
                                   (unsigned long long)p2.memoryProperties.memoryHeaps[i].size,
                                   (unsigned long long)b.heapBudget[i], (unsigned long long)b.heapUsage[i]);
    }
    static atomic_int probed;
    if (!atomic_exchange(&probed, 1)) size_probe(d, type, "after a refusal");
    nvg_facade_flush("vkAllocateMemory refused");
    fprintf(stderr, "nvg: vkAllocateMemory of %llu bytes (type %u, heap %u) answered %d;%s\n", (unsigned long long)size, type,
            type < d->mem.memoryTypeCount ? d->mem.memoryTypes[type].heapIndex : 99, r, heaps);
#ifdef __APPLE__
    nvg_log("NVGMetal: vkAllocateMemory of %llu bytes (type %u, heap %u) answered %d;%s", (unsigned long long)size, type,
           type < d->mem.memoryTypeCount ? d->mem.memoryTypes[type].heapIndex : 99, r, heaps);
#endif
}
static int block_alloc_real(void *ctx, uint32_t type, uint64_t size, uint64_t *out)
{
    struct nvg_device *d = ctx;
    VkExportMemoryAllocateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, d->recover && !atomic_load(&d->recover_off) ? &ex : NULL,
                                     VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT |
                                     (d->recover == 1 ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, size, type };
    const char *tpe = getenv("NVG_TEST_PRIO");
    VkMemoryPriorityAllocateInfoEXT tpi = { VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT, &fl, tpe ? (float)atof(tpe) : 0.5f };
    if (tpe && d->caps.pageable && nvg_dev_type_device_local(d, type)) ai.pNext = &tpi;
    VkDeviceMemory m;
    VkResult r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
        /* K1 24H241 18:28: allocations of 8-66 MB answered -2 with no call to the RM and with memory to spare, right
         * after a refused import and in VTDecoder's first frame; each that was asked again after another allocation and
         * its release succeeded, the ones asked again at once did not. So: one 8 MiB round trip, then once more. */
        VkMemoryAllocateInfo prime = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, 8ull << 20, type };
        VkDeviceMemory pm = VK_NULL_HANDLE;
        if (!d->vk.AllocateMemory(d->dev, &prime, NULL, &pm)) d->vk.FreeMemory(d->dev, pm, NULL);
        r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m);
    }
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && d->recover && fl.pNext) {
        /* exportable memory (B5's OPAQUE_FD) is not oversubscribed by the driver: with it, a game that fills the card
         * (No Man's Sky, reinicio12/final45: -2 at the budget, 96 textures refused, frozen) gets refusals where plain
         * memory is paged by the driver (final42, recovery off: the same 7.7 GB, no refusal). The app working comes before
         * the rebuild: from here on this process allocates plain memory and gives up its rebuild after a loss. */
        fl.pNext = NULL;
        if (!(r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m)) && !atomic_exchange(&d->recover_off, 1)) {
            fprintf(stderr, "nvg: VRAM full for exportable memory: device rebuild (NVG_RECOVER) off for this process, plain memory from now\n");
#ifdef __APPLE__
            nvg_log("NVGMetal: VRAM full for exportable memory: device rebuild (NVG_RECOVER) off for this process, plain memory from now");
#endif
        }
    }
    /* B5: on a rebuilt device the driver may give out the handle value a memory had on the device that is gone, and
     * that value is still the name (key) of that memory, which lives on under a new handle: this one would be taken
     * for it. It is not used: it stays allocated while another is asked for, so the value cannot come again. */
    VkDeviceMemory named[8];
    unsigned nnamed = 0;
    while (!r && d->generation && rmem_has(d, (uint64_t)m)) {
        if (nnamed == 8) { d->vk.FreeMemory(d->dev, m, NULL); r = VK_ERROR_OUT_OF_DEVICE_MEMORY; break; }
        named[nnamed++] = m;
        r = d->vk.AllocateMemory(d->dev, &ai, NULL, &m);
    }
    for (unsigned i = 0; i < nnamed; i++) d->vk.FreeMemory(d->dev, named[i], NULL);
    if (nnamed) fprintf(stderr, "nvg: %u new memories had the handle value of a memory made before the rebuild: asked again (%d)\n", nnamed, r);
    if (r) { block_refused(d, type, size, r); return r; }
    if (d->recover && !fl.pNext) {   /* plain memory (recover_off): not in the rebuild's table */
        if (host_visible(d, type)) {
            void *q = NULL;
            if ((r = d->vk.MapMemory(d->dev, m, 0, VK_WHOLE_SIZE, 0, &q)) || map_put(d, (uint64_t)m, q)) {
                d->vk.FreeMemory(d->dev, m, NULL);
                return r ? r : VK_ERROR_OUT_OF_HOST_MEMORY;
            }
        }
        *out = (uint64_t)m;
        return 0;
    }
    void *p = NULL;
    if (host_visible(d, type)) {
        if ((r = d->vk.MapMemory(d->dev, m, 0, VK_WHOLE_SIZE, 0, &p)) || map_put(d, (uint64_t)m, p)) {
            d->vk.FreeMemory(d->dev, m, NULL);
            return r ? r : VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    if (d->recover) {
        VkDeviceMemoryOpaqueCaptureAddressInfo ci = { VK_STRUCTURE_TYPE_DEVICE_MEMORY_OPAQUE_CAPTURE_ADDRESS_INFO, NULL, m };
        const uint64_t cap = d->recover == 1 && d->mem_capture ? d->mem_capture(d->dev, &ci) : 0;
        if (rmem_put(d, (struct rmem){ (uint64_t)m, m, type, size, p, cap, -1, 0 })) {
            if (p) map_drop(d, (uint64_t)m);
            d->vk.FreeMemory(d->dev, m, NULL);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    *out = (uint64_t)m;
    return 0;
}
/* PRUEBA (rama claude/vram-prio, no es para nvga): NVG_TEST_PRIO=<0..1> da esa prioridad a toda asignación device-local
 * desde que nace; nvg_test_set_priority cambia la de las ya hechas. */
static struct { pthread_mutex_t mu; uint64_t m[512]; unsigned n; } tp = { .mu = PTHREAD_MUTEX_INITIALIZER };
unsigned nvg_test_set_priority(struct nvg_device *d, float p)
{
    unsigned done = 0;
    if (!d->caps.pageable) return 0;
    PFN_vkSetDeviceMemoryPriorityEXT f = (PFN_vkSetDeviceMemoryPriorityEXT)d->gdpa(d->dev, "vkSetDeviceMemoryPriorityEXT");
    if (!f) return 0;
    pthread_mutex_lock(&tp.mu);
    for (unsigned i = 0; i < tp.n; i++) { f(d->dev, nvg_dev_memory(d, tp.m[i]), p); done++; }
    pthread_mutex_unlock(&tp.mu);
    return done;
}
static void tp_del(uint64_t m)
{
    pthread_mutex_lock(&tp.mu);
    for (unsigned i = 0; i < tp.n; i++) if (tp.m[i] == m) { tp.m[i] = tp.m[--tp.n]; break; }
    pthread_mutex_unlock(&tp.mu);
}
static int block_alloc(void *ctx, uint32_t type, uint64_t size, uint64_t *out)
{
    const int r = block_alloc_real(ctx, type, size, out);
    if (!r && nvg_dev_type_device_local(ctx, type)) {
        pthread_mutex_lock(&tp.mu);
        if (tp.n < 512) tp.m[tp.n++] = *out;
        pthread_mutex_unlock(&tp.mu);
    }
    return r;
}
static void block_free(void *ctx, uint32_t type, uint64_t h)
{
    struct nvg_device *d = ctx;
    (void)type;
    tp_del(h);
    map_drop(d, h);
    d->vk.FreeMemory(d->dev, d->recover ? rmem_drop(d, h) : (VkDeviceMemory)h, NULL);   /* unmaps */
}
/* the lowest-numbered type in bits with all of want; prefer one that also has pref */
int nvg_dev_pick_type(const struct nvg_device *d, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags pref,
                     VkMemoryPropertyFlags avoid)
{
    int best = -1, score = -1;
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++) {
        VkMemoryPropertyFlags f = d->mem.memoryTypes[i].propertyFlags;
        if (!(bits >> i & 1) || (f & want) != want) continue;
        int s = ((f & pref) == pref ? 2 : 0) + (!(f & avoid) ? 1 : 0);
        if (s > score) { best = (int)i; score = s; }
    }
    return best;
}

/* The soft VRAM gate (nvg_vramgate.h). The driver's own figures for the heap of `type`: budget and usage. 0 when the
 * extension is off or the answer is empty (then nothing is gated and the RM decides, as before). */
static int heap_budget(struct nvg_device *d, uint32_t type, uint64_t *budget, uint64_t *usage)
{
    PFN_vkGetPhysicalDeviceMemoryProperties2 q;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b;
    VkPhysicalDeviceMemoryProperties2 p2;
    uint32_t h;
    memset(&b, 0, sizeof b); memset(&p2, 0, sizeof p2);
    b.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2; p2.pNext = &b;
    *budget = *usage = 0;
    if (!d->caps.memory_budget || type >= d->mem.memoryTypeCount) return 0;
    q = (PFN_vkGetPhysicalDeviceMemoryProperties2)d->gipa(d->instance, "vkGetPhysicalDeviceMemoryProperties2");
    if (!q) return 0;
    q(d->phys, &p2);
    h = d->mem.memoryTypes[type].heapIndex;
    if (h >= VK_MAX_MEMORY_HEAPS) return 0;
    *budget = b.heapBudget[h]; *usage = b.heapUsage[h];
    return *budget != 0;
}

/* The RM's VRAM figures for the card. Source: NVGAccelerator's PerformanceStatistics, vramUsedBytes and vramFreeBytes,
 * which the kext reads from the RM (NV2080_CTRL_CMD_FB_GET_INFO_V2, heap size and heap free) every 250 ms
 * (kernel/accel/kext/nvga_fam_perf_core.h); the same keys nvg-smi --ioreg prints. Read at most every 250 ms here too.
 * 0 when not known (no NVGA, no keys yet, not macOS): then the budget alone decides, as before. */
static int rm_vram_read(uint64_t *total, uint64_t *free_b)
{
#ifdef __APPLE__
    int ok = 0;
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    if (!s) return 0;
    CFTypeRef p = IORegistryEntryCreateCFProperty(s, CFSTR("PerformanceStatistics"), kCFAllocatorDefault, 0);
    IOObjectRelease(s);
    if (p && CFGetTypeID(p) == CFDictionaryGetTypeID()) {
        CFTypeRef u = CFDictionaryGetValue((CFDictionaryRef)p, CFSTR("vramUsedBytes"));
        CFTypeRef f = CFDictionaryGetValue((CFDictionaryRef)p, CFSTR("vramFreeBytes"));
        int64_t uv = 0, fv = 0;
        if (u && f && CFGetTypeID(u) == CFNumberGetTypeID() && CFGetTypeID(f) == CFNumberGetTypeID() &&
            CFNumberGetValue((CFNumberRef)u, kCFNumberSInt64Type, &uv) && CFNumberGetValue((CFNumberRef)f, kCFNumberSInt64Type, &fv) &&
            uv >= 0 && fv >= 0 && uv + fv > 0) {
            *total = (uint64_t)uv + (uint64_t)fv; *free_b = (uint64_t)fv; ok = 1;
        }
    }
    if (p) CFRelease(p);
    return ok;
#else
    (void)total; (void)free_b;
    return 0;
#endif
}

/* the RM's total and free (0, 0 when not known); `fresh` forces a read (after a refusal) */
static void nvg_dev_rm_vram(struct nvg_device *d, uint64_t *total, uint64_t *free_b, int fresh)
{
    const uint64_t now = mono_ms();
    pthread_mutex_lock(&d->mu);
    const int due = fresh || !d->rm_ms || now - d->rm_ms >= 250;
    if (due) d->rm_ms = now;
    pthread_mutex_unlock(&d->mu);
    if (due) {
        uint64_t t = 0, f = 0;
        if (!rm_vram_read(&t, &f)) t = f = 0;
        pthread_mutex_lock(&d->mu);
        d->rm_total = t; d->rm_free = f;
        pthread_mutex_unlock(&d->mu);
    }
    pthread_mutex_lock(&d->mu);
    *total = d->rm_total; *free_b = d->rm_free;
    pthread_mutex_unlock(&d->mu);
}

static uint64_t type_heap_size(const struct nvg_device *d, uint32_t type)
{
    if (type >= d->mem.memoryTypeCount) return 0;
    const uint32_t h = d->mem.memoryTypes[type].heapIndex;
    return h < d->mem.memoryHeapCount ? d->mem.memoryHeaps[h].size : 0;
}

uint32_t nvg_dev_make_room(struct nvg_device *d)
{
    uint32_t n = 0;
    uint64_t t, f;
    nvg_device_collect(d);
    if (d->alloc) {
        pthread_mutex_lock(&d->mu);
        n = nvg_alloc_trim(d->alloc);
        pthread_mutex_unlock(&d->mu);
    }
    nvg_dev_rm_vram(d, &t, &f, 1);
    return n;
}

/* 1 when an allocation of `size` in a device-local type should go to system memory instead. First the dead memory is
 * collected (releases wait for their commit), then the figures are read again; who is gated is nvg_vg_enabled
 * (NVG_VRAM_GATE) and NVG_VRAM_HEADROOM_MB sets the headroom. */
int nvg_dev_vram_gate(struct nvg_device *d, uint32_t type, uint64_t size)
{
    uint64_t budget, usage, head;
    const char *h = getenv("NVG_VRAM_HEADROOM_MB");
    const uint64_t head_mb = h ? (uint64_t)strtoull(h, NULL, 10) : 0;
    if (!nvg_vg_enabled(getenv("NVG_VRAM_GATE"), d->ws) || !nvg_dev_type_device_local(d, type) || size < NVG_VG_MIN_GATED) return 0;
    if (!heap_budget(d, type, &budget, &usage)) return 0;
    uint64_t rm_total, rm_free;
    const uint64_t heap = type_heap_size(d, type);
    nvg_dev_rm_vram(d, &rm_total, &rm_free, 0);
    head = nvg_vg_headroom(budget, head_mb);
    if (!nvg_vg_should_spill_rm(size, budget, usage, heap, rm_total, rm_free, head, head_mb != 0)) return 0;
    nvg_device_collect(d);
    if (!heap_budget(d, type, &budget, &usage)) return 0;
    return nvg_vg_should_spill_rm(size, budget, usage, heap, rm_total, rm_free, head, head_mb != 0);
}

int nvg_dev_type_device_local(const struct nvg_device *d, uint32_t type)
{
    return type < d->mem.memoryTypeCount && (d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0;
}

/* A hint to the driver's own pager: which dedicated device-local allocation to keep resident longest (0..1, the default
 * is 0.5). Only where the driver pages (caps.pageable); otherwise nothing happens. */
void nvg_dev_memory_priority(struct nvg_device *d, const struct nvg_allocation *al, float priority)
{
    if (!d->caps.pageable || !al->dedicated || !al->memory || !nvg_dev_type_device_local(d, al->memory_type)) return;
    if (!d->set_priority)
        d->set_priority = (PFN_vkSetDeviceMemoryPriorityEXT)d->gdpa(d->dev, "vkSetDeviceMemoryPriorityEXT");
    if (d->set_priority) d->set_priority(d->dev, nvg_dev_memory(d, al->memory), priority);
}

/* ---- the unified memory manager (nvg_memmgr.h): what the driver says is free decides, not a fixed share ------------------ */
static int first_device_local_type(const struct nvg_device *d, uint32_t *type)
{
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if (nvg_dev_type_device_local(d, i)) { *type = i; return 1; }
    return 0;
}
/* recommendedMaxWorkingSetSize: the device-local budget the driver gives this process now, as it is (NVG_WS_RESERVE_MB,
 * the one override, in MiB, holds some back). Read each time it is asked, so it follows the other
 * processes on the card. */
uint64_t nvg_device_working_set(struct nvg_device *d)
{
    uint32_t type;
    uint64_t budget = 0, usage = 0, heap = d->caps.device_local_bytes;
    const char *e = getenv("NVG_WS_RESERVE_MB");
    if (first_device_local_type(d, &type)) {
        heap = d->mem.memoryHeaps[d->mem.memoryTypes[type].heapIndex].size;
        (void)heap_budget(d, type, &budget, &usage);
    }
    uint64_t rm_total, rm_free;
    nvg_dev_rm_vram(d, &rm_total, &rm_free, 0);
    return nvg_mm_working_set_rm(heap, budget, rm_total, e && *e, e && *e ? (uint64_t)atoll(e) : 0);
}
/* the allocator's pool of empty blocks follows the room on the card; at most every 100 ms */
static void pool_tune(struct nvg_device *d)
{
    if (!d->alloc) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const uint64_t now = (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
    pthread_mutex_lock(&d->mu);
    const int due = now - d->pool_ms >= 100;
    if (due) d->pool_ms = now;
    pthread_mutex_unlock(&d->mu);
    if (!due) return;
    uint32_t type, n = NVG_MM_POOL_BLOCKS;
    uint64_t budget = 0, usage = 0;
    if (first_device_local_type(d, &type) && heap_budget(d, type, &budget, &usage)) n = nvg_mm_pool_target(budget, usage, NVG_ALLOC_BLOCK);
    pthread_mutex_lock(&d->mu);
    nvg_alloc_set_pool(d->alloc, n);
    pthread_mutex_unlock(&d->mu);
}
