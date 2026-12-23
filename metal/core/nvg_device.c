/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core device layer (nvg_device.h). */
#include "nvg_device_internal.h"
#include "nvg_memmgr.h"
#include "nvg_vramgate.h"
#include "nvg_facade_flush.h"
#include "nvg_game_priority.h"
#include "../../include/nvg_binding_abi.h"
/* the textures package's levels table (address-table entry 31); weak: the core's own tests link without it */
uint32_t nvg_texture_levels_gen(struct nvg_cmd *, int) __attribute__((weak));
int nvg_texture_levels_table(struct nvg_cmd *, int, uint64_t *) __attribute__((weak));
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include "../../include/nvg_log.h"
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#endif
#endif

/* types shared with the other nvg-core files: nvg_device_internal.h */

/* ---- small helpers ------------------------------------------------------------------------------------------------ */
void nvg_say(char *why, size_t n, const char *fmt, ...)
{
    if (!why || !n) return;
    va_list a; va_start(a, fmt); vsnprintf(why, n, fmt, a); va_end(a);
}
void nvg_cmd_fail(struct nvg_cmd *c, int err, const char *fmt, ...)
{
    if (c->error) return;
    c->error = err ? err : -1;
    va_list a; va_start(a, fmt); vsnprintf(c->text, sizeof c->text, fmt, a); va_end(a);
}
int nvg_grow(void **p, size_t *cap, size_t need, size_t elem)
{
    if (need <= *cap) return 0;
    size_t n = *cap ? *cap * 2 : 16;
    while (n < need) n *= 2;
    void *q = realloc(*p, n * elem);
    if (!q) return -1;
    *p = q; *cap = n;
    return 0;
}

