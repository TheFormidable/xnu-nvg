/*
 * NVGDisplay: BAR1 physical ranges of KAPI vidmem for NVGFramebuffer (include/nvgd_display.h). This is glue outside
 * the NVKMS core, the XNU counterpart of what nvidia-drm does on Linux in __nv_drm_gem_nvkms_map /
 * __nv_drm_gem_nvkms_memory_free: map the allocation for USER access through KAPI's mapMemory, which the
 * unmodified RM answers with the bus address of the BAR1 window (os.c osMapPciMemoryAreaUser: NVKMS's RM client is
 * a kernel client with no file, so no mmap context is recorded and the address is returned as is), and hold the GC6
 * blocker while that mapping can be reached from outside the kernel, as KAPI's MapMemory asks of USER mappings.
 *
 * Only KAPI functions are called; struct NvKmsKapiMemory and NvKmsKapiDevice are read (size, isVidmem,
 * isContiguous, coherentGpuMemory: there is no KAPI getter for them) and never written.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvidia-modeset-os-interface.h"
#include "nvkms-kapi.h"
#include "nvkms-kapi-internal.h"
#include "nvUnixVersion.h"
#include "nvkms-kapi-notifiers.h"
#include "nvkms-sync.h"
#include "nvgd_display.h"
#include "nvgd_fb.h"

#define NVGD_FB_MAX 64   /* framebuffer memories mapped at once (heads x swap chain x console); 16 could fill */

struct nvgd_fb_map {
    struct NvKmsKapiDevice *device;
    struct NvKmsKapiMemory *memory;
    NvU32                   hRmHandle;  /* with device and memory: a freed and reused NvKmsKapiMemory is not matched */
    void                   *addr;       /* what mapMemory(USER) returned: the BAR1 bus address */
    NvU32                   refs;
};

static struct {
    nvkms_sema_handle_t            *lock;
    struct NvKmsKapiFunctionsTable  kapi;
    struct nvgd_fb_map              map[NVGD_FB_MAX];
    NvU32                           live;
} fb;

static void fb_log(int level, const char *what, const struct nvgd_fb_map *m)
{
    char msg[160];

    nvkms_snprintf(msg, sizeof(msg), "BAR1 %s: memory %p handle 0x%x refs %u", what,
                   m != NULL ? (void *)m->memory : NULL, m != NULL ? m->hRmHandle : 0u, m != NULL ? m->refs : 0u);
    nvkms_log(level, "", msg);
}

int nvgd_fb_init(void)
{
    nvkms_memset(&fb, 0, sizeof(fb));
    fb.kapi.versionString = NV_VERSION_STRING;
    if (!nvKmsKapiGetFunctionsTable(&fb.kapi))
        return -1;
    fb.lock = nvkms_sema_alloc();
    return fb.lock != NULL ? 0 : -1;
}

void nvgd_fb_fini(void)
{
    NvU32 i;

    if (fb.lock == NULL)
        return;
    /* every device is gone by now (NVGFramebuffer stopped first), so a mapping still listed cannot be unmapped
     * here: its RM client freed it. Report it: it is a missing nvg_display_mem_bar1_put. */
    for (i = 0; i < NVGD_FB_MAX; i++)
        if (fb.map[i].refs != 0)
            fb_log(NVKMS_LOG_LEVEL_WARN, "mapping never put", &fb.map[i]);
    nvkms_sema_free(fb.lock);
    nvkms_memset(&fb, 0, sizeof(fb));
}

NvU32 nvgd_fb_live(void)
{
    return __atomic_load_n(&fb.live, __ATOMIC_RELAXED);
}

static struct nvgd_fb_map *fb_find(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory)
{
    NvU32 i;

    for (i = 0; i < NVGD_FB_MAX; i++)
        if (fb.map[i].refs != 0 && fb.map[i].device == device && fb.map[i].memory == memory &&
            fb.map[i].hRmHandle == memory->hRmHandle)
            return &fb.map[i];
    return NULL;
}

int nvg_display_flip_notifier(void *ctx, struct NvKmsKapiDevice *device, NvU32 head, NvU32 layer, int op, NvU64 *ts)
{
    struct nvKmsParsedNotifier n;
    NvU32 cur;

    (void)ctx;
    if (ts != NULL)
        *ts = 0;
    if (device == NULL || head >= NVKMS_KAPI_MAX_HEADS || layer >= NVKMS_MAX_LAYERS_PER_HEAD ||
        layer >= NVKMS_KAPI_LAYER_MAX || device->notifier.pLinearAddress == NULL)
        return -1;
    cur = device->layerState[head][layer].currFlipNotifierIndex;
    if (op == 0) {
        nvKmsResetNotifier(NVKMS_KAPI_NOTIFIER_INDEX(head, layer, NVKMS_KAPI_INC_NOTIFIER_INDEX(cur)),
                           device->notifier.pLinearAddress);
        return 0;
    }
    if (op != 1)
        return -1;
    nvKmsParseNotifier(NVKMS_KAPI_NOTIFIER_INDEX(head, layer, cur), device->notifier.pLinearAddress, &n);
    if (n.status != NVKMS_NOTIFIER_STATUS_FINISHED)
        return 0;
    if (ts != NULL && n.timeStampValid)
        *ts = n.timeStamp;
    return 1;
}

