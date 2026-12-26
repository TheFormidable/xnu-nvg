/* NVGVideo internals shared by the decode (nvg_video.c) and encode (nvg_venc.c) backends. GPL-3.0-only. */
#ifndef NVG_VIDEO_PRIV_H
#define NVG_VIDEO_PRIV_H
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include "nvg_video.h"

#define INSTANCE_FNS(X) \
    X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceQueueFamilyProperties2) \
    X(GetPhysicalDeviceMemoryProperties) X(EnumerateDeviceExtensionProperties) X(GetPhysicalDeviceFeatures2) \
    X(GetPhysicalDeviceVideoCapabilitiesKHR) X(GetPhysicalDeviceVideoFormatPropertiesKHR) X(CreateDevice) X(GetDeviceProcAddr) \
    X(GetPhysicalDeviceProperties2)
#define DEVICE_FNS(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(CreateVideoSessionKHR) X(DestroyVideoSessionKHR) X(GetVideoSessionMemoryRequirementsKHR) \
    X(BindVideoSessionMemoryKHR) X(CreateVideoSessionParametersKHR) X(DestroyVideoSessionParametersKHR) X(CreateImage) X(DestroyImage) \
    X(GetImageMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindImageMemory) X(CreateImageView) X(DestroyImageView) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) X(MapMemory) X(UnmapMemory) \
    X(FlushMappedMemoryRanges) X(InvalidateMappedMemoryRanges) X(CreateCommandPool) X(DestroyCommandPool) X(AllocateCommandBuffers) \
    X(BeginCommandBuffer) X(EndCommandBuffer) X(ResetCommandBuffer) X(CmdBeginVideoCodingKHR) X(CmdEndVideoCodingKHR) \
    X(CmdControlVideoCodingKHR) X(CmdDecodeVideoKHR) X(CmdPipelineBarrier2) X(CmdCopyImageToBuffer) X(CreateFence) X(DestroyFence) \
    X(WaitForFences) X(ResetFences) X(QueueSubmit) X(CreateQueryPool) X(DestroyQueryPool) X(ResetQueryPool) X(GetQueryPoolResults) \
    X(CmdBeginQuery) X(CmdEndQuery) X(QueueWaitIdle) \
    X(CmdEncodeVideoKHR) X(GetEncodedVideoSessionParametersKHR) X(CmdCopyBufferToImage) X(CmdResetQueryPool) \
    X(GetMemoryHostPointerPropertiesEXT)

typedef struct vkfns {
#define DECL(n) PFN_vk##n n;
    INSTANCE_FNS(DECL) DEVICE_FNS(DECL)
#undef DECL
} vkfns;

struct nvg_video {
    PFN_vkGetInstanceProcAddr gipa;
    vkfns vk;
    VkInstance instance; VkPhysicalDevice phys; VkDevice dev; VkQueue queue;
    VkQueue equeue;                         /* the encode queue (VK_NULL_HANDLE when the driver lists no encode family) */
    pthread_mutex_t eqmu;
    VkPhysicalDeviceMemoryProperties mem;
    nvg_video_info info;
    int has_query_reset;
    int enc_ok;                             /* the encode extensions and a queue were created */
    uint64_t host_align;                    /* PA7: VK_EXT_external_memory_host enabled, minImportedHostPointerAlignment; 0: off */
    pthread_mutex_t qmu;
    int lost;                               /* a submit never finished: nothing waits on or destroys GPU objects again */
};



static inline void say(char *why, size_t n, const char *fmt, ...)
{
    if (!why || !n) return;
    va_list ap; va_start(ap, fmt); vsnprintf(why, n, fmt, ap); va_end(ap);
}

int nvg_find_mem(const nvg_video *v, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid);
#define find_mem nvg_find_mem
/* nvg_venc.c: fills v->info.enc[] from the driver (called from nvg_video_open) */
void nvg_venc_probe(nvg_video *v);

#endif