static void buf_unlist(struct nvg_device *d, struct nvg_buffer *b);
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
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem; i++)
        if (d->rmem[i].key == key) {
            m = d->rmem[i].cur;
            fd_close_(d, d->rmem[i].fd);
            d->rmem[i] = d->rmem[--d->nrmem];
            break;
        }
    pthread_mutex_unlock(&d->rmu);
    return m;
}
static int rmem_has(struct nvg_device *d, uint64_t key)
{
    int found = 0;
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < d->nrmem && !found; i++) found = d->rmem[i].key == key || (uint64_t)d->rmem[i].cur == key;
    pthread_mutex_unlock(&d->rmu);
    return found;
}
int nvg_dev_memory_rebuildable(struct nvg_device *d, uint64_t key) { return d->recover && rmem_has(d, key); }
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
static int block_alloc(void *ctx, uint32_t type, uint64_t size, uint64_t *out)
{
    struct nvg_device *d = ctx;
    VkExportMemoryAllocateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, d->recover && !atomic_load(&d->recover_off) ? &ex : NULL,
                                     VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT |
                                     (d->recover == 1 ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, size, type };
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
        if (rmem_put(d, (struct rmem){ (uint64_t)m, m, type, size, p, cap, -1 })) {
            if (p) map_drop(d, (uint64_t)m);
            d->vk.FreeMemory(d->dev, m, NULL);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
    }
    *out = (uint64_t)m;
    return 0;
}
static void block_free(void *ctx, uint32_t type, uint64_t h)
{
    struct nvg_device *d = ctx;
    (void)type;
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

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

/* the RM's total and free (0, 0 when not known); `fresh` forces a read (after a refusal) */
static void nvg_dev_rm_vram(struct nvg_device *d, uint64_t *total, uint64_t *free_b, int fresh)
{
    const uint64_t now = now_ms();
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

/* ---- device -------------------------------------------------------------------------------------------------------- */
static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

/* audit 14-dic: A8Unorm on VK_FORMAT_A8_UNORM_KHR (render target, shader write) when the device has it. One GPU per
 * process: the last device made decides. Read by nvg_texture_fmt.c and nvg_render_fmt.c (weak references). */
static _Atomic int a8_native;
static _Atomic uint32_t a8_feats;
int nvg_texfmt_a8_native(uint32_t *features);
int nvg_texfmt_a8_native(uint32_t *features)
{
    if (features && atomic_load(&a8_native)) *features = atomic_load(&a8_feats);
    return atomic_load(&a8_native);
}
#define IPA(name) (d->vk.name = (PFN_vk##name)info->gipa(d->instance, "vk" #name))
#define DPA(name) (d->vk.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))
#define QPA(name) (d->qf.name = (PFN_vk##name)d->gdpa(d->dev, "vk" #name))

/* ---- idle release (nvg_memmgr.h NVG_MM_IDLE_*) ------------------------------------------------------------------------ */
static uint64_t mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}
/* one tick: the packages' parked memory first (it goes back to the allocator), then the allocator's pool if idle */
static void idle_tick(struct nvg_device *d)
{
    pthread_mutex_lock(&d->smu);
    if (d->pq && !nvg_pq_lost(d->pq)) {
        for (int i = 0; i < NVG_EXT_SLOTS; i++) {
            pthread_mutex_lock(&d->mu);
            void *p = d->ext[i];
            void (*fn)(struct nvg_device *, void *) = d->ext_idle[i];
            pthread_mutex_unlock(&d->mu);
            if (p && fn) fn(d, p);
        }
        const uint64_t now = mono_ms(), last = atomic_load_explicit(&d->mem_ms, memory_order_relaxed);
        pthread_mutex_lock(&d->mu);
        const struct nvg_alloc_stats st = nvg_alloc_stats(d->alloc);
        const uint64_t held = st.pooled_bytes + st.kept_dedicated_bytes;
        const uint32_t n = nvg_mm_idle_due(now, last, held) ? nvg_alloc_trim(d->alloc) : 0;
        pthread_mutex_unlock(&d->mu);
#ifdef __APPLE__
        if (n) nvg_log("NVGMetal: idle %llu ms: %u kept memories given back (%llu MiB)",
                       (unsigned long long)(now - last), n, (unsigned long long)(held >> 20));   /* once per idle spell */
#else
        (void)n; (void)held;
#endif
    }
    pthread_mutex_unlock(&d->smu);
}
static void *idle_main(void *arg)
{
    struct nvg_device *d = arg;
    pthread_mutex_lock(&d->imu);
    while (!d->idle_stop) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += NVG_MM_IDLE_TICK_MS / 1000;
        pthread_cond_timedwait(&d->icv, &d->imu, &ts);
        if (d->idle_stop) break;
        pthread_mutex_unlock(&d->imu);
        idle_tick(d);
        pthread_mutex_lock(&d->imu);
    }
    pthread_mutex_unlock(&d->imu);
    return NULL;
}
static void idle_start(struct nvg_device *d)
{
    const char *e = getenv("NVG_IDLE_RELEASE");
    if (e && e[0] == '0') return;
    atomic_store(&d->mem_ms, mono_ms());
    if (!pthread_create(&d->idle_thr, NULL, idle_main, d)) d->idle_started = 1;
}
static void idle_stop(struct nvg_device *d)
{
    if (!d->idle_started) return;
    pthread_mutex_lock(&d->imu);
    d->idle_stop = 1;
    pthread_cond_signal(&d->icv);
    pthread_mutex_unlock(&d->imu);
    pthread_join(d->idle_thr, NULL);
    d->idle_started = 0;
}
void nvg_dev_ext_idle(struct nvg_device *d, int slot, void (*idle)(struct nvg_device *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return;
    pthread_mutex_lock(&d->mu); d->ext_idle[slot] = idle; pthread_mutex_unlock(&d->mu);
}

/* B5: the rebuild's new device is made on the lost device's instance (set only around that nvg_device_create). The
 * instance is the facade's RM client: destroying it frees what the exported fds name (K1 16-dic rebuild_core_probe: same
 * addresses, the bytes gone), so it outlives the lost device. */
static __thread VkInstance rebuild_instance;
struct nvg_device *nvg_device_create(const struct nvg_device_info *info, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    if (!info || !info->gipa) { nvg_say(why, why_len, "no vkGetInstanceProcAddr"); return NULL; }
    struct nvg_device *d = calloc(1, sizeof *d);
    if (!d) { nvg_say(why, why_len, "out of memory"); return NULL; }
    pthread_mutex_init(&d->mu, NULL);
    pthread_mutex_init(&d->rmu, NULL);
    pthread_mutex_init(&d->smu, NULL);
    pthread_mutex_init(&d->imu, NULL);
    pthread_cond_init(&d->icv, NULL);
    d->gipa = info->gipa;
    d->info = *info;
    if (info->app) {
        size_t al = strlen(info->app) + 1;
        if (!(d->info_app = malloc(al))) { nvg_say(why, why_len, "out of memory"); goto fail; }
        memcpy(d->info_app, info->app, al);
    }
    d->info.app = d->info_app;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)info->gipa(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion EnumerateInstanceVersion =
        (PFN_vkEnumerateInstanceVersion)info->gipa(NULL, "vkEnumerateInstanceVersion");
    /* an ICD reached without a loader may not answer vkEnumerateInstanceVersion; the device's apiVersion decides */
    uint32_t iv = VK_API_VERSION_1_3;
    if (!CreateInstance || (EnumerateInstanceVersion && (EnumerateInstanceVersion(&iv) || iv < VK_API_VERSION_1_3))) {
        nvg_say(why, why_len, "the driver offers no Vulkan 1.3 instance (version 0x%x)", iv);
        goto fail;
    }
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, info->app ? info->app : "nvgmetal", 1, "nvgmetal", 1,
                              VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkResult r = VK_SUCCESS;
    if (rebuild_instance) { d->instance = rebuild_instance; d->instance_borrowed = 1; }
    else if ((r = CreateInstance(&ici, NULL, &d->instance))) { nvg_say(why, why_len, "vkCreateInstance: %d", r); d->instance = VK_NULL_HANDLE; goto fail; }
    IPA(DestroyInstance); IPA(EnumeratePhysicalDevices); IPA(GetPhysicalDeviceProperties); IPA(GetPhysicalDeviceFeatures2); IPA(GetPhysicalDeviceProperties2);
    IPA(GetPhysicalDeviceMemoryProperties); IPA(GetPhysicalDeviceQueueFamilyProperties); IPA(EnumerateDeviceExtensionProperties);
    IPA(CreateDevice); IPA(GetDeviceProcAddr);
    if (!d->vk.DestroyInstance || !d->vk.EnumeratePhysicalDevices || !d->vk.CreateDevice || !d->vk.GetDeviceProcAddr ||
        !d->vk.GetPhysicalDeviceFeatures2 || !d->vk.GetPhysicalDeviceProperties2) {
        nvg_say(why, why_len, "the driver's instance lacks a core entry point"); goto fail;
    }
    uint32_t np = 0;
    d->vk.EnumeratePhysicalDevices(d->instance, &np, NULL);
    VkPhysicalDevice pds[16];
    if (np > 16) np = 16;
    if (!np || d->vk.EnumeratePhysicalDevices(d->instance, &np, pds) < 0) { nvg_say(why, why_len, "no physical device"); goto fail; }
    for (uint32_t i = 0; i < np && !d->phys; i++) {
        VkPhysicalDeviceProperties p;
        d->vk.GetPhysicalDeviceProperties(pds[i], &p);
        if ((!info->require_vendor || p.vendorID == info->require_vendor) && p.apiVersion >= VK_API_VERSION_1_3) {
            d->phys = pds[i]; d->caps.props = p;
        }
    }
    if (!d->phys) { nvg_say(why, why_len, "no Vulkan 1.3 device of vendor 0x%04x", info->require_vendor); goto fail; }

    uint32_t ne = 0;
    d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, NULL);
    VkExtensionProperties *ext = calloc(ne ? ne : 1, sizeof *ext);
    if (!ext || d->vk.EnumerateDeviceExtensionProperties(d->phys, NULL, &ne, ext) < 0) { free(ext); nvg_say(why, why_len, "extensions"); goto fail; }
    const char *want[48]; uint32_t nw = 0;
    if ((d->caps.pipeline_binary = has_ext(ext, ne, "VK_KHR_pipeline_binary"))) want[nw++] = "VK_KHR_pipeline_binary";
    if ((d->caps.external_memory_fd = has_ext(ext, ne, "VK_KHR_external_memory_fd"))) want[nw++] = "VK_KHR_external_memory_fd";
    if (has_ext(ext, ne, "VK_KHR_external_semaphore_fd")) {
        /* only when a timeline semaphore (the only kind nvg-core makes) can be exported and imported as OPAQUE_FD:
         * some implementations have the extension for binary semaphores alone */
        PFN_vkGetPhysicalDeviceExternalSemaphoreProperties esp = (PFN_vkGetPhysicalDeviceExternalSemaphoreProperties)
            info->gipa(d->instance, "vkGetPhysicalDeviceExternalSemaphoreProperties");
        VkSemaphoreTypeCreateInfo ty = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 };
        VkPhysicalDeviceExternalSemaphoreInfo ei = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO, &ty,
                                                     VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT };
        VkExternalSemaphoreProperties ep = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES };
        if (esp) esp(d->phys, &ei, &ep);
        const VkExternalSemaphoreFeatureFlags both = VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT | VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT;
        if ((ep.externalSemaphoreFeatures & both) == both && (ep.exportFromImportedHandleTypes & VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT)) {
            d->caps.external_semaphore_fd = 1;
            want[nw++] = "VK_KHR_external_semaphore_fd";
        }
    }
    if ((d->caps.external_memory_host = has_ext(ext, ne, "VK_EXT_external_memory_host"))) want[nw++] = "VK_EXT_external_memory_host";
    if ((d->caps.drm_format_modifier = has_ext(ext, ne, "VK_EXT_image_drm_format_modifier"))) want[nw++] = "VK_EXT_image_drm_format_modifier";
    if ((d->caps.memory_budget = has_ext(ext, ne, "VK_EXT_memory_budget"))) want[nw++] = "VK_EXT_memory_budget";
    /* SEL-003: the card's SM count (MTLDevice's gpuCoreCount) is a property of VK_NV_shader_sm_builtins; reading it needs
     * the extension listed, not enabled */
    const int sm_builtins = has_ext(ext, ne, "VK_NV_shader_sm_builtins");
    if (info->ngx_exts && info->n_ngx_exts && info->n_ngx_exts <= 12) {
        /* NGX's list, all or nothing (repeats are dropped before vkCreateDevice) */
        uint32_t have = 0;
        for (uint32_t i = 0; i < info->n_ngx_exts; i++) have += info->ngx_exts[i] && has_ext(ext, ne, info->ngx_exts[i]);
        if (have == info->n_ngx_exts) {
            d->caps.ngx = 1;
            for (uint32_t i = 0; i < info->n_ngx_exts; i++) want[nw++] = info->ngx_exts[i];
        } else fprintf(stderr, "nvg: NGX asks for %u device extensions and the driver has %u: no NGX on this device\n",
                       info->n_ngx_exts, have);
    }
    /* the driver's own memory manager: with these it pages device-local allocations out to system memory by priority
     * under pressure, so nothing of ours has to (see nvg_memmgr.h) */
    /* Opt-in (NVG_PAGEABLE=1). With the two extensions on, the driver asks the RM for device-local memory with a profile
     * (flags 0xc10d, attr 0xa3000000, attr2 0x4) that the native heap layer has not been validated for and refuses
     * (errno 95); the driver then dereferences the missing object (K1 24H241 16:41: WindowServer, EXC_BAD_ACCESS at 0x43, a
     * login loop every 5 s). The native layer now admits that profile (native/rm_heap_profile.h, test_heap_profile.c) but no K1 has run
     * it since, so this stays opt-in: NVG_PAGEABLE=1 for the K1 that tries it. */
    /* K1 13-12: MetalTest with NVG_PAGEABLE=1 passes as without it and no NVG_HEAP32_*_REFUSED was logged, so the driver pages
     * by default in the apps (a user account, not WindowServer: the login loop of 24H241 16:41 was WindowServer's, and the
     * compositor keeps the memory it was validated with); NVG_PAGEABLE=1 / =0 forces it on / off anywhere. */
    const char *pg_env = getenv("NVG_PAGEABLE");
    const int pg_on = pg_env ? pg_env[0] == '1'
                    : info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"));
    const int pageable_ext = pg_on && d->caps.memory_budget &&
                             has_ext(ext, ne, "VK_EXT_memory_priority") &&
                             has_ext(ext, ne, "VK_EXT_pageable_device_local_memory");
    if (has_ext(ext, ne, "VK_KHR_calibrated_timestamps")) { d->caps.calibrated_timestamps = 1; want[nw++] = "VK_KHR_calibrated_timestamps"; }
    else if (has_ext(ext, ne, "VK_EXT_calibrated_timestamps")) { d->caps.calibrated_timestamps = 2; want[nw++] = "VK_EXT_calibrated_timestamps"; }
    int want_rt = (info->flags & NVG_DEV_RAY_TRACING) && has_ext(ext, ne, "VK_KHR_acceleration_structure") &&
                  has_ext(ext, ne, "VK_KHR_ray_query") && has_ext(ext, ne, "VK_KHR_deferred_host_operations");
    /* texture buffers (MTLTextureTypeTextureBuffer): a [[texture(n)]] reads its descriptor from set 0 (32+n, 480+n), which holds images, so the
     * bands become VK_EXT_mutable_descriptor_type bindings of {image, texel buffer}. pb47 (K1 24H241) measured the layout's resolved words
     * equal to the fixed layout's with this change (same fingerprints). K1 12-12: texture_buffer_offsets passes on the GPU, also together with
     * NVG_TESSELLATION=1, so it is the default where the driver has VK_EXT_mutable_descriptor_type; NVG_TEXEL_BUFFER=0 turns it off */
    const char *tb_env = getenv("NVG_TEXEL_BUFFER");
    const int texel_env = !(tb_env && tb_env[0] == '0');
    const int probe_mut = ((info->flags & NVG_DEV_PROBE) || texel_env) && has_ext(ext, ne, "VK_EXT_mutable_descriptor_type");
    /* ICB by GPU, phase 2 (README-icb.md): only the oracle (NVG_DEV_PROBE) turns VK_EXT_device_generated_commands on, to measure it (pb54) */
    const char *a8_env = getenv("NVG_A8_NATIVE");   /* A8Unorm on VK_FORMAT_A8_UNORM_KHR (see the feature query) */
    const int want_a8 = !(a8_env && a8_env[0] == '0') && has_ext(ext, ne, "VK_KHR_maintenance5");
    const int probe_dgc = (info->flags & NVG_DEV_PROBE) && has_ext(ext, ne, "VK_EXT_device_generated_commands") &&
                          has_ext(ext, ne, "VK_KHR_maintenance5");
    /* framebuffer fetch ([[color(n)]]) without copies (docs/ADAPTADORES.md): the attachment itself is read in a feedback loop
     * (VK_EXT_attachment_feedback_loop_layout, enabled per pipeline by VK_EXT_attachment_feedback_loop_dynamic_state) and the draws
     * are ordered by a by-region barrier inside the pass (VK_KHR_dynamic_rendering_local_read). The 620.70.06 driver has the three.
     * K1 13-12 (tools/k1_rendimiento.sh): WindowServer's 258 functions on the GPU give the same runs with it as without (205 OK, the
     * same one hang) and MetalTest the same passes, so it is the default where the driver has the three; NVG_FETCH_LOCAL=0 keeps
     * the copies (nvg_render.c fetch_prepare). Host tests (require_vendor 0) stay opt-in: NVG_FETCH_LOCAL=1. */
    const char *fl_env = getenv("NVG_FETCH_LOCAL");
    /* K1 14-dic (NVGFB 0642): Launchpad's background came out transparent instead of blurred, first K1 with this default in
     * WindowServer. ws_gpu proves runs, not pixels (audit 14-dic, docs/historico/AUDITORIA-VISUAL.md #5), and a feedback loop gives no
     * order between overlapping fragments of one draw, which Metal's fetch has: WindowServer keeps the copies until a pixel
     * comparison shows both the same; the apps keep it. NVG_FETCH_LOCAL=1 forces it on, =0 off. */
    const int fl_ws = info->app && !strcmp(info->app, "WindowServer");
    d->ws = fl_ws;
    const int fl_on = fl_env ? fl_env[0] == '1' : info->require_vendor == 0x10de && !fl_ws;
    /* PA8: fill mode and depth clip as dynamic state (the driver's VK_EXT_extended_dynamic_state3) instead of pipeline
     * variants; NVG_DYN_FILL_CLAMP=0 keeps the variants */
    const char *dfc_env = getenv("NVG_DYN_FILL_CLAMP");
    const int want_eds3 = !(dfc_env && dfc_env[0] == '0') && has_ext(ext, ne, "VK_EXT_extended_dynamic_state3");
    const int want_floop = fl_on && has_ext(ext, ne, "VK_EXT_attachment_feedback_loop_layout") &&
                           has_ext(ext, ne, "VK_EXT_attachment_feedback_loop_dynamic_state") &&
                           has_ext(ext, ne, "VK_KHR_dynamic_rendering_local_read");
    /* Metal 3 mesh pipelines ([object +] mesh + fragment) on the driver's VK_EXT_mesh_shader. The mesh stage widens the graphics
     * layout and its fingerprint (as tessellation did, pb48/pb50); mesh with resources, indirect, ICB and object functions pass on
     * the GPU (AUDITORIA-REFERENCIA M11/M40, render 250/250 with it). On by default as tessellation is: NVGMetal's own processes
     * except the compositor and system accounts (WindowServer keeps the layout it was validated on and draws no mesh);
     * NVG_MESH=0 / =1 forces it off / on anywhere. Host tests (require_vendor 0) stay opt-in. */
    const char *mesh_env = getenv("NVG_MESH");
    int mesh_on = mesh_env && mesh_env[0] == '1';
    if (!mesh_env && info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"))) mesh_on = 1;
    const int want_mesh = mesh_on && has_ext(ext, ne, "VK_EXT_mesh_shader");
    /* [[barycentric_coord]] (AIR S7): the driver's VK_KHR_fragment_shader_barycentric, enabled where it is offered */
    const int want_bary = has_ext(ext, ne, "VK_KHR_fragment_shader_barycentric");
    /* raster order groups (AIR S6): fragment shader interlock, pixel ordered, as NVIDIA's compiler lowers it (begin/end.psi) */
    const int want_fsi = has_ext(ext, ne, "VK_EXT_fragment_shader_interlock");
    /* programmable sample positions (Metal's setSamplePositions:count:): VK_EXT_sample_locations (no feature struct) */
    const int want_sloc = has_ext(ext, ne, "VK_EXT_sample_locations");
    uint32_t divisor = has_ext(ext, ne, "VK_KHR_vertex_attribute_divisor") ? 1 : has_ext(ext, ne, "VK_EXT_vertex_attribute_divisor") ? 2 : 0;
    const int gp_khr = has_ext(ext, ne, "VK_KHR_global_priority"), gp_ext = has_ext(ext, ne, "VK_EXT_global_priority");
    free(ext);
    if ((info->flags & NVG_DEV_EXPORTABLE_TIMELINE) && !d->caps.external_semaphore_fd) {
        nvg_say(why, why_len, "an exportable timeline was asked for and the device lacks VK_KHR_external_semaphore_fd"); goto fail;
    }

    /* features, as the driver reports them: the required ones, then the optional ones it has */
    VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT fdiv = {   /* same layout and sType as the KHR struct */
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT };
    /* ray tracing (nvg_rt.h) is opt-in: the proprietary driver loads its CUDA module for a device that enables it */
    VkPhysicalDeviceAccelerationStructureFeaturesKHR fas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
    VkPhysicalDeviceRayQueryFeaturesKHR frq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
    VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT fpg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT };
    VkPhysicalDeviceMemoryPriorityFeaturesEXT fmp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT };
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT fmut = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT };
    void *ftail = divisor ? (void *)&fdiv : NULL;
    if (probe_mut) { fmut.pNext = ftail; ftail = &fmut; }
    if (pageable_ext) { fpg.pNext = ftail; fmp.pNext = &fpg; ftail = &fmp; }
    if (want_rt) { frq.pNext = ftail; fas.pNext = &frq; ftail = &fas; }
    /* VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT and ...Maintenance5FeaturesKHR, spelled out so older headers build them too */
    struct { VkStructureType sType; void *pNext; VkBool32 dgc, dynamic_layout; } fdgc = { (VkStructureType)1000572000, NULL, 0, 0 };
    struct { VkStructureType sType; void *pNext; VkBool32 m5; } fm5 = { (VkStructureType)1000470000, NULL, 0 };
    /* A8Unorm as a render target and shader-written (audit 14-dic: CoreAnimation's text and badge masks): the driver's
     * VK_FORMAT_A8_UNORM_KHR (VK_KHR_maintenance5) with color attachment and blending; NVG_A8_NATIVE=0 keeps the
     * sampled-only R8 + swizzle of before */
    if (probe_dgc) { fdgc.pNext = ftail; fm5.pNext = &fdgc; ftail = &fm5; }
    else if (want_a8) { fm5.pNext = ftail; ftail = &fm5; }
    /* the three feature structs of the fetch without copies, spelled out (local_read is newer than some headers) */
    struct { VkStructureType sType; void *pNext; VkBool32 on; } ffl = { (VkStructureType)1000339000, NULL, 0 },   /* ..._ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT */
        ffd = { (VkStructureType)1000524000, NULL, 0 },   /* ..._ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT */
        flr = { (VkStructureType)1000232000, NULL, 0 };   /* ..._DYNAMIC_RENDERING_LOCAL_READ_FEATURES_KHR */
    if (want_floop) { ffl.pNext = ftail; ffd.pNext = &ffl; flr.pNext = &ffd; ftail = &flr; }
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT feds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT };
    if (want_eds3) { feds3.pNext = ftail; ftail = &feds3; }
    VkPhysicalDeviceMeshShaderFeaturesEXT fmesh = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    if (want_mesh) { fmesh.pNext = ftail; ftail = &fmesh; }
    /* VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR, spelled out for older headers */
    struct { VkStructureType sType; void *pNext; VkBool32 on; } fbary = { (VkStructureType)1000203000, NULL, 0 };
    if (want_bary) { fbary.pNext = ftail; ftail = &fbary; }
    struct { VkStructureType sType; void *pNext; VkBool32 sample, pixel, rate; } ffsi = { (VkStructureType)1000251000, NULL, 0, 0, 0 };
    if (want_fsi) { ffsi.pNext = ftail; ftail = &ffsi; }
    /* multiview (core 1.1): Metal's vertex amplification (M10) */
    VkPhysicalDeviceMultiviewFeatures fmv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .pNext = ftail };
    ftail = &fmv;
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = ftail };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
    d->vk.GetPhysicalDeviceFeatures2(d->phys, &f2);
    /* the heap (set 2) needs descriptor indexing with update after bind on every band it has */
    const char *missing = !f12.timelineSemaphore ? "timelineSemaphore" : !f13.synchronization2 ? "synchronization2"
                        : !f12.bufferDeviceAddress ? "bufferDeviceAddress" : !f2.features.shaderInt64 ? "shaderInt64"
                        : !f13.dynamicRendering ? "dynamicRendering"
                        : !f12.runtimeDescriptorArray ? "runtimeDescriptorArray"
                        : !f12.descriptorBindingPartiallyBound ? "descriptorBindingPartiallyBound"
                        : !f12.descriptorBindingUpdateUnusedWhilePending ? "descriptorBindingUpdateUnusedWhilePending"
                        : !f12.descriptorBindingSampledImageUpdateAfterBind ? "descriptorBindingSampledImageUpdateAfterBind"
                        : !f12.descriptorBindingStorageImageUpdateAfterBind ? "descriptorBindingStorageImageUpdateAfterBind"
                        : !f12.descriptorBindingUniformTexelBufferUpdateAfterBind ? "descriptorBindingUniformTexelBufferUpdateAfterBind"
                        : !f12.descriptorBindingStorageTexelBufferUpdateAfterBind ? "descriptorBindingStorageTexelBufferUpdateAfterBind"
                        : !f12.shaderSampledImageArrayNonUniformIndexing ? "shaderSampledImageArrayNonUniformIndexing"
                        : !f12.shaderStorageImageArrayNonUniformIndexing ? "shaderStorageImageArrayNonUniformIndexing" : NULL;
    if (missing) { nvg_say(why, why_len, "the device lacks %s", missing); goto fail; }
    {   /* the heap's counts against the update-after-bind limits (the bands of set 0/1 count in the same stage) */
        VkPhysicalDeviceVulkan12Properties p12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES };
        VkPhysicalDeviceExternalMemoryHostPropertiesEXT ph = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
        VkPhysicalDeviceVulkan13Properties p13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
        VkPhysicalDeviceVulkan11Properties p11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, .pNext = &p13 };
        p12.pNext = &p11;
        if (d->caps.external_memory_host) p13.pNext = &ph;
        VkPhysicalDeviceAccelerationStructurePropertiesKHR pas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
        if (want_rt && fas.accelerationStructure && frq.rayQuery) { pas.pNext = p13.pNext; p13.pNext = &pas; }
        VkPhysicalDeviceShaderSMBuiltinsPropertiesNV psm = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SM_BUILTINS_PROPERTIES_NV };
        if (sm_builtins) { psm.pNext = p13.pNext; p13.pNext = &psm; }
        VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p12 };
        d->vk.GetPhysicalDeviceProperties2(d->phys, &p2);
        d->caps.sm_count = sm_builtins ? psm.shaderSMCount : 0;
        if (want_rt && fas.accelerationStructure && frq.rayQuery) {
            d->caps.as_scratch_align = pas.minAccelerationStructureScratchOffsetAlignment ? pas.minAccelerationStructureScratchOffsetAlignment : 1;
            d->caps.as_max_geometries = pas.maxGeometryCount > UINT32_MAX ? UINT32_MAX : (uint32_t)pas.maxGeometryCount;
            d->caps.as_max_primitives = pas.maxPrimitiveCount; d->caps.as_max_instances = pas.maxInstanceCount;
        }
        d->caps.host_pointer_alignment = d->caps.external_memory_host ? ph.minImportedHostPointerAlignment : 0;
        d->caps.max_buffer_size = p13.maxBufferSize;
        d->caps.max_allocation_size = p11.maxMemoryAllocationSize;
        const uint64_t sampled = NVG_BIND_TEXTURE_COUNT + (uint64_t)NVG_HEAP_SAMPLED_IMAGES + NVG_HEAP_UNIFORM_TEXELS;
        const uint64_t storage = NVG_BIND_STORAGE_COUNT + (uint64_t)NVG_HEAP_STORAGE_IMAGES + NVG_HEAP_STORAGE_TEXELS;
        const uint64_t samplers = NVG_BIND_SAMPLER_COUNT + (uint64_t)NVG_HEAP_SAMPLERS;
        const char *lim = p12.maxPerStageDescriptorUpdateAfterBindSampledImages < sampled ? "sampled images"
                        : p12.maxPerStageDescriptorUpdateAfterBindStorageImages < storage ? "storage images"
                        : p12.maxPerStageDescriptorUpdateAfterBindSamplers < samplers ? "samplers"
                        : p12.maxPerStageUpdateAfterBindResources < sampled + storage + samplers + 1 ? "resources" : NULL;
        if (lim) {
            nvg_say(why, why_len, "the heap's %s pass the device's update-after-bind limits", lim); goto fail;
        }
        d->caps.uab_sampled_images = p12.maxPerStageDescriptorUpdateAfterBindSampledImages;
        d->caps.uab_storage_images = p12.maxPerStageDescriptorUpdateAfterBindStorageImages;
        d->caps.uab_samplers = p12.maxPerStageDescriptorUpdateAfterBindSamplers;
        d->caps.uab_resources = p12.maxPerStageUpdateAfterBindResources;
    }
    d->caps.sampler_anisotropy = f2.features.samplerAnisotropy;
    d->caps.image_cube_array = f2.features.imageCubeArray;
    d->caps.texture_bc = f2.features.textureCompressionBC;
    d->caps.storage_read_without_format = f2.features.shaderStorageImageReadWithoutFormat;
    d->caps.storage_write_without_format = f2.features.shaderStorageImageWriteWithoutFormat;
    d->caps.storage_multisample = f2.features.shaderStorageImageMultisample;
    d->caps.mirror_clamp_to_edge = f12.samplerMirrorClampToEdge;
    d->caps.filter_minmax = f12.samplerFilterMinmax;
    d->caps.independent_blend = f2.features.independentBlend;
    d->caps.dual_src_blend = f2.features.dualSrcBlend;
    d->caps.fill_mode_non_solid = f2.features.fillModeNonSolid;
    d->caps.depth_clamp = f2.features.depthClamp;
    d->caps.depth_bias_clamp = f2.features.depthBiasClamp;
    d->caps.alpha_to_one = f2.features.alphaToOne;
    d->caps.multi_viewport = f2.features.multiViewport;
    d->caps.occlusion_query_precise = f2.features.occlusionQueryPrecise;
    d->caps.draw_indirect_first_instance = f2.features.drawIndirectFirstInstance;
    d->caps.multi_draw_indirect = f2.features.multiDrawIndirect;   /* M12 phase 2: one indirect draw per ICB candidate */
    d->caps.fragment_stores = f2.features.fragmentStoresAndAtomics;
    d->caps.vertex_stores = f2.features.vertexPipelineStoresAndAtomics;
    if (want_rt && fas.accelerationStructure && frq.rayQuery && f12.bufferDeviceAddress) {
        d->caps.accel_struct = d->caps.ray_query = 1;
        want[nw++] = "VK_KHR_acceleration_structure"; want[nw++] = "VK_KHR_ray_query"; want[nw++] = "VK_KHR_deferred_host_operations";
        d->extra_usage |= VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                         VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    }
    if (pageable_ext && fpg.pageableDeviceLocalMemory && fmp.memoryPriority) {
        d->caps.pageable = 1;
        want[nw++] = "VK_EXT_memory_priority"; want[nw++] = "VK_EXT_pageable_device_local_memory";
    }
    if (divisor && fdiv.vertexAttributeInstanceRateDivisor) {
        d->caps.vertex_divisor = divisor;
        d->caps.vertex_divisor_zero = fdiv.vertexAttributeInstanceRateZeroDivisor;
        want[nw++] = divisor == 1 ? "VK_KHR_vertex_attribute_divisor" : "VK_EXT_vertex_attribute_divisor";
    }

    /* one queue that does graphics and compute (Metal's queues are logical: nvg_cq) */
    uint32_t nq = 0, family = UINT32_MAX;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, NULL);
    VkQueueFamilyProperties qp[16];
    if (nq > 16) nq = 16;
    d->vk.GetPhysicalDeviceQueueFamilyProperties(d->phys, &nq, qp);
    for (uint32_t i = 0; i < nq && family == UINT32_MAX; i++)
        if ((qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
            family = i;
    if (family == UINT32_MAX) { nvg_say(why, why_len, "no graphics and compute queue family"); goto fail; }
    d->caps.queue_family = family;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, family, 1, &prio };
    /* M33 Game Mode: ask the driver for a high-priority queue; it decides what that is on the GPU (nvg_game_priority.h) */
    VkDeviceQueueGlobalPriorityCreateInfoKHR gpri = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR };
    {
        const int khr = gp_khr, ext_gp = !khr && gp_ext;
        const char *genv = getenv("NVG_GAME_GPU_PRIORITY");
        if (genv && (khr || ext_gp)) {
            uint32_t sup[VK_MAX_GLOBAL_PRIORITY_SIZE_KHR], nsup = 0;
            PFN_vkGetPhysicalDeviceQueueFamilyProperties2 q2 =
                (PFN_vkGetPhysicalDeviceQueueFamilyProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceQueueFamilyProperties2");
            if (khr && q2 && nq) {
                VkQueueFamilyGlobalPriorityPropertiesKHR gp[16];
                VkQueueFamilyProperties2 qp2[16];
                for (uint32_t i = 0; i < nq; i++) {
                    gp[i] = (VkQueueFamilyGlobalPriorityPropertiesKHR){ .sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES_KHR };
                    qp2[i] = (VkQueueFamilyProperties2){ .sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2, .pNext = &gp[i] };
                }
                uint32_t n2 = nq;
                q2(d->phys, &n2, qp2);
                if (family < n2)
                    for (uint32_t i = 0; i < gp[family].priorityCount && i < VK_MAX_GLOBAL_PRIORITY_SIZE_KHR; i++)
                        sup[nsup++] = (uint32_t)gp[family].priorities[i];
            }
            const uint32_t want_p = nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, sup, nsup);
            if (want_p) {
                gpri.globalPriority = (VkQueueGlobalPriorityKHR)want_p;
                qci.pNext = &gpri;
                want[nw++] = khr ? "VK_KHR_global_priority" : "VK_EXT_global_priority";
                d->caps.global_priority = want_p;
            } else if (nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, NULL, 0)) fprintf(stderr, "nvg: Game Mode: no queue priority asked (%u offered by the driver for family %u)\n", nsup, family);
        } else if (nvg_game_priority_pick(genv, (info->flags & NVG_DEV_GAME) != 0, info->app, NULL, 0)) fprintf(stderr, "nvg: Game Mode: the driver offers no global_priority extension\n");
    }
    VkPhysicalDeviceVertexAttributeDivisorFeaturesEXT ediv = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT,
        .vertexAttributeInstanceRateDivisor = VK_TRUE, .vertexAttributeInstanceRateZeroDivisor = fdiv.vertexAttributeInstanceRateZeroDivisor };
    VkPhysicalDeviceVulkan13Features e13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
                                             .pNext = d->caps.vertex_divisor ? &ediv : NULL, .synchronization2 = VK_TRUE,
                                             .dynamicRendering = VK_TRUE };
    VkPhysicalDeviceAccelerationStructureFeaturesKHR eas = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,
                                                             .accelerationStructure = VK_TRUE };
    VkPhysicalDeviceRayQueryFeaturesKHR erq = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, .rayQuery = VK_TRUE };
    if (d->caps.accel_struct) { eas.pNext = e13.pNext; erq.pNext = &eas; e13.pNext = &erq; }
    VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT epg = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT,
                                                                 .pageableDeviceLocalMemory = VK_TRUE };
    VkPhysicalDeviceMemoryPriorityFeaturesEXT emp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT,
                                                      .memoryPriority = VK_TRUE };
    if (d->caps.pageable) { epg.pNext = e13.pNext; emp.pNext = &epg; e13.pNext = &emp; }
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT emut = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT,
                                                              .mutableDescriptorType = VK_TRUE };
    if (probe_mut && fmut.mutableDescriptorType) {
        d->caps.mutable_descriptors = 1;
        emut.pNext = e13.pNext; e13.pNext = &emut;
        want[nw++] = "VK_EXT_mutable_descriptor_type";
        if (texel_env) {
            d->caps.texel_buffers = 1;
            d->extra_usage |= VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
        }
    }
    struct { VkStructureType sType; void *pNext; VkBool32 dgc, dynamic_layout; } edgc = { (VkStructureType)1000572000, NULL, VK_TRUE,
                                                                                        fdgc.dynamic_layout };
    struct { VkStructureType sType; void *pNext; VkBool32 m5; } em5 = { (VkStructureType)1000470000, NULL, VK_TRUE };
    const int m5_on = (probe_dgc && fdgc.dgc && fm5.m5) || (want_a8 && fm5.m5);
    if (probe_dgc && fdgc.dgc && fm5.m5) {
        d->caps.dgc = 1;
        edgc.pNext = e13.pNext; em5.pNext = &edgc; e13.pNext = &em5;
        want[nw++] = "VK_EXT_device_generated_commands";
        want[nw++] = "VK_KHR_maintenance5";
    } else if (m5_on) {
        em5.pNext = e13.pNext; e13.pNext = &em5;
        want[nw++] = "VK_KHR_maintenance5";
    }
    struct { VkStructureType sType; void *pNext; VkBool32 on; } efl = { (VkStructureType)1000339000, NULL, VK_TRUE },
        efd = { (VkStructureType)1000524000, NULL, VK_TRUE }, elr = { (VkStructureType)1000232000, NULL, VK_TRUE };
    VkPhysicalDeviceExtendedDynamicState3FeaturesEXT eeds3 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT };
    if (want_eds3 && feds3.extendedDynamicState3PolygonMode && feds3.extendedDynamicState3DepthClampEnable) {
        d->caps.dyn_fill_clamp = 1;
        eeds3.extendedDynamicState3PolygonMode = VK_TRUE; eeds3.extendedDynamicState3DepthClampEnable = VK_TRUE;
        eeds3.pNext = e13.pNext; e13.pNext = &eeds3;
        want[nw++] = "VK_EXT_extended_dynamic_state3";
        fprintf(stderr, "nvg: fill mode and depth clamp as dynamic state (extended_dynamic_state3)\n");
    }
    if (want_floop && ffl.on && ffd.on && flr.on) {
        d->caps.fetch_local = 1;
        efl.pNext = e13.pNext; efd.pNext = &efl; elr.pNext = &efd; e13.pNext = &elr;
        want[nw++] = "VK_EXT_attachment_feedback_loop_layout";
        want[nw++] = "VK_EXT_attachment_feedback_loop_dynamic_state";
        want[nw++] = "VK_KHR_dynamic_rendering_local_read";
        fprintf(stderr, "nvg: framebuffer fetch without copies (feedback loop + dynamic_rendering_local_read)\n");
    } else if (fl_on) {
        fprintf(stderr, "nvg: fetch without copies asked but the device lacks %s: framebuffer fetch by copies\n",
                !want_floop ? "one of the three extensions" : "a feature of them");
    }
    /* mesh shaders: the mesh stage, and the task stage for Metal's object functions (set 3 of the object layout) when the
     * device has it */
    VkPhysicalDeviceMeshShaderFeaturesEXT emesh = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, .meshShader = VK_TRUE };
    if (want_mesh && fmesh.meshShader) {
        d->caps.mesh_layout = 1;
        d->caps.task_stage = fmesh.taskShader ? 1 : 0;
        emesh.taskShader = fmesh.taskShader;
        emesh.pNext = e13.pNext; e13.pNext = &emesh;
        want[nw++] = "VK_EXT_mesh_shader";
        VkPhysicalDeviceMeshShaderPropertiesEXT mp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT };
        VkPhysicalDeviceProperties2 mp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &mp };
        PFN_vkGetPhysicalDeviceProperties2 gp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        if (gp2) {
            gp2(d->phys, &mp2);
            d->caps.max_mesh_invocations = mp.maxMeshWorkGroupInvocations;
            memcpy(d->caps.max_mesh_groups, mp.maxMeshWorkGroupCount, sizeof d->caps.max_mesh_groups);
            d->caps.max_task_invocations = mp.maxTaskWorkGroupInvocations;
            memcpy(d->caps.max_task_groups, mp.maxTaskWorkGroupCount, sizeof d->caps.max_task_groups);
            d->caps.max_task_shared = mp.maxTaskSharedMemorySize;
        }
    } else if (mesh_env && mesh_env[0] == '1') fprintf(stderr, "nvg: NVG_MESH=1 but the device lacks VK_EXT_mesh_shader or meshShader\n");
    struct { VkStructureType sType; void *pNext; VkBool32 on; } ebary = { (VkStructureType)1000203000, NULL, VK_TRUE };
    struct { VkStructureType sType; void *pNext; VkBool32 sample, pixel, rate; } efsi = { (VkStructureType)1000251000, NULL, VK_FALSE, VK_TRUE, VK_FALSE };
    if (want_sloc) {
        PFN_vkGetPhysicalDeviceProperties2 sp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        /* VkPhysicalDeviceSampleLocationsPropertiesEXT, spelled out */
        struct { VkStructureType sType; void *pNext; VkSampleCountFlags counts; VkExtent2D grid; float range[2]; uint32_t bits; VkBool32 variable; }
            slp = { (VkStructureType)1000143003, NULL, 0, { 0, 0 }, { 0, 0 }, 0, 0 };
        VkPhysicalDeviceProperties2 pp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &slp };
        if (sp2) {
            sp2(d->phys, &pp2);
            if (slp.counts && slp.range[1] >= 0.9375f) {
                d->caps.sample_locations = slp.counts;
                want[nw++] = "VK_EXT_sample_locations";
            }
        }
    }
    if (want_fsi && ffsi.pixel) {
        d->caps.fs_interlock = 1;
        efsi.pNext = e13.pNext; e13.pNext = &efsi;
        want[nw++] = "VK_EXT_fragment_shader_interlock";
    }
    VkPhysicalDeviceMultiviewFeatures emv = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, .multiview = VK_TRUE };
    if (fmv.multiview) {
        VkPhysicalDeviceMultiviewProperties mvp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES };
        VkPhysicalDeviceProperties2 mvp2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &mvp };
        PFN_vkGetPhysicalDeviceProperties2 vp2 = (PFN_vkGetPhysicalDeviceProperties2)nvg_dev_iproc(d, "vkGetPhysicalDeviceProperties2");
        if (vp2) vp2(d->phys, &mvp2);
        d->caps.multiview = mvp.maxMultiviewViewCount > 32 ? 32 : mvp.maxMultiviewViewCount;
        if (d->caps.multiview > 1) { emv.pNext = e13.pNext; e13.pNext = &emv; }
        else d->caps.multiview = 0;
    }
    if (want_bary && fbary.on) {
        d->caps.barycentrics = 1;
        ebary.pNext = e13.pNext; e13.pNext = &ebary;
        want[nw++] = "VK_KHR_fragment_shader_barycentric";
    }
    /* B5: device rebuild after a loss: every allocation exportable as OPAQUE_FD and, with bufferDeviceAddressCaptureReplay,
     * made again at the same GPU addresses. Validated on the GPU (K1 17-dic G1: a real Xid 109 in one process, rebuilt at the
     * same addresses, bytes kept, WindowServer untouched), so on by default where the driver has NVIDIA's device, as the
     * reference brings its recovery: NVGMetal's own processes except WindowServer, which takes it with NVG_RECOVER=1 until a
     * K1 shows the compositor under it. NVG_RECOVER=0 / =1 forces it off / on anywhere. NVG_RECOVER_TEST=1 (host tests:
     * lavapipe has no capture replay) rebuilds with moved addresses. */
    {
        const char *rec = getenv("NVG_RECOVER"), *rtest = getenv("NVG_RECOVER_TEST");
        int rec_on = rec && rec[0] == '1';
        if (!rec && info->require_vendor == 0x10de && !(info->app && !strcmp(info->app, "WindowServer"))) rec_on = 1;
        if (rec_on && d->caps.external_memory_fd)
            d->recover = f12.bufferDeviceAddressCaptureReplay ? 1 : rtest && rtest[0] == '1' ? 2 : 0;
        /* the rebuild's own device: the mode of the one it replaces, whatever the environment says now */
        if (info->flags & NVG_DEV_REBUILT_SAME) d->recover = d->caps.external_memory_fd && f12.bufferDeviceAddressCaptureReplay ? 1 : 0;
        if (info->flags & NVG_DEV_REBUILT_MOVED) d->recover = d->caps.external_memory_fd ? 2 : 0;
    }
    VkPhysicalDeviceVulkan12Features e12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &e13,
                                             .timelineSemaphore = VK_TRUE, .bufferDeviceAddress = VK_TRUE,
                                             .descriptorIndexing = f12.descriptorIndexing,
                                             .runtimeDescriptorArray = VK_TRUE, .descriptorBindingPartiallyBound = VK_TRUE,
                                             .descriptorBindingUpdateUnusedWhilePending = VK_TRUE,
                                             .descriptorBindingSampledImageUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingStorageImageUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingUniformTexelBufferUpdateAfterBind = VK_TRUE,
                                             .descriptorBindingStorageTexelBufferUpdateAfterBind = VK_TRUE,
                                             .shaderSampledImageArrayNonUniformIndexing = VK_TRUE,
                                             .shaderStorageImageArrayNonUniformIndexing = VK_TRUE,
                                             .samplerMirrorClampToEdge = f12.samplerMirrorClampToEdge,
                                             .samplerFilterMinmax = f12.samplerFilterMinmax,
                                             /* [[render_target_array_index]] and [[viewport_array_index]] from a vertex function */
                                             .shaderOutputViewportIndex = f12.shaderOutputViewportIndex,
                                             .shaderOutputLayer = f12.shaderOutputLayer };
    e12.bufferDeviceAddressCaptureReplay = d->recover == 1;
    /* VkPhysicalDevicePipelineBinaryFeaturesKHR, spelled out so older headers build it too */
    struct { VkStructureType sType; void *pNext; VkBool32 pipelineBinaries; } epb = {
        (VkStructureType)1000483000 /* VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR */, &e12, VK_TRUE };
    VkPhysicalDeviceFeatures2 e2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                     .pNext = d->caps.pipeline_binary ? (void *)&epb : (void *)&e12 };
    e2.features.shaderInt64 = VK_TRUE;
    e2.features.samplerAnisotropy = f2.features.samplerAnisotropy;
    e2.features.imageCubeArray = f2.features.imageCubeArray;
    e2.features.textureCompressionBC = f2.features.textureCompressionBC;
    e2.features.shaderStorageImageReadWithoutFormat = f2.features.shaderStorageImageReadWithoutFormat;
    e2.features.shaderStorageImageWriteWithoutFormat = f2.features.shaderStorageImageWriteWithoutFormat;
    e2.features.shaderStorageImageMultisample = f2.features.shaderStorageImageMultisample;
    e2.features.independentBlend = f2.features.independentBlend;
    e2.features.dualSrcBlend = f2.features.dualSrcBlend;
    e2.features.fillModeNonSolid = f2.features.fillModeNonSolid;
    e2.features.depthClamp = f2.features.depthClamp;
    e2.features.depthBiasClamp = f2.features.depthBiasClamp;
    e2.features.alphaToOne = f2.features.alphaToOne;
    e2.features.multiViewport = f2.features.multiViewport;
    e2.features.occlusionQueryPrecise = f2.features.occlusionQueryPrecise;
    e2.features.drawIndirectFirstInstance = f2.features.drawIndirectFirstInstance;
    e2.features.multiDrawIndirect = f2.features.multiDrawIndirect;
    e2.features.fragmentStoresAndAtomics = f2.features.fragmentStoresAndAtomics;
    e2.features.vertexPipelineStoresAndAtomics = f2.features.vertexPipelineStoresAndAtomics;
    /* tessellation (drawPatches, MTLTessellation*): the graphics layout is widened to the control and evaluation stages (set 0's bands, the heap, the
     * push range), which changes its fingerprint (pb48: aaa9e14284127e48 against 539be6755f7e8500); pb50/pb51 measured the widened one, and the
     * full MetalTest pass on the GPU (K1 12-12, empty pipeline cache, 41 PASS 0 FAIL with it, 40 PASS and the tessellation test without) is the
     * validation. On by default in NVGMetal's own processes except the compositor and system accounts (WindowServer keeps the layout it was
     * validated on and never tessellates); NVG_TESSELLATION=0 / =1 forces it off / on anywhere. Host tests (require_vendor 0) stay opt-in. */
    const char *tess_env = getenv("NVG_TESSELLATION");
    int tess_on = tess_env && tess_env[0] == '1';
    if (!tess_env && info->require_vendor == 0x10de && getuid() >= 500 && !(info->app && !strcmp(info->app, "WindowServer"))) tess_on = 1;
    if (((info->flags & NVG_DEV_PROBE) || tess_on) && f2.features.tessellationShader) {
        e2.features.tessellationShader = VK_TRUE; d->caps.tessellation = 1;
        if (tess_on) d->caps.tess_layout = 1;
    }
    {   /* NGX's extensions may repeat one asked for above or below (push descriptors, maintenance): each name once */
        uint32_t n = 0;
        for (uint32_t i = 0; i < nw; i++) {
            int dup = 0;
            for (uint32_t k = 0; k < n; k++) dup |= !strcmp(want[k], want[i]);
            if (!dup) want[n++] = want[i];
        }
        nw = n;
    }
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &e2, 0, 1, &qci, 0, NULL, nw, want, NULL };
    r = d->vk.CreateDevice(d->phys, &dci, NULL, &d->dev);
    if (r == VK_ERROR_NOT_PERMITTED_KHR && qci.pNext == &gpri) {   /* the driver keeps that priority for privileged processes */
        fprintf(stderr, "nvg: queue priority %u not permitted by the driver; default priority\n", d->caps.global_priority);
        qci.pNext = NULL;
        d->caps.global_priority = 0;
        r = d->vk.CreateDevice(d->phys, &dci, NULL, &d->dev);
    } else if (!r && qci.pNext == &gpri) fprintf(stderr, "nvg: Game Mode: queue priority %u (driver's choice on the GPU)\n", d->caps.global_priority);
    if (r) { nvg_say(why, why_len, "vkCreateDevice: %d", r); d->dev = VK_NULL_HANDLE; goto fail; }
    d->gdpa = d->vk.GetDeviceProcAddr;
    if (d->recover) {
        d->mem_capture = (PFN_vkGetDeviceMemoryOpaqueCaptureAddress)d->gdpa(d->dev, "vkGetDeviceMemoryOpaqueCaptureAddress");
        d->buf_capture = (PFN_vkGetBufferOpaqueCaptureAddress)d->gdpa(d->dev, "vkGetBufferOpaqueCaptureAddress");
        if (d->recover == 1 && (!d->mem_capture || !d->buf_capture)) d->recover = 0;
        fprintf(stderr, "nvg: device rebuild armed (%s)\n", d->recover == 1 ? "same GPU addresses" : d->recover ? "test: addresses move" : "off: no capture entry points");
    }
    {   /* A8Unorm natively once VK_KHR_maintenance5 is on (queried after: the format is the extension's) */
        int on = 0; uint32_t feats = 0;
        PFN_vkGetPhysicalDeviceFormatProperties gfp = m5_on && want_a8
            ? (PFN_vkGetPhysicalDeviceFormatProperties)info->gipa(d->instance, "vkGetPhysicalDeviceFormatProperties") : NULL;
        if (gfp) {
            VkFormatProperties fp = { 0 };
            gfp(d->phys, (VkFormat)1000470001 /* VK_FORMAT_A8_UNORM_KHR */, &fp);
            const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                                              VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                              VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            if ((fp.optimalTilingFeatures & need) == need) { on = 1; feats = (uint32_t)fp.optimalTilingFeatures; }
        }
        atomic_store(&a8_feats, feats); atomic_store(&a8_native, on);
    }
    DPA(DestroyDevice); DPA(DeviceWaitIdle); DPA(GetDeviceQueue); DPA(AllocateMemory); DPA(FreeMemory); DPA(MapMemory);
    DPA(CreateBuffer); DPA(DestroyBuffer); DPA(GetBufferMemoryRequirements); DPA(GetDeviceBufferMemoryRequirements); DPA(BindBufferMemory); DPA(GetBufferDeviceAddress);
    DPA(CreateDescriptorSetLayout); DPA(DestroyDescriptorSetLayout); DPA(CreatePipelineLayout); DPA(DestroyPipelineLayout);
    DPA(CreateDescriptorPool); DPA(DestroyDescriptorPool); DPA(AllocateDescriptorSets); DPA(UpdateDescriptorSets); DPA(ResetDescriptorPool);
    DPA(DestroyPipeline); DPA(CmdBindPipeline); DPA(CmdBindDescriptorSets); DPA(CmdPushConstants); DPA(CmdDispatch);
    DPA(CmdCopyBuffer); DPA(CmdFillBuffer);
    QPA(CreateSemaphore); QPA(DestroySemaphore); QPA(GetSemaphoreCounterValue); QPA(WaitSemaphores); QPA(QueueSubmit2);
    QPA(CreateCommandPool); QPA(DestroyCommandPool); QPA(AllocateCommandBuffers); QPA(ResetCommandBuffer);
    QPA(BeginCommandBuffer); QPA(EndCommandBuffer); QPA(CmdPipelineBarrier2); QPA(ResetCommandPool);
    for (void **p = (void **)&d->vk; p < (void **)(&d->vk + 1); p++)
        if (!*p) { nvg_say(why, why_len, "the device lacks a core entry point"); goto fail; }
    for (void **p = (void **)&d->qf; p < (void **)(&d->qf + 1); p++)
        if (!*p) { nvg_say(why, why_len, "the device lacks a core entry point"); goto fail; }

    VkQueue q;
    d->vk.GetDeviceQueue(d->dev, family, 0, &q);
    d->pq = nvg_pq_create(d->dev, &d->qf, q, family, (info->flags & NVG_DEV_EXPORTABLE_TIMELINE) ? NVG_PQ_EXPORTABLE : 0, &r);
    if (!d->pq) { nvg_say(why, why_len, "physical queue: %d", r); goto fail; }

    /* memory: limits and the three kinds of buffer memory */
    d->vk.GetPhysicalDeviceMemoryProperties(d->phys, &d->mem);
    for (uint32_t i = 0; i < d->mem.memoryHeapCount; i++) {
        if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) d->caps.device_local_bytes += d->mem.memoryHeaps[i].size;
    }
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if ((d->mem.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            !(d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) {
            d->caps.host_visible_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[i].heapIndex].size;
            break;
        }
    const VkPhysicalDeviceLimits *lim = &d->caps.props.limits;
    d->caps.max_threads_per_group = lim->maxComputeWorkGroupInvocations;
    memcpy(d->caps.max_group_size, lim->maxComputeWorkGroupSize, sizeof d->caps.max_group_size);
    memcpy(d->caps.max_group_count, lim->maxComputeWorkGroupCount, sizeof d->caps.max_group_count);
    d->caps.max_threadgroup_memory = lim->maxComputeSharedMemorySize;
    d->ubo_align = lim->minUniformBufferOffsetAlignment > TABLE_BYTES ? lim->minUniformBufferOffsetAlignment : TABLE_BYTES;
    {   /* the types every buffer of each kind can use: ask the driver with a probe buffer */
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 4096,
                                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                  VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                                  VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                  d->extra_usage,
                                  VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        VkBuffer b; VkMemoryRequirements mr;
        if ((r = d->vk.CreateBuffer(d->dev, &bi, NULL, &b))) { nvg_say(why, why_len, "probe buffer: %d", r); goto fail; }
        d->vk.GetBufferMemoryRequirements(d->dev, b, &mr);
        d->vk.DestroyBuffer(d->dev, b, NULL);
        const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        int tp = nvg_dev_pick_type(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        int ts = nvg_dev_pick_type(d, mr.memoryTypeBits, HV, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        int tu = nvg_dev_pick_type(d, mr.memoryTypeBits, HV, 0, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);   /* write-combined upload */
        if (tp < 0 || ts < 0 || tu < 0) { nvg_say(why, why_len, "no memory type for %s buffers", tp < 0 ? "Private" : "Shared"); goto fail; }
        d->type_private = (uint32_t)tp; d->type_shared = (uint32_t)ts; d->type_upload = (uint32_t)tu;
        d->caps.private_heap_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[tp].heapIndex].size;
        d->caps.shared_heap_bytes = d->mem.memoryHeaps[d->mem.memoryTypes[ts].heapIndex].size;
    }
#ifdef __APPLE__
    if (!strcmp(getprogname(), "WindowServer")) { size_probe(d, d->type_private, "at startup"); size_probe(d, d->type_shared, "at startup"); }
#endif
    if (!(d->alloc = nvg_allocator_create(block_alloc, block_free, d)) || !(d->rids = nvg_rid_table_create(1u << 20))) {
        nvg_say(why, why_len, "out of memory"); goto fail;
    }
    nvg_alloc_set_pool(d->alloc, NVG_MM_POOL_BLOCKS);   /* empty blocks are kept for reuse; pool_tune follows the card's room */

    /* the fixed layouts of Binding ABI v2 (nvg_device.h): every band, one binding per index, one set per stage */
    static const VkShaderStageFlags stage_bit[NVG_LAYOUT_STAGES] = { VK_SHADER_STAGE_COMPUTE_BIT, VK_SHADER_STAGE_VERTEX_BIT,
                                                                     VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_TASK_BIT_EXT };
    const VkShaderStageFlags tess_bits = (d->caps.tess_layout
        ? (VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) : 0)
        | (d->caps.mesh_layout ? VK_SHADER_STAGE_MESH_BIT_EXT : 0);   /* Metal's mesh function reads set 0 as the vertex function does */
    for (int s = 0; s < NVG_LAYOUT_STAGES; s++) {
        if (s == NVG_LAYOUT_OBJECT && !d->caps.task_stage) continue;   /* the task stage exists with the mesh stage alone */
        VkDescriptorSetLayoutBinding *b = d->args_binding[s];
        uint32_t n = 0;
        for (uint32_t i = 0; i < NVG_BIND_TEXTURE_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_TEXTURE_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, stage_bit[s], NULL };
        for (uint32_t i = 0; i < NVG_BIND_SAMPLER_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_SAMPLER_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, stage_bit[s], NULL };
        for (uint32_t i = 0; i < NVG_BIND_STORAGE_COUNT; i++)
            b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_STORAGE_FIRST + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, stage_bit[s], NULL };
        b[n++] = (VkDescriptorSetLayoutBinding){ NVG_BIND_ADDRESS_TABLE, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, stage_bit[s], NULL };
        if (s == NVG_LAYOUT_VERTEX) for (uint32_t i = 0; i < n; i++) b[i].stageFlags |= tess_bits;   /* the evaluation stage is Metal's post-tessellation vertex function */
        const void *pn = NULL;
        if (d->caps.texel_buffers) {
            static const VkDescriptorType mut_tex[2] = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER };
            static const VkDescriptorType mut_sto[2] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
            for (uint32_t i = 0; i < n; i++) {
                d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 0, NULL };
                if (b[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                    b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 2, mut_tex };
                } else if (b[i].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                    b[i].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT; d->mut_list[s][i] = (VkMutableDescriptorTypeListEXT){ 2, mut_sto };
                }
            }
            d->mut_ci[s] = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, n, d->mut_list[s] };
            pn = &d->mut_ci[s];
        }
        d->set_info[s] = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, pn, 0, n, b };
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->set_info[s], NULL, &d->set_layout[s]))) {
            nvg_say(why, why_len, "set layout %d: %d", s, r); goto fail;
        }
    }
    d->set0 = d->set_layout[NVG_LAYOUT_COMPUTE];
    {   /* set 2: the heap; set 1 of compute: empty */
        static const VkDescriptorType ht[NVG_HEAP_BINDINGS] = {
            VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
            VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
        static const uint32_t hc[NVG_HEAP_BINDINGS] = { NVG_HEAP_SAMPLED_IMAGES, NVG_HEAP_SAMPLERS, NVG_HEAP_STORAGE_IMAGES,
                                                        NVG_HEAP_UNIFORM_TEXELS, NVG_HEAP_STORAGE_TEXELS };
        for (uint32_t i = 0; i < NVG_HEAP_BINDINGS; i++) {
            d->heap_binding[i] = (VkDescriptorSetLayoutBinding){ i, ht[i], hc[i],
                VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | tess_bits, NULL };
            d->heap_flags[i] = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        }
        d->heap_flags_info = (VkDescriptorSetLayoutBindingFlagsCreateInfo){
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL, NVG_HEAP_BINDINGS, d->heap_flags };
        d->heap_info = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &d->heap_flags_info,
            VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, NVG_HEAP_BINDINGS, d->heap_binding };
        d->empty_info = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL };
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->heap_info, NULL, &d->heap_layout))) {
            nvg_say(why, why_len, "heap set layout: %d", r); goto fail;
        }
        if ((r = d->vk.CreateDescriptorSetLayout(d->dev, &d->empty_info, NULL, &d->empty_layout))) {
            nvg_say(why, why_len, "empty set layout: %d", r); goto fail;
        }
    }
    d->push = (VkPushConstantRange){ VK_SHADER_STAGE_COMPUTE_BIT, 0, NVG_PUSH_CONSTANT_BYTES };
    d->gpush = (VkPushConstantRange){ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | tess_bits, 0, NVG_PUSH_CONSTANT_BYTES };
    VkDescriptorSetLayout csets[NVG_PIPELINE_SETS] = { d->set0, d->empty_layout, d->heap_layout };
    VkDescriptorSetLayout gsets[NVG_PIPELINE_SETS] = { d->set_layout[NVG_LAYOUT_VERTEX], d->set_layout[NVG_LAYOUT_FRAGMENT], d->heap_layout };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, NVG_PIPELINE_SETS, csets, 1, &d->push };
    if ((r = d->vk.CreatePipelineLayout(d->dev, &pli, NULL, &d->layout))) { nvg_say(why, why_len, "pipeline layout: %d", r); goto fail; }
    VkPipelineLayoutCreateInfo gli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, NVG_PIPELINE_SETS, gsets, 1, &d->gpush };
    if ((r = d->vk.CreatePipelineLayout(d->dev, &gli, NULL, &d->glayout))) { nvg_say(why, why_len, "graphics layout: %d", r); goto fail; }
    if (d->caps.task_stage) {   /* the object layout: set 3 for object functions (set_layout[NVG_LAYOUT_OBJECT]) */
        VkDescriptorSetLayout osets[4] = { gsets[0], gsets[1], gsets[2], d->set_layout[NVG_LAYOUT_OBJECT] };
        d->opush = d->gpush; d->opush.stageFlags |= VK_SHADER_STAGE_TASK_BIT_EXT;
        VkPipelineLayoutCreateInfo oli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 4, osets, 1, &d->opush };
        if ((r = d->vk.CreatePipelineLayout(d->dev, &oli, NULL, &d->olayout))) { nvg_say(why, why_len, "object layout: %d", r); goto fail; }
    }
    if (!d->instance_borrowed) idle_start(d);   /* a rebuild's shell is transplanted, never run */
    return d;