NvBool nvg_display_mem_rm(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory,
                          NvU32 *hClient, NvU32 *hMemory)
{
    if (device == NULL || memory == NULL || hClient == NULL || hMemory == NULL ||
        device->hRmClient == 0 || memory->hRmHandle == 0)
        return NV_FALSE;
    *hClient = device->hRmClient;
    *hMemory = memory->hRmHandle;
    return NV_TRUE;
}

NvBool nvg_display_mem_bar1(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory,
                            NvU64 *phys, NvU64 *len)
{
    struct nvgd_fb_map *m;
    void *addr = NULL;
    NvU32 i;

    if (device == NULL || memory == NULL || phys == NULL || len == NULL || fb.lock == NULL)
        return NV_FALSE;
    /* nvidia-drm: only vidmem has a BAR1 range; on coherent-memory GPUs only a contiguous allocation maps to one
     * physical range */
    if (!memory->isVidmem)
        return NV_FALSE;
    if (device->coherentGpuMemory && !memory->isContiguous) {
        fb_log(NVKMS_LOG_LEVEL_WARN, "refused, not contiguous on a coherent GPU", NULL);
        return NV_FALSE;
    }

    nvkms_sema_down(fb.lock);
    m = fb_find(device, memory);
    if (m != NULL) {
        m->refs++;
        goto done;
    }
    for (i = 0; i < NVGD_FB_MAX && fb.map[i].refs != 0; i++)
        ;
    if (i == NVGD_FB_MAX) {
        nvkms_sema_up(fb.lock);
        fb_log(NVKMS_LOG_LEVEL_ERROR, "refused, table full", NULL);
        return NV_FALSE;
    }
    if (!fb.kapi.mapMemory(device, memory, NVKMS_KAPI_MAPPING_TYPE_USER, &addr) || addr == NULL) {
        if (addr != NULL)
            fb.kapi.unmapMemory(device, memory, NVKMS_KAPI_MAPPING_TYPE_USER, addr);
        nvkms_sema_up(fb.lock);
        fb_log(NVKMS_LOG_LEVEL_ERROR, "the RM refused the mapping", NULL);
        return NV_FALSE;
    }
    /* KAPI: USER mappings must keep the GPU out of GC6 while they can be reached (nvidia-drm does this per mmap) */
    if (!fb.kapi.gc6BlockerRefCntInc(device)) {
        fb.kapi.unmapMemory(device, memory, NVKMS_KAPI_MAPPING_TYPE_USER, addr);
        nvkms_sema_up(fb.lock);
        fb_log(NVKMS_LOG_LEVEL_ERROR, "refused, GC6 blocker not taken", NULL);
        return NV_FALSE;
    }
    m = &fb.map[i];
    m->device = device;
    m->memory = memory;
    m->hRmHandle = memory->hRmHandle;
    m->addr = addr;
    m->refs = 1;
    __atomic_add_fetch(&fb.live, 1, __ATOMIC_RELAXED);
done:
    *phys = (NvU64)(NvUPtr)m->addr;
    *len = memory->size;
    nvkms_sema_up(fb.lock);
    return NV_TRUE;
}

void nvg_display_mem_bar1_put(struct NvKmsKapiDevice *device, struct NvKmsKapiMemory *memory)
{
    struct nvgd_fb_map *m, gone;

    if (device == NULL || memory == NULL || fb.lock == NULL)
        return;
    nvkms_sema_down(fb.lock);
    m = fb_find(device, memory);
    if (m == NULL) {
        nvkms_sema_up(fb.lock);
        fb_log(NVKMS_LOG_LEVEL_WARN, "put without a mapping", NULL);
        return;
    }
    if (--m->refs != 0) {
        nvkms_sema_up(fb.lock);
        return;
    }
    gone = *m;
    fb.kapi.gc6BlockerRefCntDec(device);
    fb.kapi.unmapMemory(device, memory, NVKMS_KAPI_MAPPING_TYPE_USER, gone.addr);
    nvkms_memset(m, 0, sizeof(*m));
    __atomic_sub_fetch(&fb.live, 1, __ATOMIC_RELAXED);
    nvkms_sema_up(fb.lock);
}

#if defined(NVGD_HOST_TEST)
void nvgd_fb_test_set_kapi(const struct NvKmsKapiFunctionsTable *t)
{
    fb.kapi.mapMemory = t->mapMemory;
    fb.kapi.unmapMemory = t->unmapMemory;
    fb.kapi.gc6BlockerRefCntInc = t->gc6BlockerRefCntInc;
    fb.kapi.gc6BlockerRefCntDec = t->gc6BlockerRefCntDec;
}
#endif