fail:
    nvg_device_destroy(d);
    return NULL;
}

/* the pool sizes of the chunks' and the command buffers' argument sets: with texel buffers the texture and storage bands are mutable, so their
 * sizes are of type MUTABLE with the list of what they may hold (VkMutableDescriptorTypeCreateInfoEXT in pNext) */
static void pool_sizes(const struct nvg_device *d, VkDescriptorPoolSize ps[4], VkMutableDescriptorTypeListEXT ml[4],
                       VkMutableDescriptorTypeCreateInfoEXT *mci, const void **pnext)
{
    static const VkDescriptorType mut_tex[2] = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER };
    static const VkDescriptorType mut_sto[2] = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
    ps[0] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SETS_PER_POOL };
    ps[1] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, SETS_PER_POOL * NVG_BIND_TEXTURE_COUNT };
    ps[2] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_SAMPLER, SETS_PER_POOL * NVG_BIND_SAMPLER_COUNT };
    ps[3] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, SETS_PER_POOL * NVG_BIND_STORAGE_COUNT };
    *pnext = NULL;
    if (!d->caps.texel_buffers) return;
    ps[1].type = ps[3].type = VK_DESCRIPTOR_TYPE_MUTABLE_EXT;
    for (int i = 0; i < 4; i++) ml[i] = (VkMutableDescriptorTypeListEXT){ 0, NULL };
    ml[1] = (VkMutableDescriptorTypeListEXT){ 2, mut_tex };
    ml[3] = (VkMutableDescriptorTypeListEXT){ 2, mut_sto };
    *mci = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, 4, ml };
    *pnext = mci;
}

static void chunk_destroy(struct nvg_device *d, struct chunk *k)
{
    d->vk.DestroyBuffer(d->dev, k->buffer, NULL);
    nvg_free(d->alloc, &k->al);
    free(k);
}
static void buf_unlist(struct nvg_device *d, struct nvg_buffer *b)
{
    struct nvg_buffer *last = d->bufs[--d->nbufs];
    d->bufs[b->reg] = last; last->reg = b->reg;
}
static void buffer_release(struct nvg_device *d, struct nvg_buffer *b)
{
    buf_unlist(d, b);
    struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
    nvg_hz_remove(h, b->rid);
    nvg_pq_hazards_unlock(d->pq);
    nvg_rid_free(d->rids, b->rid, 0);
    d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
    if (!b->foreign) nvg_free(d->alloc, &b->al);
    d->live_buffers--; d->live_bytes -= b->length;
    free(b);
}
/* done: nvg_pq_retired (the deferred releases count commits); phys: nvg_pq_completed (the rid table's values) */
static void collect_locked(struct nvg_device *d, uint64_t done, uint64_t phys)
{
    size_t w = 0;
    for (size_t i = 0; i < d->ndef; i++) {
        struct deferred *x = &d->def[i];
        if (x->until > done) { d->def[w++] = *x; continue; }
        if (x->kind == DEFER_BUFFER) buffer_release(d, x->buffer);
        else if (x->kind == DEFER_FN) {   /* run by run_ready, after d->mu is released */
            if (nvg_grow((void **)&d->ready, &d->capready, d->nready + 1, sizeof *d->ready)) { d->def[w++] = *x; continue; }
            d->ready[d->nready++] = *x;
        }
        else d->vk.DestroyPipeline(d->dev, x->pipeline, NULL);
    }
    d->ndef = w;
    nvg_rid_retire(d->rids, phys);
}
/* the package releases collect_locked found done, each run without d->mu (they may free memory, which takes it).
 * A release may defer another (a texture's release gives back its heap index, a view's drops its root): defer()
 * then calls run_ready again from inside the release. Draining there nested one frame set per ready release, and
 * a long list (WindowServer's mtl_dealloc queue freeing many textures at once, 17-dic) overflowed the stack. The
 * thread that is already draining leaves the new ones to its own loop: depth stays one release. */
static _Thread_local int run_ready_active;
static void run_ready(struct nvg_device *d)
{
    if (run_ready_active) return;
    run_ready_active = 1;
    for (;;) {
        pthread_mutex_lock(&d->mu);
        struct deferred x = { 0 };
        int have = d->nready > 0;
        if (have) x = d->ready[--d->nready];
        pthread_mutex_unlock(&d->mu);
        if (!have) break;
        x.fn(d, x.arg);
    }
    run_ready_active = 0;
}
void nvg_device_collect(struct nvg_device *d)
{
    pool_tune(d);
    uint64_t done = nvg_pq_retired(d->pq), phys = nvg_pq_completed(d->pq);
    pthread_mutex_lock(&d->mu);
    collect_locked(d, done, phys);
    pthread_mutex_unlock(&d->mu);
    run_ready(d);
}
static int defer(struct nvg_device *d, struct deferred x)
{
    /* every command buffer committed so far may use it, including ones the submit thread has not reached yet (their
     * physical value does not exist): wait for their commit numbers to retire, not for the physical timeline */
    x.until = nvg_pq_committed(d->pq);
    pthread_mutex_lock(&d->mu);
    int r = nvg_grow((void **)&d->def, &d->capdef, d->ndef + 1, sizeof *d->def);
    if (!r) d->def[d->ndef++] = x;
    uint64_t done = nvg_pq_retired(d->pq), phys = nvg_pq_completed(d->pq);
    collect_locked(d, done, phys);
    pthread_mutex_unlock(&d->mu);
    run_ready(d);
    return r;
}

/* ---- what the other nvg-core files extend the device with (nvg_device_internal.h) ------------------------------------ */
PFN_vkVoidFunction nvg_dev_proc(struct nvg_device *d, const char *name) { return d->gdpa(d->dev, name); }
PFN_vkVoidFunction nvg_dev_iproc(struct nvg_device *d, const char *name) { return d->gipa(d->instance, name); }
uint32_t nvg_dev_storage_type(const struct nvg_device *d, int storage)
{
    return storage == NVG_STORAGE_PRIVATE ? d->type_private : storage < 0 ? d->type_upload : d->type_shared;
}
/* A failed reservation is not final while releases are pending: frees wait for nvg_pq_retired, so VRAM that is already
 * dead can still be held. Collect and retry; if commits are still in flight, wait a bounded time (NVG_ALLOC_RETRY_MS,
 * default 250) for them to retire and collect again. Takes d->mu itself; the caller must not hold it. */
static int alloc_retry(struct nvg_device *d, uint32_t type, uint64_t size, uint64_t align, struct nvg_allocation *al, uint8_t **base)
{
    int e;
    pthread_mutex_lock(&d->mu);
    e = nvg_alloc(d->alloc, type, size, align, al);
    if (!e && base) *base = map_get(d, al->memory);
    pthread_mutex_unlock(&d->mu);
    if (!e || !d->pq) return e;
    struct timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    long budget = 250;
    const char *env = getenv("NVG_ALLOC_RETRY_MS");
    if (env) budget = atol(env);
    int tries = 0;
    for (;;) {
        nvg_device_collect(d);
        pthread_mutex_lock(&d->mu);
        e = nvg_alloc(d->alloc, type, size, align, al);
        if (!e && base) *base = map_get(d, al->memory);
        pthread_mutex_unlock(&d->mu);
        tries++;
        struct timespec t1; clock_gettime(CLOCK_MONOTONIC, &t1);
        long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
        if (!e) {
            fprintf(stderr, "nvg: allocation of %llu bytes (type %u) rescued after %ld ms and %d collections\n",
                    (unsigned long long)size, type, ms, tries);
#ifdef __APPLE__
            /* in WindowServer stderr goes nowhere: the unified log is where NVGMTLLog writes (os_log) */
            nvg_log("NVGMetal: allocation of %llu bytes (type %u) rescued after %ld ms and %d collections",
                   (unsigned long long)size, type, ms, tries);
#endif
            return 0;
        }
        if (ms >= budget || nvg_pq_retired(d->pq) >= nvg_pq_committed(d->pq)) {
            if (tries == 1 && ms < budget) continue;   /* collect once more after the last commit retired */
            return e;
        }
        nanosleep(&(struct timespec){ 0, 2000000 }, NULL);
    }
}
int nvg_dev_alloc_memory(struct nvg_device *d, uint32_t type, uint64_t size, uint64_t align, struct nvg_allocation *al, void **map)
{
    atomic_store_explicit(&d->mem_ms, mono_ms(), memory_order_relaxed);   /* the process is working: its pool is in use */
    uint8_t *base = NULL;
    int e = alloc_retry(d, type, size, align, al, &base);
    if (e) return e < 0 ? e : VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (map) *map = base ? base + al->offset : NULL;
    return 0;
}
/* MTLDevice.currentAllocatedSize: the bytes of every resource this device holds (buffers, textures, heaps), as the
 * allocator counts them. Engines that stream textures compare it with recommendedMaxWorkingSetSize: with buffers alone
 * (what it was) No Man's Sky never saw itself near the limit and filled the card while loading (final21: 7089 MiB in
 * 30337 allocations against a 5657 MiB budget, 277 refusals, the world never loaded). */
uint64_t nvg_device_allocated(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    const struct nvg_alloc_stats s = nvg_alloc_stats(d->alloc);
    pthread_mutex_unlock(&d->mu);
    return s.used_bytes;
}
void nvg_dev_mem_note(struct nvg_device *d, char *buf, size_t n)
{
    pthread_mutex_lock(&d->mu);
    const struct nvg_alloc_stats s = nvg_alloc_stats(d->alloc);
    const size_t ndef = d->ndef;
    pthread_mutex_unlock(&d->mu);
    /* releases waiting on the queue (a6618bb: VRAM already dead is held until its commit retires) */
    const unsigned long long com = d->pq ? (unsigned long long)nvg_pq_committed(d->pq) : 0, ret = d->pq ? (unsigned long long)nvg_pq_retired(d->pq) : 0;
    snprintf(buf, n, "in use %llu MiB in %llu allocations, %llu blocks (%llu MiB), %llu dedicated (%llu MiB); %zu releases "
             "deferred, queue committed %llu retired %llu",
             (unsigned long long)(s.used_bytes >> 20), (unsigned long long)s.allocations, (unsigned long long)s.blocks,
             (unsigned long long)(s.block_bytes >> 20), (unsigned long long)s.dedicated, (unsigned long long)(s.dedicated_bytes >> 20),
             ndef, com, ret);
}
void nvg_dev_free_memory(struct nvg_device *d, const struct nvg_allocation *al)
{
    pthread_mutex_lock(&d->mu);
    nvg_free(d->alloc, al);
    pthread_mutex_unlock(&d->mu);
}
int nvg_dev_defer_fn(struct nvg_device *d, void (*fn)(struct nvg_device *, void *), void *arg)
{
    struct deferred x = { 0 };
    x.kind = DEFER_FN; x.fn = fn; x.arg = arg;
    return defer(d, x);
}
void *nvg_dev_ext(struct nvg_device *d, int slot, void *(*make)(struct nvg_device *), void (*destroy)(struct nvg_device *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return NULL;
    pthread_mutex_lock(&d->mu);
    if (!d->ext[slot] && make && (d->ext[slot] = make(d))) d->ext_destroy[slot] = destroy;
    void *e = d->ext[slot];
    pthread_mutex_unlock(&d->mu);
    return e;
}
void *nvg_cmd_ext(struct nvg_cmd *c, int slot, void *(*make)(struct nvg_cmd *), void (*release)(struct nvg_cmd *, void *))
{
    if (slot < 0 || slot >= NVG_EXT_SLOTS) return NULL;
    if (!c->ext[slot] && make && (c->ext[slot] = make(c))) c->ext_free[slot] = release;
    return c->ext[slot];
}

void nvg_device_destroy(struct nvg_device *d)
{
    if (!d) return;
    idle_stop(d);   /* before the packages and the allocator it reaches */
    if (d->dev) d->vk.DeviceWaitIdle(d->dev);
    if (d->pq) {
        pthread_mutex_lock(&d->mu);
        collect_locked(d, UINT64_MAX, UINT64_MAX);
        pthread_mutex_unlock(&d->mu);
        run_ready(d);
        /* the packages' state, without d->mu (their destroy may free memory), users before what they use: apps and
         * presentation hold textures, textures and samplers hold heap slots (arguments), everything may hold events
         * (sync). After each one, the releases it queued run while the packages they return to still exist. A
         * package whose state was made again by a later release is destroyed in a further pass. */
        static const int order[] = { NVG_EXT_APPS, NVG_EXT_PRESENT, NVG_EXT_RENDER, NVG_EXT_TEXTURE, NVG_EXT_ARGS,
                                     NVG_EXT_SYNC, 6, 7 };
        _Static_assert(sizeof order / sizeof *order == NVG_EXT_SLOTS, "every slot in the destruction order");
        for (int pass = 0; pass < 4; pass++) {
            int any = 0;
            for (int j = 0; j < NVG_EXT_SLOTS; j++) {
                int i = order[j];
                if (!d->ext[i]) continue;
                /* the slot stays set while it is destroyed: the package's own calls find their state */
                if (d->ext_destroy[i]) d->ext_destroy[i](d, d->ext[i]);
                d->ext[i] = NULL;
                any = 1;
                pthread_mutex_lock(&d->mu);
                collect_locked(d, UINT64_MAX, UINT64_MAX);
                pthread_mutex_unlock(&d->mu);
                run_ready(d);
            }
            if (!any) break;
        }
        struct nvg_buffer *z = atomic_exchange(&d->zero_buf, NULL);
        if (z) {
            nvg_buffer_destroy(d, z);
            pthread_mutex_lock(&d->mu);
            collect_locked(d, UINT64_MAX, UINT64_MAX);
            pthread_mutex_unlock(&d->mu);
            run_ready(d);
        }
        pthread_mutex_lock(&d->mu);
        while (d->free_chunks) { struct chunk *k = d->free_chunks; d->free_chunks = k->next; chunk_destroy(d, k); }
        while (d->free_uses) { void *u = d->free_uses; memcpy(&d->free_uses, u, sizeof u); free(u); }
        pthread_mutex_unlock(&d->mu);
        nvg_pq_destroy(d->pq);
    }
    if (d->dev) {
        for (size_t i = 0; i < d->npools; i++) d->vk.DestroyDescriptorPool(d->dev, d->pools[i], NULL);
        for (size_t i = 0; i < d->nfree_dpools; i++) d->vk.DestroyDescriptorPool(d->dev, d->free_dpools[i], NULL);
        if (d->layout) d->vk.DestroyPipelineLayout(d->dev, d->layout, NULL);
        if (d->glayout) d->vk.DestroyPipelineLayout(d->dev, d->glayout, NULL);
        if (d->olayout) d->vk.DestroyPipelineLayout(d->dev, d->olayout, NULL);
        for (int s = 0; s < NVG_LAYOUT_STAGES; s++) if (d->set_layout[s]) d->vk.DestroyDescriptorSetLayout(d->dev, d->set_layout[s], NULL);
        if (d->heap_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->heap_layout, NULL);
        if (d->empty_layout) d->vk.DestroyDescriptorSetLayout(d->dev, d->empty_layout, NULL);
    }
    if (d->alloc) nvg_allocator_destroy(d->alloc);
    if (d->rids) nvg_rid_table_destroy(d->rids);
    if (d->dev) d->vk.DestroyDevice(d->dev, NULL);
    if (d->instance && !d->instance_borrowed) d->vk.DestroyInstance(d->instance, NULL);
    free(d->pools); free(d->maps); free(d->def); free(d->ready); free(d->free_dpools);
    pthread_mutex_destroy(&d->mu);
    pthread_mutex_destroy(&d->rmu);
    pthread_mutex_destroy(&d->smu);
    pthread_mutex_destroy(&d->imu);
    pthread_cond_destroy(&d->icv);
    for (size_t i = 0; i < d->nrmem; i++) fd_close_(d, d->rmem[i].fd);
    free(d->rmem); free(d->bufs); free(d->info_app);
    free(d);
}

const struct nvg_device_caps *nvg_device_caps(const struct nvg_device *d) { return &d->caps; }
VkInstance nvg_device_instance(const struct nvg_device *d) { return d->instance; }
VkPhysicalDevice nvg_device_physical(const struct nvg_device *d) { return d->phys; }
VkDevice nvg_device_vk(const struct nvg_device *d) { return d->dev; }
PFN_vkGetDeviceProcAddr nvg_device_gdpa(const struct nvg_device *d) { return d->gdpa; }
struct nvg_pq *nvg_device_queue(struct nvg_device *d) { return d->pq; }
VkPipelineLayout nvg_device_compute_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                           const VkPushConstantRange **push)
{
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_COMPUTE]; sets[1] = &d->empty_info; sets[2] = &d->heap_info; }
    if (push) *push = &d->push;
    return d->layout;
}
VkPipelineLayout nvg_device_graphics_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                            const VkPushConstantRange **push)
{
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_VERTEX]; sets[1] = &d->set_info[NVG_LAYOUT_FRAGMENT]; sets[2] = &d->heap_info; }
    if (push) *push = &d->gpush;
    return d->glayout;
}
VkPipelineLayout nvg_device_object_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[4],
                                          const VkPushConstantRange **push)
{
    if (!d->olayout) return VK_NULL_HANDLE;
    if (sets) { sets[0] = &d->set_info[NVG_LAYOUT_VERTEX]; sets[1] = &d->set_info[NVG_LAYOUT_FRAGMENT]; sets[2] = &d->heap_info; sets[3] = &d->set_info[NVG_LAYOUT_OBJECT]; }
    if (push) *push = &d->opush;
    return d->olayout;
}
VkDescriptorSetLayout nvg_device_heap_layout(const struct nvg_device *d) { return d->heap_layout; }
VkDescriptorSetLayout nvg_device_set_layout(const struct nvg_device *d, int stage)
{
    return stage >= 0 && stage < NVG_LAYOUT_STAGES ? d->set_layout[stage] : VK_NULL_HANDLE;
}

/* ---- buffers ------------------------------------------------------------------------------------------------------- */
static uint32_t args_null_writes(struct nvg_device *d, VkDescriptorSet set, VkWriteDescriptorSet w[3],
                                 VkDescriptorImageInfo tex[NVG_BIND_TEXTURE_COUNT], VkDescriptorImageInfo smp[NVG_BIND_SAMPLER_COUNT]);
/* B5: a buffer of the recover mode can be bound to exported memory and made again at its address (capture: 0 for a new
 * one, its opaque capture address to make it again) */
struct buf_ci { VkBufferCreateInfo bi; VkExternalMemoryBufferCreateInfo ext; VkBufferOpaqueCaptureAddressCreateInfo cap; };
static void buffer_info(const struct nvg_device *d, uint64_t length, VkBufferUsageFlags usage, uint64_t capture, struct buf_ci *c)
{
    c->bi = (VkBufferCreateInfo){ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, length, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (!d->recover) return;
    c->cap = (VkBufferOpaqueCaptureAddressCreateInfo){ VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO, NULL, capture };
    c->ext = (VkExternalMemoryBufferCreateInfo){ VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, capture ? &c->cap : NULL,
                                                 VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    c->bi.pNext = &c->ext;
    if (d->recover == 1) c->bi.flags |= VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT;
}
static uint64_t buffer_capture(const struct nvg_device *d, VkBuffer b)
{
    if (d->recover != 1) return 0;
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b };
    return d->buf_capture(d->dev, &ai);
}
static VkResult make_buffer(struct nvg_device *d, uint64_t length, uint32_t type, VkBufferUsageFlags usage, VkBuffer *buf,
                            struct nvg_allocation *al, void **map, VkDeviceAddress *addr)
{
    struct buf_ci ci; buffer_info(d, length, usage, 0, &ci);
    VkResult r = d->vk.CreateBuffer(d->dev, &ci.bi, NULL, buf);
    if (r) return r;
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, *buf, &mr);
    if (!(mr.memoryTypeBits >> type & 1)) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return VK_ERROR_FEATURE_NOT_PRESENT; }
    uint8_t *base = NULL;
    /* the soft VRAM gate, as images (nvg_texture.c): with the card near full the buffer goes to system memory below,
     * leaving room for the next process's channel; system memory failing too, the card is asked after all */
    const int gated = nvg_dev_vram_gate(d, type, mr.size);
    int e = gated ? VK_ERROR_OUT_OF_DEVICE_MEMORY : alloc_retry(d, type, mr.size, mr.alignment, al, &base);
    if (e && nvg_dev_type_device_local(d, type)) {
        /* the card is full (another process, or the app past its budget): as images do (nvg_texture.c) and as Metal
         * does on a discrete GPU, the buffer goes to system memory with the same host access, slower but there, instead
         * of newBuffer returning nil (No Man's Sky, reinicio12: 290 refusals and its own GPU-hang loop, frozen) */
        const VkMemoryPropertyFlags host = d->mem.memoryTypes[type].propertyFlags &
                                           (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        const int sys = nvg_dev_pick_type(d, mr.memoryTypeBits, host, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (sys >= 0 && !nvg_dev_type_device_local(d, (uint32_t)sys) && !(e = alloc_retry(d, (uint32_t)sys, mr.size, mr.alignment, al, &base))) {
            static _Atomic unsigned spilled;
            const unsigned k = atomic_fetch_add(&spilled, 1);
            if (k < 8 || !(k & (k + 1))) {
                fprintf(stderr, "nvg: buffer of %llu bytes SPILLED to system memory (type %u -> %d): %s (%u so far)\n",
                        (unsigned long long)mr.size, type, sys, gated ? "soft VRAM gate" : "VRAM refused it", k + 1);
#ifdef __APPLE__
                nvg_log("NVGMetal: buffer of %llu bytes SPILLED to system memory (type %u -> %d): %s (%u so far)",
                        (unsigned long long)mr.size, type, sys, gated ? "soft VRAM gate" : "VRAM refused it", k + 1);
#endif
            }
        }
        if (e && gated) e = alloc_retry(d, type, mr.size, mr.alignment, al, &base);
    }
    if (e) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return e < 0 ? (VkResult)e : VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    r = d->vk.BindBufferMemory(d->dev, *buf, nvg_dev_memory(d, al->memory), al->offset);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY) {   /* K1 reinicio22: room first (collect, the pool's blocks), the same bind again */
        nvg_dev_make_room(d);
        r = d->vk.BindBufferMemory(d->dev, *buf, nvg_dev_memory(d, al->memory), al->offset);
    }
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && nvg_dev_type_device_local(d, al->memory_type)) {
        /* the bind itself needs VRAM the card no longer has: the buffer goes to system memory, as above */
        const VkMemoryPropertyFlags host = d->mem.memoryTypes[al->memory_type].propertyFlags &
                                           (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        const int sys = nvg_dev_pick_type(d, mr.memoryTypeBits, host, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        struct nvg_allocation al2; uint8_t *b2 = NULL;
        if (sys >= 0 && !nvg_dev_type_device_local(d, (uint32_t)sys) && !alloc_retry(d, (uint32_t)sys, mr.size, mr.alignment, &al2, &b2)) {
            if (!(r = d->vk.BindBufferMemory(d->dev, *buf, nvg_dev_memory(d, al2.memory), al2.offset))) {
                pthread_mutex_lock(&d->mu); nvg_free(d->alloc, al); pthread_mutex_unlock(&d->mu);
                *al = al2; base = b2;
                fprintf(stderr, "nvg: buffer of %llu bytes SPILLED to system memory: its bind was refused\n", (unsigned long long)mr.size);
            } else { pthread_mutex_lock(&d->mu); nvg_free(d->alloc, &al2); pthread_mutex_unlock(&d->mu); }
        }
    }
    if (r) {
        if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY)
            fprintf(stderr, "nvg: buffer of %llu bytes: bind refused (%d) after making room, in video and system memory\n",
                    (unsigned long long)mr.size, r);
        d->vk.DestroyBuffer(d->dev, *buf, NULL);
        pthread_mutex_lock(&d->mu); nvg_free(d->alloc, al); pthread_mutex_unlock(&d->mu);
        return r;
    }
    *map = base ? base + al->offset : NULL;
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, *buf };
    *addr = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    return VK_SUCCESS;
}

#define BUFFER_USAGE (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | \
                      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | \
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)

static int buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, int zero, struct nvg_buffer **out);

int nvg_buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, struct nvg_buffer **out)
{
    return buffer_create(d, length, storage, 1, out);
}

/* A shared buffer whose every byte the caller writes before anything reads it (a staging copy): no zero fill, which in
 * WindowServer cost a tenth of its CPU when the P3 route staged every plane. Bytes of an earlier buffer of this process
 * may be there until the caller writes them. */
int nvg_buffer_create_staging(struct nvg_device *d, uint64_t length, struct nvg_buffer **out)
{
    return buffer_create(d, length, NVG_STORAGE_SHARED, 0, out);
}

static int buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, int zero, struct nvg_buffer **out)
{
    *out = NULL;
    if (!length || storage > NVG_STORAGE_PRIVATE) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = storage;
    uint32_t type = storage == NVG_STORAGE_PRIVATE ? d->type_private : d->type_shared;
    VkResult r = make_buffer(d, length, type, BUFFER_USAGE | d->extra_usage, &b->buffer, &b->al, &b->contents, &b->address);
    if (r) { free(b); return r; }
    b->capture = buffer_capture(d, b->buffer);
    if (storage == NVG_STORAGE_PRIVATE) b->contents = NULL;   /* mapped on a unified-memory device; Metal gives none */
    if (zero && b->contents) memset(b->contents, 0, length);   /* suballocated: an earlier buffer's bytes may be there */
    if ((r = nvg_dev_buffer_register(d, b))) return r;
    /* Private memory is not mapped: a range reused from an earlier buffer of this process keeps its bytes. Metal does
     * not promise zeroed Private buffers, and nothing of another process can be there (new driver memory is zero). */
    *out = b;
    return 0;
}

/* the rid and hazard entry of a new buffer; on failure the buffer and (unless foreign) its memory are released */
int nvg_dev_buffer_register(struct nvg_device *d, struct nvg_buffer *b)
{
    uint64_t length = b->length;
    pthread_mutex_lock(&d->mu);
    b->rid = nvg_rid_alloc(d->rids, b);
    if (b->rid && nvg_grow((void **)&d->bufs, &d->capbufs, d->nbufs + 1, sizeof *d->bufs)) { nvg_rid_free(d->rids, b->rid, 0); b->rid = 0; }
    if (b->rid) { d->live_buffers++; d->live_bytes += length; b->reg = (uint32_t)d->nbufs; d->bufs[d->nbufs++] = b; }
    pthread_mutex_unlock(&d->mu);
    int hz = -1;
    if (b->rid) {
        struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
        hz = nvg_hz_add_buffer(h, b->rid);
        nvg_pq_hazards_unlock(d->pq);
    }
    if (hz) {
        pthread_mutex_lock(&d->mu);
        if (b->rid) { nvg_rid_free(d->rids, b->rid, 0); d->live_buffers--; d->live_bytes -= length; buf_unlist(d, b); }
        if (!b->foreign) nvg_free(d->alloc, &b->al);
        pthread_mutex_unlock(&d->mu);
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
        free(b);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return 0;
}

int nvg_buffer_create_on_memory(struct nvg_device *d, VkDeviceMemory memory, uint64_t offset, uint64_t length,
                                uint32_t storage, void *map, struct nvg_buffer **out)
{
    *out = NULL;
    if (!length || !memory || storage > NVG_STORAGE_PRIVATE) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = storage; b->foreign = 1;
    b->al.memory = (uint64_t)memory; b->al.offset = offset; b->al.size = length;
    /* B5: rebuildable only on the allocator's memory (a heap's); an import (IOSurface, host pointer) is its owner's */
    struct buf_ci ci; buffer_info(d, length, BUFFER_USAGE | d->extra_usage, 0, &ci);
    if (d->recover && !rmem_has(d, (uint64_t)memory)) { ci.bi.pNext = NULL; ci.bi.flags = 0; }
    VkResult r = d->vk.CreateBuffer(d->dev, &ci.bi, NULL, &b->buffer);
    if (r) { free(b); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, b->buffer, &mr);
    if ((mr.alignment && offset % mr.alignment) || (r = d->vk.BindBufferMemory(d->dev, b->buffer, nvg_dev_memory(d, (uint64_t)memory), offset))) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        return r ? r : -1;
    }
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    b->contents = storage == NVG_STORAGE_PRIVATE ? NULL : map;
    b->capture = ci.bi.flags ? buffer_capture(d, b->buffer) : 0;
    if ((r = nvg_dev_buffer_register(d, b))) return r;
    *out = b;
    return 0;
}

void nvg_buffer_destroy(struct nvg_device *d, struct nvg_buffer *b)
{
    if (!b) return;
    if (defer(d, (struct deferred){ .kind = DEFER_BUFFER, .buffer = b })) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        pthread_mutex_lock(&d->mu); buffer_release(d, b); pthread_mutex_unlock(&d->mu);
    }
}

uint64_t nvg_dev_zero_address(struct nvg_device *d)
{
    struct nvg_buffer *z = atomic_load(&d->zero_buf);
    if (z) return z->address;
    if (__atomic_load_n(&d->zero_failed, __ATOMIC_RELAXED)) return 0;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;   /* one maker at a time; nvg_buffer_create takes d->mu */
    pthread_mutex_lock(&mu);
    if (!(z = atomic_load(&d->zero_buf)) && !d->zero_failed) {
        if (nvg_buffer_create(d, NVG_ZERO_BUFFER_BYTES, NVG_STORAGE_SHARED, &z) || !z || !z->address) {
            if (z) nvg_buffer_destroy(d, z);
            z = NULL;
            __atomic_store_n(&d->zero_failed, 1, __ATOMIC_RELAXED);
        } else {
            memset(z->contents, 0, NVG_ZERO_BUFFER_BYTES);   /* Shared starts zeroed; said again, it is what the table relies on */
            atomic_store(&d->zero_buf, z);
        }
    }
    pthread_mutex_unlock(&mu);
    return z ? z->address : 0;
}

void nvg_table_fill_unbound(struct nvg_cmd *c, uint64_t *table, uint64_t *count)
{
    uint64_t z = 0, n = 0;
    for (uint32_t i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++) {
        if (table[i]) continue;
        if (!z && !(z = nvg_dev_zero_address(c->d))) return;   /* none: the entries stay 0, as before */
        table[i] = z; n++;
    }
    if (count) *count += n;
}

int nvg_buffer_requirements(struct nvg_device *d, uint64_t length, uint64_t *size, uint64_t *align)
{
    if (!length) return -1;
    struct buf_ci ci; buffer_info(d, length, BUFFER_USAGE | d->extra_usage, 0, &ci);
    VkDeviceBufferMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS, NULL, &ci.bi };
    VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    d->vk.GetDeviceBufferMemoryRequirements(d->dev, &q, &r);
    *size = r.memoryRequirements.size; *align = r.memoryRequirements.alignment;
    return 0;
}

struct nvg_buffer_stats nvg_buffer_stats(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    struct nvg_buffer_stats s = { d->live_buffers, 0, d->live_bytes };
    for (size_t i = 0; i < d->ndef; i++) s.parked += d->def[i].kind == DEFER_BUFFER;
    pthread_mutex_unlock(&d->mu);
    return s;
}

/* ---- kernels ------------------------------------------------------------------------------------------------------- */
struct nvg_kernel *nvg_kernel_create(struct nvg_device *d, nvg_kernel_build_fn build, void *ctx, uint32_t static_tg_bytes)
{
    struct nvg_kernel *k = calloc(1, sizeof *k);
    if (!k) return NULL;
    k->d = d; k->build = build; k->ctx = ctx; k->static_tg = static_tg_bytes;
    pthread_mutex_init(&k->mu, NULL);
    pthread_mutex_lock(&d->mu);
    k->knext = d->kernels; if (d->kernels) d->kernels->kprev = k; d->kernels = k;
    pthread_mutex_unlock(&d->mu);
    return k;
}
void nvg_kernel_destroy(struct nvg_device *d, struct nvg_kernel *k)
{
    if (!k) return;
    pthread_mutex_lock(&d->mu);
    if (k->kprev) k->kprev->knext = k->knext; else d->kernels = k->knext;
    if (k->knext) k->knext->kprev = k->kprev;
    pthread_mutex_unlock(&d->mu);
    for (unsigned i = 0; i < k->n; i++)
        if (defer(d, (struct deferred){ .kind = DEFER_PIPELINE, .pipeline = k->v[i].pipe })) {
            d->vk.DeviceWaitIdle(d->dev);
            d->vk.DestroyPipeline(d->dev, k->v[i].pipe, NULL);
        }
    pthread_mutex_destroy(&k->mu);
    free(k->v);
    free(k);
}
VkResult nvg_kernel_variant(struct nvg_kernel *k, const uint32_t local[3], const uint32_t *tg_len, VkPipeline *out)
{
    const struct nvg_device_caps *c = &k->d->caps;
    uint32_t tg[NVG_TG_SLOTS] = { 0 };
    uint64_t tgb = k->static_tg;
    if (tg_len) memcpy(tg, tg_len, sizeof tg);
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++) tgb += tg[i];
    if (!local[0] || !local[1] || !local[2] || local[0] > c->max_group_size[0] || local[1] > c->max_group_size[1] ||
        local[2] > c->max_group_size[2] || (uint64_t)local[0] * local[1] * local[2] > c->max_threads_per_group ||
        tgb > c->max_threadgroup_memory)
        return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&k->mu);
    for (unsigned i = 0; i < k->n; i++)
        if (!memcmp(k->v[i].local, local, sizeof k->v[i].local) && !memcmp(k->v[i].tg, tg, sizeof tg)) {
            *out = k->v[i].pipe;
            pthread_mutex_unlock(&k->mu);
            return VK_SUCCESS;
        }
    VkResult r = VK_ERROR_OUT_OF_HOST_MEMORY;
    if (k->n == k->cap) {
        unsigned cap = k->cap ? k->cap * 2 : 16;
        struct variant *v = realloc(k->v, cap * sizeof *v);
        if (v) { k->v = v; k->cap = cap; }
    }
    if (k->n < k->cap && !(r = k->build(k->ctx, k->d->layout, local, tg, out))) {
        struct variant *v = &k->v[k->n++];
        memcpy(v->local, local, sizeof v->local); memcpy(v->tg, tg, sizeof tg); v->pipe = *out;
    }
    pthread_mutex_unlock(&k->mu);
    return r;
}
unsigned nvg_kernel_variant_count(const struct nvg_kernel *k) { return k->n; }
void nvg_device_set_vis_sum_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->vis_sum_kernel = k; }
void nvg_device_set_icb_gather_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->icb_gather_kernel = k; }
void nvg_device_set_icb_gather_compute_kernel(struct nvg_device *d, struct nvg_kernel *k) { d->icb_gather_compute_kernel = k; }

/* ---- regions ------------------------------------------------------------------------------------------------------- */
unsigned nvg_dispatch_regions(const uint32_t threads[3], const uint32_t tg[3], struct nvg_region out[8])
{
    uint32_t full[3], rem[3];
    for (int i = 0; i < 3; i++) {
        if (!threads[i] || !tg[i]) return 0;
        full[i] = threads[i] / tg[i]; rem[i] = threads[i] % tg[i];
    }
    unsigned n = 0;
    for (unsigned m = 0; m < 8; m++) {   /* bit i: the edge part of dimension i */
        struct nvg_region r;
        int empty = 0;
        for (int i = 0; i < 3; i++) {
            int edge = m >> i & 1;
            if (edge ? !rem[i] : !full[i]) { empty = 1; break; }
            r.local[i] = edge ? rem[i] : tg[i];
            r.groups[i] = edge ? 1 : full[i];
            r.group_base[i] = edge ? full[i] : 0;
            r.thread_base[i] = edge ? full[i] * tg[i] : 0;
        }
        if (!empty) out[n++] = r;
    }
    return n;
}
void nvg_dispatch_push(const struct nvg_region *r, const uint32_t threads[3], const uint32_t groups_total[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = threads[i];               /* bit 31 clear: the value itself, not "groups x n" */
        w[3 + i] = r->thread_base[i];
        w[6 + i] = r->group_base[i];
        w[9 + i] = groups_total[i];
    }
}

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
    pthread_mutex_destroy(&n->smu); pthread_mutex_destroy(&n->imu); pthread_cond_destroy(&n->icv);
    free(n->pools); free(n->maps); free(n->def); free(n->ready); free(n->free_dpools); free(n->rmem); free(n->bufs); free(n->info_app);
    free(n);
}

static int rebuild_locked(struct nvg_device *d, char *why, size_t why_len);
/* one rebuild or one idle tick at a time: the tick reaches the packages and the allocator a rebuild moves */
int nvg_device_rebuild(struct nvg_device *d, char *why, size_t why_len)
{
    pthread_mutex_lock(&d->smu);
    const int r = rebuild_locked(d, why, why_len);
    pthread_mutex_unlock(&d->smu);
    return r;
}
static int rebuild_locked(struct nvg_device *d, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    if (!nvg_pq_lost(d->pq)) return 1;
    if (!d->recover) { nvg_say(why, why_len, "device lost; rebuild off (NVG_RECOVER=1)"); return -1; }
    if (atomic_load(&d->recover_off)) { nvg_say(why, why_len, "device lost; rebuild off: the card was full and plain memory was used"); return -1; }
    pthread_mutex_lock(&d->mu);
    int open = 0;
    for (struct nvg_cmd *c = d->cmds; c && !open; c = c->cnext) open = nvg_cb_status(c->cb) < NVG_CB_COMMITTED;
    int slot = -1;
    for (int i = 0; i < NVG_EXT_SLOTS && slot < 0; i++) if (d->ext[i] && (!d->ext_detach[i] || !d->ext_attach[i])) slot = i;
    pthread_mutex_unlock(&d->mu);
    if (open) { nvg_say(why, why_len, "a command buffer is still being recorded"); return -1; }
    if (slot >= 0) { nvg_say(why, why_len, "package slot %d cannot be rebuilt", slot); return -1; }
    for (int i = 0; i < NVG_EXT_SLOTS; i++)
        if (d->ext[i] && d->ext_can[i] && !d->ext_can[i](d, d->ext[i], why, why_len)) return -1;
    PFN_vkGetMemoryFdKHR get_fd = (PFN_vkGetMemoryFdKHR)d->gdpa(d->dev, "vkGetMemoryFdKHR");
    if (!get_fd) { nvg_say(why, why_len, "no vkGetMemoryFdKHR"); return -1; }
    /* 1. what is still queued ends in error; every deferred release runs (they name objects of the lost device) */
    nvg_pq_wait_idle_lost(d->pq, d->vk.DeviceWaitIdle);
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
    pthread_mutex_lock(&d->rmu);
    for (size_t i = 0; i < nm; i++) d->vk.FreeMemory(d->dev, d->rmem[i].cur, NULL);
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
            if (p != m->map && !(d->cpu_rebind && !d->cpu_rebind((uint64_t)(uintptr_t)m->map, (uint64_t)(uintptr_t)p, m->size))) {
                /* the old address cannot show it: CPU pointers move (host tests; a rebuild without the facade's entry) */
                for (size_t k = 0; k < d->nmaps; k++) if (d->maps[k].memory == m->key) d->maps[k].ptr = p;
                for (size_t k = 0; k < d->nbufs; k++) {
                    struct nvg_buffer *b = d->bufs[k];
                    if (!b->foreign && b->al.memory == m->key && b->contents) b->contents = (uint8_t *)p + b->al.offset;
                }
                m->map = p;
            }
        }
    }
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
    if (r) { nvg_say(why, why_len, "queue: %d", r); return -1; }
    pthread_mutex_lock(&d->mu);
    for (size_t i = 0; i < d->nbufs && !bad; i++) {
        struct nvg_buffer *b = d->bufs[i];
        if (b->foreign && !rmem_has(d, b->al.memory)) continue;   /* an import's: its owner makes it again */
        struct buf_ci ci; buffer_info(d, b->length, BUFFER_USAGE | d->extra_usage, b->capture, &ci);
        VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, VK_NULL_HANDLE };
        if (d->vk.CreateBuffer(d->dev, &ci.bi, NULL, &b->buffer) ||
            d->vk.BindBufferMemory(d->dev, b->buffer, nvg_dev_memory(d, b->al.memory), b->al.offset)) { bad = 1; break; }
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
    fprintf(stderr, "nvg: device rebuilt (generation %u, %zu memories, %zu buffers)\n", d->generation, nm, d->nbufs);
#ifdef __APPLE__
    nvg_log("NVGMetal: device rebuilt after a loss (generation %u, %zu memories, %zu buffers)", d->generation, nm, d->nbufs);
#endif
    return 0;
}
