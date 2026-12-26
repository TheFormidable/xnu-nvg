/* Host test of the Vulkan Video backend against a double of the driver's entry points: nothing here touches a GPU. The
 * double checks what the specification demands of every call (begin/end scope, slot indexes, start codes at the slice
 * offsets, aligned ranges, layouts) and then the stream decodes end to end through the real parsers and DPB.
 * usage: test_video h264|hevc FILE ; the file is split into access units like a container would deliver them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_video.h"
#include "nvg_nal.h"
#include "nvg_dpb.h"
#include "nvg_ivf.h"
#include "nvg_av1.h"
#include "nvg_vp9.h"
#include "nvg_vt.h"
int vdec_h264_std_profile(int profile_idc);   /* nvg_video.c */

static int fails, reconfigs;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* ---------------------------------------------------------------- the double */
struct mem { void *p; size_t n; };
struct dbuf { struct mem *m; size_t size; };
struct dimg { uint32_t w, h, layers; VkFormat fmt; VkImageUsageFlags usage; int layout[64]; int valid[64]; };
static VkPhysicalDeviceMemoryProperties g_memprops;
static int in_coding, begun, decodes, copies, barriers, sessions_created, params_created, bad_calls;
static uint32_t g_nslots, g_img_w, g_img_h;
static VkFormat g_format;
static int g_refuse_444 = 1, g_cur_chroma, g_distinct, g_sep, g_codec;   /* g_codec: 1 H.264, 2 HEVC, 4 AV1, 8 VP9 */

static int read_arg_tests;
static void check_read_argument_guards(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2])
{
    if (read_arg_tests || !d || !f || !dst || !stride) return;
    read_arg_tests = 1;
    char why[128];
    const size_t bps = f->bit_depth > 8 ? 2u : 1u;
    const size_t y_bytes = (size_t)f->width * bps;
    const size_t uv_bytes = (((size_t)f->width + 1u) & ~(size_t)1u) * bps;
    const int copies_before = copies;
    uint8_t *missing_plane[2] = { NULL, dst[1] };
    size_t short_luma[2] = { y_bytes - 1u, stride[1] };
    size_t short_chroma[2] = { stride[0], uv_bytes - 1u };
    nvg_frame invalid = *f;
    invalid.width = 0;

    CHECK(nvg_vdec_read(NULL, f, dst, stride, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, NULL, dst, stride, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, f, NULL, stride, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, f, dst, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, f, missing_plane, stride, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, f, dst, short_luma, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, f, dst, short_chroma, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read(d, &invalid, dst, stride, why, sizeof why) == NVG_VIDEO_E_STATE);

    /* PA7's opt-in direct-IOSurface path must reject bad caller arguments before it looks up host pages. */
    CHECK(nvg_vdec_read_host(NULL, f, dst, stride, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, NULL, dst, stride, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, f, NULL, stride, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, f, dst, NULL, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, f, missing_plane, stride, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, f, dst, short_luma, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(nvg_vdec_read_host(d, f, dst, short_chroma, 0, NULL, why, sizeof why) == NVG_VIDEO_E_ARGUMENT);
    CHECK(copies == copies_before); /* rejected inputs must not submit a GPU copy */
}
#define BAD(msg) do { printf("double: %s\n", msg); bad_calls++; } while (0)

static VkResult VKAPI_CALL f_CreateInstance(const VkInstanceCreateInfo *i, const VkAllocationCallbacks *a, VkInstance *o) { (void)i; (void)a; *o = (VkInstance)(uintptr_t)8; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyInstance(VkInstance i, const VkAllocationCallbacks *a) { (void)i; (void)a; }
static VkResult VKAPI_CALL f_EnumPD(VkInstance i, uint32_t *n, VkPhysicalDevice *p) { (void)i; if (p) { p[0] = (VkPhysicalDevice)(uintptr_t)16; } *n = 1; return VK_SUCCESS; }
static void VKAPI_CALL f_GetPDProps(VkPhysicalDevice d, VkPhysicalDeviceProperties *p) { (void)d; memset(p, 0, sizeof *p); strcpy(p->deviceName, "double"); p->vendorID = 0x10de; }
static void VKAPI_CALL f_QFP2(VkPhysicalDevice d, uint32_t *n, VkQueueFamilyProperties2 *p)
{
    (void)d; *n = 2;
    if (!p) return;
    p[0].queueFamilyProperties.queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT; p[0].queueFamilyProperties.queueCount = 4;
    p[1].queueFamilyProperties.queueFlags = VK_QUEUE_VIDEO_DECODE_BIT_KHR | VK_QUEUE_TRANSFER_BIT; p[1].queueFamilyProperties.queueCount = 1;
    for (int i = 0; i < 2; i++) {
        VkQueueFamilyVideoPropertiesKHR *v = p[i].pNext;
        if (v && v->sType == VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR) v->videoCodecOperations = i == 1 ? (VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR | VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR | VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR | VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR) : 0;
    }
}
static void VKAPI_CALL f_MemProps(VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties *p)
{
    (void)d; memset(p, 0, sizeof *p);
    p->memoryTypeCount = 3; p->memoryHeapCount = 2;
    p->memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT; p->memoryTypes[0].heapIndex = 0;
    p->memoryTypes[1].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT; p->memoryTypes[1].heapIndex = 1;
    p->memoryTypes[2].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT; p->memoryTypes[2].heapIndex = 1;
    g_memprops = *p;
}
static VkResult VKAPI_CALL f_EnumExt(VkPhysicalDevice d, const char *l, uint32_t *n, VkExtensionProperties *p)
{
    (void)d; (void)l;
    static const char *e[] = { "VK_KHR_video_queue", "VK_KHR_video_decode_queue", "VK_KHR_video_decode_h264", "VK_KHR_video_decode_h265", "VK_KHR_video_decode_av1", "VK_KHR_video_decode_vp9" };
    *n = 6;
    if (p) for (int i = 0; i < 6; i++) { memset(&p[i], 0, sizeof p[i]); strcpy(p[i].extensionName, e[i]); p[i].specVersion = 1; }
    return VK_SUCCESS;
}
static void VKAPI_CALL f_Features2(VkPhysicalDevice d, VkPhysicalDeviceFeatures2 *f)
{
    (void)d;
    for (VkBaseOutStructure *s = (VkBaseOutStructure *)f->pNext; s; s = s->pNext) {
        if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES) ((VkPhysicalDeviceVulkan13Features *)s)->synchronization2 = VK_TRUE;
        if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES) ((VkPhysicalDeviceHostQueryResetFeatures *)s)->hostQueryReset = VK_TRUE;
    }
}
static VkResult VKAPI_CALL f_VideoCaps(VkPhysicalDevice d, const VkVideoProfileInfoKHR *p, VkVideoCapabilitiesKHR *c)
{
    (void)d;
    g_cur_chroma = p->chromaSubsampling == VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR ? 1 : p->chromaSubsampling == VK_VIDEO_CHROMA_SUBSAMPLING_422_BIT_KHR ? 2 : 3;
    if (g_refuse_444 && g_cur_chroma == 3) return VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR;
    if (p->lumaBitDepth != VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR && p->lumaBitDepth != VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR) return VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR;
    c->flags = 0; c->minBitstreamBufferOffsetAlignment = 256; c->minBitstreamBufferSizeAlignment = 128;
    c->pictureAccessGranularity = (VkExtent2D){ 16, 16 }; c->minCodedExtent = (VkExtent2D){ 16, 16 }; c->maxCodedExtent = (VkExtent2D){ 8192, 8192 };
    c->maxDpbSlots = 17; c->maxActiveReferencePictures = 16;
    memset(&c->stdHeaderVersion, 0, sizeof c->stdHeaderVersion); strcpy(c->stdHeaderVersion.extensionName, "std"); c->stdHeaderVersion.specVersion = 1;
    for (VkBaseOutStructure *s = (VkBaseOutStructure *)c->pNext; s; s = s->pNext)
        if (s->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_CAPABILITIES_KHR) ((VkVideoDecodeCapabilitiesKHR *)s)->flags = g_distinct ? VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_DISTINCT_BIT_KHR : VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_COINCIDE_BIT_KHR;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_VideoFormats(VkPhysicalDevice d, const VkPhysicalDeviceVideoFormatInfoKHR *i, uint32_t *n, VkVideoFormatPropertiesKHR *p)
{
    (void)d; const VkVideoProfileListInfoKHR *l = i->pNext;
    *n = 1;
    if (p) {
        memset(&p[0].componentMapping, 0, sizeof p[0].componentMapping);
        p[0].format = l->pProfiles[0].lumaBitDepth == VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR ? VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16 : VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
        p[0].imageTiling = VK_IMAGE_TILING_OPTIMAL; p[0].imageType = VK_IMAGE_TYPE_2D; p[0].imageUsageFlags = i->imageUsage;
    }
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_CreateDevice(VkPhysicalDevice d, const VkDeviceCreateInfo *c, const VkAllocationCallbacks *a, VkDevice *o)
{
    (void)d; (void)a;
    CHECK(c->queueCreateInfoCount == 1 && c->pQueueCreateInfos[0].queueFamilyIndex == 1);
    int q = 0, dq = 0, h264 = 0; for (uint32_t i = 0; i < c->enabledExtensionCount; i++) { q |= !strcmp(c->ppEnabledExtensionNames[i], "VK_KHR_video_queue"); dq |= !strcmp(c->ppEnabledExtensionNames[i], "VK_KHR_video_decode_queue"); h264 |= !strcmp(c->ppEnabledExtensionNames[i], "VK_KHR_video_decode_h264"); }
    CHECK(q && dq && h264);
    int s2 = 0; for (const VkBaseInStructure *s = c->pNext; s; s = s->pNext) if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES) s2 = ((const VkPhysicalDeviceVulkan13Features *)s)->synchronization2;
    CHECK(s2);
    *o = (VkDevice)(uintptr_t)24; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyDevice(VkDevice d, const VkAllocationCallbacks *a) { (void)d; (void)a; }
static void VKAPI_CALL f_GetQueue(VkDevice d, uint32_t f, uint32_t i, VkQueue *q) { (void)d; CHECK(f == 1 && i == 0); *q = (VkQueue)(uintptr_t)32; }

struct vsession { uint32_t slots, active; };
static VkResult VKAPI_CALL f_CreateSession(VkDevice d, const VkVideoSessionCreateInfoKHR *c, const VkAllocationCallbacks *a, VkVideoSessionKHR *o)
{
    (void)d; (void)a;
    CHECK(c->queueFamilyIndex == 1 && c->pVideoProfile && c->maxDpbSlots >= 2 && c->maxActiveReferencePictures >= 1 && c->maxActiveReferencePictures <= c->maxDpbSlots);
    CHECK(c->pictureFormat == c->referencePictureFormat && c->pStdHeaderVersion);
    g_nslots = c->maxDpbSlots; g_format = c->pictureFormat; sessions_created++;
    struct vsession *s = calloc(1, sizeof *s); s->slots = c->maxDpbSlots; s->active = c->maxActiveReferencePictures; *o = (VkVideoSessionKHR)(uintptr_t)s; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroySession(VkDevice d, VkVideoSessionKHR s, const VkAllocationCallbacks *a) { (void)d; (void)a; free((void *)(uintptr_t)s); }
static VkResult VKAPI_CALL f_SessionMemReq(VkDevice d, VkVideoSessionKHR s, uint32_t *n, VkVideoSessionMemoryRequirementsKHR *r)
{
    (void)d; (void)s; *n = 2;
    if (r) for (int i = 0; i < 2; i++) { r[i].memoryBindIndex = (uint32_t)i; r[i].memoryRequirements.size = 4096; r[i].memoryRequirements.alignment = 256; r[i].memoryRequirements.memoryTypeBits = 1; }
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_BindSessionMem(VkDevice d, VkVideoSessionKHR s, uint32_t n, const VkBindVideoSessionMemoryInfoKHR *b)
{
    (void)d; (void)s; CHECK(n == 2 && b[0].memoryBindIndex == 0 && b[1].memoryBindIndex == 1 && b[0].memory && b[1].memory); return VK_SUCCESS;
}
static int g_params_sps, g_params_pps, g_params_vps;
static VkResult VKAPI_CALL f_CreateParams(VkDevice d, const VkVideoSessionParametersCreateInfoKHR *c, const VkAllocationCallbacks *a, VkVideoSessionParametersKHR *o)
{
    (void)d; (void)a; CHECK(c->videoSession);
    params_created++;
    const VkBaseInStructure *p = c->pNext;
    if (p->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR) {
        const VkVideoDecodeAV1SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pStdSequenceHeader && h->pStdSequenceHeader->pColorConfig);
        CHECK(h->pStdSequenceHeader->max_frame_width_minus_1 > 0 && h->pStdSequenceHeader->pColorConfig->BitDepth >= 8);
        g_params_sps = g_params_pps = 1;
    } else if (p->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR) {
        const VkVideoDecodeH264SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pParametersAddInfo && h->pParametersAddInfo->stdSPSCount >= 1 && h->pParametersAddInfo->stdPPSCount >= 1 && h->maxStdSPSCount >= h->pParametersAddInfo->stdSPSCount);
        g_params_sps = (int)h->pParametersAddInfo->stdSPSCount; g_params_pps = (int)h->pParametersAddInfo->stdPPSCount;
        for (uint32_t i = 0; i < h->pParametersAddInfo->stdPPSCount; i++) CHECK(h->pParametersAddInfo->pStdPPSs[i].seq_parameter_set_id < 32);
    } else {
        const VkVideoDecodeH265SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pParametersAddInfo && h->pParametersAddInfo->stdSPSCount >= 1 && h->pParametersAddInfo->stdPPSCount >= 1 && h->pParametersAddInfo->stdVPSCount >= 1);
        g_params_sps = (int)h->pParametersAddInfo->stdSPSCount; g_params_pps = (int)h->pParametersAddInfo->stdPPSCount; g_params_vps = (int)h->pParametersAddInfo->stdVPSCount;
        for (uint32_t i = 0; i < h->pParametersAddInfo->stdSPSCount; i++) CHECK(h->pParametersAddInfo->pStdSPSs[i].pProfileTierLevel && h->pParametersAddInfo->pStdSPSs[i].pDecPicBufMgr && h->pParametersAddInfo->pStdSPSs[i].pShortTermRefPicSet);
    }
    *o = (VkVideoSessionParametersKHR)(uintptr_t)64; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyParams(VkDevice d, VkVideoSessionParametersKHR p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
static VkResult VKAPI_CALL f_CreateImage(VkDevice d, const VkImageCreateInfo *c, const VkAllocationCallbacks *a, VkImage *o)
{
    (void)d; (void)a;
    CHECK(c->pNext && ((const VkBaseInStructure *)c->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR);
    CHECK(c->arrayLayers == g_nslots && (c->usage & (VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR | VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR)));
    struct dimg *i = calloc(1, sizeof *i); i->w = c->extent.width; i->h = c->extent.height; i->layers = c->arrayLayers; i->fmt = c->format; i->usage = c->usage;
    g_img_w = i->w; g_img_h = i->h;
    CHECK(i->w % 16 == 0 && i->h % 16 == 0);
    *o = (VkImage)(uintptr_t)i; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyImage(VkDevice d, VkImage i, const VkAllocationCallbacks *a) { (void)d; (void)a; free((void *)(uintptr_t)i); }
static void VKAPI_CALL f_ImgReq(VkDevice d, VkImage i, VkMemoryRequirements *r) { (void)d; (void)i; r->size = 1 << 20; r->alignment = 256; r->memoryTypeBits = 1; }
static VkResult VKAPI_CALL f_AllocMem(VkDevice d, const VkMemoryAllocateInfo *i, const VkAllocationCallbacks *a, VkDeviceMemory *o)
{
    (void)d; (void)a; struct mem *m = calloc(1, sizeof *m); m->n = i->allocationSize; m->p = calloc(1, m->n ? m->n : 1); *o = (VkDeviceMemory)(uintptr_t)m; return VK_SUCCESS;
}
static void VKAPI_CALL f_FreeMem(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks *a) { (void)d; (void)a; struct mem *x = (void *)(uintptr_t)m; free(x->p); free(x); }
static VkResult VKAPI_CALL f_BindImg(VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize o) { (void)d; (void)i; (void)m; (void)o; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_CreateView(VkDevice d, const VkImageViewCreateInfo *c, const VkAllocationCallbacks *a, VkImageView *o)
{
    (void)d; (void)a; CHECK(c->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY && c->subresourceRange.layerCount == g_nslots); *o = (VkImageView)((uintptr_t)c->image + 1); return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyView(VkDevice d, VkImageView v, const VkAllocationCallbacks *a) { (void)d; (void)v; (void)a; }
static VkResult VKAPI_CALL f_CreateBuffer(VkDevice d, const VkBufferCreateInfo *c, const VkAllocationCallbacks *a, VkBuffer *o)
{
    (void)d; (void)a; struct dbuf *b = calloc(1, sizeof *b); b->size = c->size; *o = (VkBuffer)(uintptr_t)b;
    if (c->usage & VK_BUFFER_USAGE_VIDEO_DECODE_SRC_BIT_KHR) CHECK(c->pNext && ((const VkBaseInStructure *)c->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR);
    return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyBuffer(VkDevice d, VkBuffer b, const VkAllocationCallbacks *a) { (void)d; (void)a; free((void *)(uintptr_t)b); }
static void VKAPI_CALL f_BufReq(VkDevice d, VkBuffer b, VkMemoryRequirements *r) { (void)d; r->size = ((struct dbuf *)(uintptr_t)b)->size; r->alignment = 256; r->memoryTypeBits = 0xe; }
static VkResult VKAPI_CALL f_BindBuf(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize o) { (void)d; CHECK(o == 0); ((struct dbuf *)(uintptr_t)b)->m = (void *)(uintptr_t)m; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_Map(VkDevice d, VkDeviceMemory m, VkDeviceSize o, VkDeviceSize s, VkMemoryMapFlags f, void **p) { (void)d; (void)o; (void)s; (void)f; *p = ((struct mem *)(uintptr_t)m)->p; return VK_SUCCESS; }
static void VKAPI_CALL f_Unmap(VkDevice d, VkDeviceMemory m) { (void)d; (void)m; }
static VkResult VKAPI_CALL f_Flush(VkDevice d, uint32_t n, const VkMappedMemoryRange *r) { (void)d; (void)n; (void)r; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_CreatePool(VkDevice d, const VkCommandPoolCreateInfo *c, const VkAllocationCallbacks *a, VkCommandPool *o) { (void)d; (void)a; CHECK(c->queueFamilyIndex == 1); *o = (VkCommandPool)(uintptr_t)40; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
static VkResult VKAPI_CALL f_AllocCmd(VkDevice d, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *o) { (void)d; (void)i; o[0] = (VkCommandBuffer)(uintptr_t)48; return VK_SUCCESS; }
static int g_cmd_open;
static VkResult VKAPI_CALL f_BeginCmd(VkCommandBuffer c, const VkCommandBufferBeginInfo *i) { (void)c; (void)i; if (g_cmd_open) BAD("BeginCommandBuffer while recording"); g_cmd_open = 1; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_EndCmd(VkCommandBuffer c) { (void)c; if (!g_cmd_open || in_coding) BAD("EndCommandBuffer inside video coding scope"); g_cmd_open = 0; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_ResetCmd(VkCommandBuffer c, VkCommandBufferResetFlags f) { (void)c; (void)f; g_cmd_open = 0; return VK_SUCCESS; }

static int g_hint_bits, g_av1_pics, g_vp9_pics, g_grain_pics;
static void VKAPI_CALL f_CmdBegin(VkCommandBuffer c, const VkVideoBeginCodingInfoKHR *b)
{
    (void)c; if (in_coding) BAD("nested begin"); in_coding = 1; begun++;
    CHECK(b->videoSession && (b->videoSessionParameters || g_codec == 8) && b->referenceSlotCount >= 1);
    CHECK(g_codec != 8 || !b->videoSessionParameters);          /* VP9 has no session parameters object */
    /* the last entry is the picture being set up: slot index -1 */
    CHECK(b->pReferenceSlots[b->referenceSlotCount - 1].slotIndex == -1);
    for (uint32_t i = 0; i + 1 < b->referenceSlotCount; i++) CHECK(b->pReferenceSlots[i].slotIndex >= 0 && (uint32_t)b->pReferenceSlots[i].slotIndex < g_nslots);
}
static void VKAPI_CALL f_CmdEnd(VkCommandBuffer c, const VkVideoEndCodingInfoKHR *e) { (void)c; (void)e; if (!in_coding) BAD("end without begin"); in_coding = 0; }
static int g_reset_seen;
static void VKAPI_CALL f_CmdControl(VkCommandBuffer c, const VkVideoCodingControlInfoKHR *i) { (void)c; if (!in_coding) BAD("control outside scope"); if (i->flags & VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR) g_reset_seen++; }
static void VKAPI_CALL f_Barrier2(VkCommandBuffer c, const VkDependencyInfo *d)
{
    (void)c; barriers++; if (in_coding) BAD("pipeline barrier inside video coding scope");
    for (uint32_t i = 0; i < d->imageMemoryBarrierCount; i++) {
        const VkImageMemoryBarrier2 *b = &d->pImageMemoryBarriers[i];
        struct dimg *im = (struct dimg *)(uintptr_t)b->image;
        for (uint32_t l = b->subresourceRange.baseArrayLayer; l < b->subresourceRange.baseArrayLayer + b->subresourceRange.layerCount && l < 64; l++) {
            if (b->oldLayout != VK_IMAGE_LAYOUT_UNDEFINED && im->layout[l] != (int)b->oldLayout) { printf("double: layer %u barrier from layout %d but it is %d\n", l, b->oldLayout, im->layout[l]); bad_calls++; }
            im->layout[l] = (int)b->newLayout;
        }
    }
}
static VkResult VKAPI_CALL f_CreateQP(VkDevice d, const VkQueryPoolCreateInfo *c, const VkAllocationCallbacks *a, VkQueryPool *o) { (void)d; (void)a; CHECK(c->queryType == VK_QUERY_TYPE_RESULT_STATUS_ONLY_KHR && c->pNext); *o = (VkQueryPool)(uintptr_t)56; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyQP(VkDevice d, VkQueryPool q, const VkAllocationCallbacks *a) { (void)d; (void)q; (void)a; }
static void VKAPI_CALL f_ResetQP(VkDevice d, VkQueryPool q, uint32_t f, uint32_t n) { (void)d; (void)q; (void)f; (void)n; }
static VkResult VKAPI_CALL f_GetQP(VkDevice d, VkQueryPool q, uint32_t f, uint32_t n, size_t ds, void *data, VkDeviceSize st, VkQueryResultFlags fl)
{
    (void)d; (void)q; (void)f; (void)n; (void)st; CHECK(ds >= 8 && (fl & VK_QUERY_RESULT_WITH_STATUS_BIT_KHR)); ((uint32_t *)data)[0] = 0; ((uint32_t *)data)[1] = 1; return VK_SUCCESS;
}
static void VKAPI_CALL f_CmdBeginQ(VkCommandBuffer c, VkQueryPool q, uint32_t i, VkQueryControlFlags f) { (void)c; (void)q; (void)i; (void)f; if (!in_coding) BAD("query begin outside scope"); }
static void VKAPI_CALL f_CmdEndQ(VkCommandBuffer c, VkQueryPool q, uint32_t i) { (void)c; (void)q; (void)i; if (!in_coding) BAD("query end outside scope"); }
static VkResult VKAPI_CALL f_CreateFence(VkDevice d, const VkFenceCreateInfo *c, const VkAllocationCallbacks *a, VkFence *o) { (void)d; (void)c; (void)a; *o = (VkFence)(uintptr_t)72; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyFence(VkDevice d, VkFence f, const VkAllocationCallbacks *a) { (void)d; (void)f; (void)a; }
static VkResult VKAPI_CALL f_WaitFences(VkDevice d, uint32_t n, const VkFence *f, VkBool32 w, uint64_t t) { (void)d; (void)n; (void)f; (void)w; (void)t; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_ResetFences(VkDevice d, uint32_t n, const VkFence *f) { (void)d; (void)n; (void)f; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_Submit(VkQueue q, uint32_t n, const VkSubmitInfo *s, VkFence f) { (void)q; (void)n; (void)s; (void)f; if (g_cmd_open) BAD("submit while recording"); return VK_SUCCESS; }
static VkResult VKAPI_CALL f_QWait(VkQueue q) { (void)q; return VK_SUCCESS; }

/* the decode: what Vulkan demands of the picture, checked against the stream */
static int g_is_h264;
static void VKAPI_CALL f_CmdDecode(VkCommandBuffer c, const VkVideoDecodeInfoKHR *d)
{
    (void)c;
    if (!in_coding) BAD("decode outside scope");
    decodes++;
    CHECK(d->srcBuffer && d->srcBufferRange > 0 && d->srcBufferRange % 128 == 0 && d->srcBufferOffset % 256 == 0);
    CHECK(d->pSetupReferenceSlot && d->pSetupReferenceSlot->slotIndex >= 0 && (uint32_t)d->pSetupReferenceSlot->slotIndex < g_nslots);
    CHECK(d->dstPictureResource.baseArrayLayer == (uint32_t)d->pSetupReferenceSlot->slotIndex);
    CHECK(d->dstPictureResource.codedExtent.width > 0 && d->dstPictureResource.codedExtent.width <= g_img_w && d->dstPictureResource.codedExtent.height <= g_img_h);
    struct dimg *setup_img = (struct dimg *)((uintptr_t)d->pSetupReferenceSlot->pPictureResource->imageViewBinding - 1);
    struct dimg *dst_img = (struct dimg *)((uintptr_t)d->dstPictureResource.imageViewBinding - 1);
    /* a hardware whose output and DPB picture coincide still writes pictures with film grain to a separate one, and only those */
    g_sep = g_distinct || (g_codec == 4 && ((const VkVideoDecodeAV1PictureInfoKHR *)d->pNext)->pStdPictureInfo->flags.apply_grain);
    CHECK((setup_img == dst_img) == !g_sep);
    CHECK(setup_img->usage & VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR);
    CHECK(dst_img->usage & VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR);
    for (uint32_t i = 0; i < d->referenceSlotCount; i++) {
        CHECK(d->pReferenceSlots[i].slotIndex != d->pSetupReferenceSlot->slotIndex);
        CHECK(d->pReferenceSlots[i].slotIndex >= 0 && (uint32_t)d->pReferenceSlots[i].slotIndex < g_nslots);
        CHECK(((struct dimg *)((uintptr_t)d->pReferenceSlots[i].pPictureResource->imageViewBinding - 1))->valid[d->pReferenceSlots[i].slotIndex]);
        CHECK(d->pReferenceSlots[i].pPictureResource->baseArrayLayer == (uint32_t)d->pReferenceSlots[i].slotIndex);
    }
    const uint8_t *bs = ((struct dbuf *)(uintptr_t)d->srcBuffer)->m->p;
    uint32_t nslices = 0; const uint32_t *offs = NULL;
    if (g_codec == 4) {
        const VkVideoDecodeAV1PictureInfoKHR *a = d->pNext; CHECK(a->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_PICTURE_INFO_KHR && a->pStdPictureInfo);
        const StdVideoDecodeAV1PictureInfo *pi = a->pStdPictureInfo;
        CHECK(pi->pTileInfo && pi->pQuantization && pi->pSegmentation && pi->pLoopFilter && pi->pCDEF && pi->pLoopRestoration && pi->pGlobalMotion && pi->pFilmGrain);
        CHECK(((bs[a->frameHeaderOffset] >> 3) & 15) == 3 || ((bs[a->frameHeaderOffset] >> 3) & 15) == 6);   /* the frame header OBU (or OBU_FRAME) */
        CHECK(a->frameHeaderOffset < d->srcBufferRange);
        CHECK(a->tileCount == (uint32_t)pi->pTileInfo->TileCols * pi->pTileInfo->TileRows && a->tileCount >= 1);
        for (int i = 0; i < 3; i++) CHECK(pi->pLoopRestoration->LoopRestorationSize[i] >= (i == 0) && pi->pLoopRestoration->LoopRestorationSize[i] <= 3);   /* log2 - 5: chroma units may be 32 */
        for (int i = 0; i < 8; i++) CHECK(pi->pCDEF->cdef_y_sec_strength[i] <= 3 && pi->pCDEF->cdef_uv_sec_strength[i] <= 3);                          /* as coded */
        uint32_t last_end = 0;
        for (uint32_t i = 0; i < a->tileCount; i++) {
            CHECK(a->pTileSizes[i] > 0 && a->pTileOffsets[i] >= last_end && a->pTileOffsets[i] + a->pTileSizes[i] <= d->srcBufferRange);
            last_end = a->pTileOffsets[i] + a->pTileSizes[i];
        }
        int intra = pi->frame_type == STD_VIDEO_AV1_FRAME_TYPE_KEY || pi->frame_type == STD_VIDEO_AV1_FRAME_TYPE_INTRA_ONLY;
        if (intra) CHECK(d->referenceSlotCount == 0);
        int used = 0;
        for (int i = 0; i < 7; i++) {
            int sl = a->referenceNameSlotIndices[i];
            if (sl < 0) continue;
            used++;
            int in = 0; for (uint32_t k = 0; k < d->referenceSlotCount; k++) in |= d->pReferenceSlots[k].slotIndex == sl;
            CHECK(in);
        }
        if (!intra) CHECK(used == 7);
        if (pi->primary_ref_frame != STD_VIDEO_AV1_PRIMARY_REF_NONE) CHECK(a->referenceNameSlotIndices[pi->primary_ref_frame] >= 0);
        for (uint32_t i = 0; i < d->referenceSlotCount; i++) { const VkVideoDecodeAV1DpbSlotInfoKHR *s = d->pReferenceSlots[i].pNext; CHECK(s && s->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_DPB_SLOT_INFO_KHR && s->pStdReferenceInfo); }
        CHECK(d->pSetupReferenceSlot->pNext && ((const VkVideoDecodeAV1DpbSlotInfoKHR *)d->pSetupReferenceSlot->pNext)->pStdReferenceInfo->OrderHint == pi->OrderHint);
        uint8_t bias = 0;                      /* a picture's sign bias names its own references that come later in output order */
        for (int i = 0; i < 7; i++) for (uint32_t k = 0; k < d->referenceSlotCount; k++) if (d->pReferenceSlots[k].slotIndex == a->referenceNameSlotIndices[i]) {
            int h = ((const VkVideoDecodeAV1DpbSlotInfoKHR *)d->pReferenceSlots[k].pNext)->pStdReferenceInfo->OrderHint, w = 1 << (g_hint_bits - 1), df = h - pi->OrderHint;
            if (((df & (w - 1)) - (df & w)) > 0) bias |= (uint8_t)(1u << (i + 1));
        }
        if (g_hint_bits) CHECK(((const VkVideoDecodeAV1DpbSlotInfoKHR *)d->pSetupReferenceSlot->pNext)->pStdReferenceInfo->RefFrameSignBias == bias);
        g_av1_pics++; if (pi->flags.apply_grain) g_grain_pics++;
        goto done;
    }
    if (g_codec == 8) {
        const VkVideoDecodeVP9PictureInfoKHR *a = d->pNext; CHECK(a->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_PICTURE_INFO_KHR && a->pStdPictureInfo);
        const StdVideoDecodeVP9PictureInfo *pi = a->pStdPictureInfo;
        CHECK(pi->pColorConfig && pi->pLoopFilter && pi->pSegmentation);
        CHECK((bs[a->uncompressedHeaderOffset] >> 6) == 2);                                   /* frame_marker */
        CHECK(a->compressedHeaderOffset > a->uncompressedHeaderOffset && a->tilesOffset > a->compressedHeaderOffset && a->tilesOffset < d->srcBufferRange);
        int intra = pi->frame_type == STD_VIDEO_VP9_FRAME_TYPE_KEY || pi->flags.intra_only;
        if (intra) CHECK(d->referenceSlotCount == 0);
        for (int i = 0; i < 3; i++) {
            int sl = a->referenceNameSlotIndices[i];
            if (intra) { CHECK(sl == -1); continue; }
            int in = 0; for (uint32_t k = 0; k < d->referenceSlotCount; k++) in |= d->pReferenceSlots[k].slotIndex == sl;
            CHECK(sl >= 0 && in);
        }
        g_vp9_pics++;
        goto done;
    }
    if (g_is_h264) {
        const VkVideoDecodeH264PictureInfoKHR *h = d->pNext; CHECK(h->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PICTURE_INFO_KHR && h->pStdPictureInfo);
        nslices = h->sliceCount; offs = h->pSliceOffsets;
        CHECK(!h->pStdPictureInfo->flags.field_pic_flag);
        int poc = h->pStdPictureInfo->PicOrderCnt[0];
        if (h->pStdPictureInfo->flags.IdrPicFlag) CHECK(d->referenceSlotCount == 0);
        (void)poc;
        for (uint32_t i = 0; i < d->referenceSlotCount; i++) { const VkVideoDecodeH264DpbSlotInfoKHR *s = d->pReferenceSlots[i].pNext; CHECK(s && s->pStdReferenceInfo && !s->pStdReferenceInfo->flags.top_field_flag && !s->pStdReferenceInfo->flags.bottom_field_flag); }
        CHECK(((const VkVideoDecodeH264DpbSlotInfoKHR *)d->pSetupReferenceSlot->pNext)->pStdReferenceInfo->PicOrderCnt[0] == h->pStdPictureInfo->PicOrderCnt[0]);
    } else {
        const VkVideoDecodeH265PictureInfoKHR *h = d->pNext; CHECK(h->sType == VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_PICTURE_INFO_KHR && h->pStdPictureInfo);
        nslices = h->sliceSegmentCount; offs = h->pSliceSegmentOffsets;
        const StdVideoDecodeH265PictureInfo *pi = h->pStdPictureInfo;
        if (pi->flags.IdrPicFlag) CHECK(d->referenceSlotCount == 0);
        /* the RPS lists carry slots that are among the reference slots */
        for (int k = 0; k < 3; k++) {
            const uint8_t *l = k == 0 ? pi->RefPicSetStCurrBefore : k == 1 ? pi->RefPicSetStCurrAfter : pi->RefPicSetLtCurr;
            for (int j = 0; j < 8; j++) {
                if (l[j] == 0xff) continue;
                int in = 0; for (uint32_t i = 0; i < d->referenceSlotCount; i++) in |= d->pReferenceSlots[i].slotIndex == l[j];
                CHECK(in);
            }
        }
        CHECK(((const VkVideoDecodeH265DpbSlotInfoKHR *)d->pSetupReferenceSlot->pNext)->pStdReferenceInfo->PicOrderCntVal == pi->PicOrderCntVal);
    }
    CHECK(nslices >= 1);
    for (uint32_t i = 0; i < nslices; i++) {
        CHECK(offs[i] + 4 <= d->srcBufferRange && bs[offs[i]] == 0 && bs[offs[i] + 1] == 0 && bs[offs[i] + 2] == 1);
        if (i) CHECK(offs[i] > offs[i - 1]);
    }
done:
    setup_img->valid[d->pSetupReferenceSlot->slotIndex] = 1; dst_img->valid[d->dstPictureResource.baseArrayLayer] = 1;
    setup_img->layout[d->pSetupReferenceSlot->slotIndex] = VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR;
    dst_img->layout[d->dstPictureResource.baseArrayLayer] = g_sep ? VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR : VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR;
}
static void VKAPI_CALL f_CmdCopy(VkCommandBuffer c, VkImage i, VkImageLayout l, VkBuffer b, uint32_t n, const VkBufferImageCopy *r)
{
    (void)c; (void)i; copies++;
    if (in_coding) BAD("copy inside video coding scope");
    CHECK(l == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && n == 2);
    CHECK(((struct dimg *)(uintptr_t)i)->layout[r[0].imageSubresource.baseArrayLayer] == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && ((struct dimg *)(uintptr_t)i)->valid[r[0].imageSubresource.baseArrayLayer]);
    uint8_t *dst = ((struct dbuf *)(uintptr_t)b)->m->p;
    size_t bps = g_format == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ? 1 : 2;
    /* plane 0: byte (x + 3y) & 255; plane 1: (7x + y) & 255 in the NV12 layout of img_w bytes per row */
    for (uint32_t y = 0; y < r[0].imageExtent.height; y++) for (uint32_t x = 0; x < r[0].imageExtent.width * bps; x++) dst[r[0].bufferOffset + (size_t)y * r[0].imageExtent.width * bps + x] = (uint8_t)(x + 3 * y);
    for (uint32_t y = 0; y < r[1].imageExtent.height; y++) for (uint32_t x = 0; x < r[1].imageExtent.width * 2 * bps; x++) dst[r[1].bufferOffset + (size_t)y * r[1].imageExtent.width * 2 * bps + x] = (uint8_t)(7 * x + y);
}

typedef struct { const char *name; void *fn; } entry;
static const entry g_dev[] = {
    {"vkDestroyDevice", f_DestroyDevice}, {"vkGetDeviceQueue", f_GetQueue}, {"vkCreateVideoSessionKHR", f_CreateSession}, {"vkDestroyVideoSessionKHR", f_DestroySession},
    {"vkGetVideoSessionMemoryRequirementsKHR", f_SessionMemReq}, {"vkBindVideoSessionMemoryKHR", f_BindSessionMem}, {"vkCreateVideoSessionParametersKHR", f_CreateParams},
    {"vkDestroyVideoSessionParametersKHR", f_DestroyParams}, {"vkCreateImage", f_CreateImage}, {"vkDestroyImage", f_DestroyImage}, {"vkGetImageMemoryRequirements", f_ImgReq},
    {"vkAllocateMemory", f_AllocMem}, {"vkFreeMemory", f_FreeMem}, {"vkBindImageMemory", f_BindImg}, {"vkCreateImageView", f_CreateView}, {"vkDestroyImageView", f_DestroyView},
    {"vkCreateBuffer", f_CreateBuffer}, {"vkDestroyBuffer", f_DestroyBuffer}, {"vkGetBufferMemoryRequirements", f_BufReq}, {"vkBindBufferMemory", f_BindBuf},
    {"vkMapMemory", f_Map}, {"vkUnmapMemory", f_Unmap}, {"vkFlushMappedMemoryRanges", f_Flush}, {"vkInvalidateMappedMemoryRanges", f_Flush},
    {"vkCreateCommandPool", f_CreatePool}, {"vkDestroyCommandPool", f_DestroyPool}, {"vkAllocateCommandBuffers", f_AllocCmd}, {"vkBeginCommandBuffer", f_BeginCmd},
    {"vkEndCommandBuffer", f_EndCmd}, {"vkResetCommandBuffer", f_ResetCmd}, {"vkCmdBeginVideoCodingKHR", f_CmdBegin}, {"vkCmdEndVideoCodingKHR", f_CmdEnd},
    {"vkCmdControlVideoCodingKHR", f_CmdControl}, {"vkCmdDecodeVideoKHR", f_CmdDecode}, {"vkCmdPipelineBarrier2", f_Barrier2}, {"vkCmdCopyImageToBuffer", f_CmdCopy},
    {"vkCreateFence", f_CreateFence}, {"vkDestroyFence", f_DestroyFence}, {"vkWaitForFences", f_WaitFences}, {"vkResetFences", f_ResetFences}, {"vkQueueSubmit", f_Submit},
    {"vkCreateQueryPool", f_CreateQP}, {"vkDestroyQueryPool", f_DestroyQP}, {"vkResetQueryPool", f_ResetQP}, {"vkGetQueryPoolResults", f_GetQP},
    {"vkCmdBeginQuery", f_CmdBeginQ}, {"vkCmdEndQuery", f_CmdEndQ}, {"vkQueueWaitIdle", f_QWait},
};
static PFN_vkVoidFunction VKAPI_CALL f_GetDeviceProcAddr(VkDevice d, const char *name)
{
    (void)d; for (size_t i = 0; i < sizeof g_dev / sizeof *g_dev; i++) if (!strcmp(g_dev[i].name, name)) return (PFN_vkVoidFunction)g_dev[i].fn; return NULL;
}
static const entry g_inst[] = {
    {"vkDestroyInstance", f_DestroyInstance}, {"vkEnumeratePhysicalDevices", f_EnumPD}, {"vkGetPhysicalDeviceProperties", f_GetPDProps},
    {"vkGetPhysicalDeviceQueueFamilyProperties2", f_QFP2}, {"vkGetPhysicalDeviceMemoryProperties", f_MemProps}, {"vkEnumerateDeviceExtensionProperties", f_EnumExt},
    {"vkGetPhysicalDeviceFeatures2", f_Features2}, {"vkGetPhysicalDeviceVideoCapabilitiesKHR", f_VideoCaps}, {"vkGetPhysicalDeviceVideoFormatPropertiesKHR", f_VideoFormats},
    {"vkCreateDevice", f_CreateDevice}, {"vkGetDeviceProcAddr", f_GetDeviceProcAddr},
};
static PFN_vkVoidFunction VKAPI_CALL f_gipa(VkInstance i, const char *name)
{
    if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)f_CreateInstance;
    (void)i; for (size_t k = 0; k < sizeof g_inst / sizeof *g_inst; k++) if (!strcmp(g_inst[k].name, name)) return (PFN_vkVoidFunction)g_inst[k].fn; return NULL;
}


/* ---------------------------------------------------------------- AV1 and VP9 clips (IVF) */
static int run_ivf(const char *codec, const char *path, int want_frames, uint32_t want_w, uint32_t want_h, int grain, int refused)   /* grain: 1 distinct hardware, 2 coincide */
{
    int is_av1 = !strcmp(codec, "av1");
    g_codec = is_av1 ? 4 : 8; g_distinct = grain == 1;
    nvg_ivf iv; if (nvg_ivf_load(&iv, path)) { printf("cannot read %s\n", path); return 2; }
    nvg_video *v; char why[256];
    int rc = nvg_video_open(f_gipa, "test", &v, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("open: %s\n", why); return 1; }
    const nvg_video_info *vi = nvg_video_get_info(v);
    const nvg_video_codec_info *ci = &vi->dec[is_av1 ? 2 : 3];
    CHECK(ci->in_queue && ci->probed && ci->implemented && ci->max_dpb_slots == 17 && (ci->formats & 3) == 3);
    /* extradata as a container gives it: av1C = 4 bytes + the sequence header OBU; vpcC is not needed */
    uint8_t av1c[300]; size_t av1c_n = 0;
    if (is_av1) {
        const uint8_t *d = iv.fr[0].d; size_t o = 0;
        while (o < iv.fr[0].n) {
            int type = (d[o] >> 3) & 15, ext = (d[o] >> 2) & 1; size_t h = 1 + (size_t)ext, l = 0; uint64_t sz = 0;
            for (size_t k = 0; k < 8; k++) { sz |= (uint64_t)(d[o + h + k] & 0x7f) << (7 * k); l++; if (!(d[o + h + k] & 0x80)) break; }
            if (type == 1) { av1c[0] = 0x81; av1c[1] = av1c[2] = av1c[3] = 0; memcpy(av1c + 4, d + o, h + l + sz); av1c_n = 4 + h + l + sz; break; }
            o += h + l + sz;
        }
        CHECK(av1c_n > 4);
        nvg_av1_dec *sd = malloc(sizeof *sd); nvg_av1_init(sd); CHECK(nvg_av1_parse_seq_obus(sd, av1c + 4, av1c_n - 4, NULL, NULL) == 0); g_hint_bits = sd->seq.order_hint_bits; free(sd);
    }
    rc = nvg_vdec_probe(v, is_av1 ? NVG_VCODEC_AV1 : NVG_VCODEC_VP9, is_av1 ? av1c : NULL, av1c_n, 0, why, sizeof why);
    if (refused) {            /* a format the build cannot read back (4:4:4, monochrome): refused with a reason, never decoded wrongly */
        CHECK(is_av1 ? rc == NVG_VIDEO_E_UNSUPPORTED && strstr(why, "not decoded") : 1);
        nvg_vdec *rd; CHECK(nvg_vdec_create(v, is_av1 ? NVG_VCODEC_AV1 : NVG_VCODEC_VP9, &rd, why, sizeof why) == 0);
        nvg_frame f0[NVG_DPB_MAX_OUT]; int n0 = 0, rc2 = 0;
        if (is_av1) nvg_vdec_set_extradata(rd, av1c, av1c_n, why, sizeof why);
        for (size_t i = 0; i < iv.nfr && !rc2; i++) rc2 = nvg_vdec_decode(rd, iv.fr[i].d, iv.fr[i].n, 0, 0, f0, &n0, why, sizeof why);
        CHECK(rc2 == NVG_VIDEO_E_UNSUPPORTED && n0 == 0 && decodes == 0 && sessions_created == 0);
        printf("test_video %s %s: refused as intended (%s)\n", codec, path, why);
        nvg_vdec_destroy(rd); nvg_video_close(v); nvg_ivf_free(&iv);
        return fails || bad_calls ? 1 : 0;
    }
    if (rc) printf("probe: %s\n", why);
    CHECK(rc == 0);
    nvg_vdec *d; rc = nvg_vdec_create(v, is_av1 ? NVG_VCODEC_AV1 : NVG_VCODEC_VP9, &d, why, sizeof why); CHECK(rc == 0);
    if (is_av1) { rc = nvg_vdec_set_extradata(d, av1c, av1c_n, why, sizeof why); CHECK(rc == 0); }
    static uint8_t planes[2][1 << 24]; uint8_t *dst[2] = { planes[0], planes[1] }; size_t stride[2];
    nvg_frame held[3]; int nheld = 0, total = 0, last_poc = -1;
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf;
    for (size_t i = 0; i < iv.nfr && !fails; i++) {
        rc = nvg_vdec_decode(d, iv.fr[i].d, iv.fr[i].n, 0, (uint64_t)i, fr, &nf, why, sizeof why);
        if (rc) { printf("decode %zu: rc %d %s\n", i, rc, why); fails++; break; }
        for (int k = 0; k < nf; k++) {
            stride[0] = stride[1] = 4096;
            CHECK(fr[k].poc == last_poc + 1 && fr[k].chroma == 1);
            last_poc = fr[k].poc;
            CHECK(want_w == 0 || (fr[k].width == want_w && fr[k].height == want_h));
            size_t bps = fr[k].bit_depth > 8 ? 2 : 1;
            CHECK(fr[k].width * bps <= stride[0]);
            check_read_argument_guards(d, &fr[k], dst, stride);
            rc = nvg_vdec_read(d, &fr[k], dst, stride, why, sizeof why); CHECK(rc == 0);
            if (rc == 0) {
                int ok = 1;
                for (uint32_t y = 0; y < fr[k].height && ok; y++) for (size_t x = 0; x < fr[k].width * bps; x++) if (planes[0][y * stride[0] + x] != (uint8_t)(x + 3 * y)) { ok = 0; break; }
                CHECK(ok);
            }
            if (nheld == 3) { nvg_vdec_release(d, &held[0]); memmove(held, held + 1, 2 * sizeof held[0]); nheld = 2; }   /* the application keeps up to three frames */
            held[nheld++] = fr[k];
            total++;
        }
    }
    for (int k = 0; k < nheld; k++) nvg_vdec_release(d, &held[k]);
    nvg_vdec_flush(d, fr, &nf, why, sizeof why); CHECK(nf == 0);
    CHECK(want_frames <= 0 || total == want_frames);
    int pics = is_av1 ? g_av1_pics : g_vp9_pics;
    CHECK(pics >= 1 && pics == decodes && sessions_created == 1 && g_reset_seen == 1 && total >= 1 && total >= pics - 40);
    if (grain) CHECK(g_grain_pics >= 1);
    printf("test_video %s %s: %zu samples, %d decode calls, %d output frames, %d sessions, %d parameter objects%s\n", codec, path, iv.nfr, decodes, total, sessions_created, params_created, grain ? ", film grain on a separate output" : "");
    nvg_vdec_destroy(d); nvg_video_close(v); nvg_ivf_free(&iv);
    return fails || bad_calls ? 1 : 0;
}

/* ---------------------------------------------------------------- the stream, access unit by access unit */

/* ---- the VideoToolbox-shaped layer: length-prefixed samples + avcC/hvcC, frames delivered into caller buffers ---- */
static uint8_t g_vtplanes[2][1 << 24]; static int vt_delivered, vt_bad; static uint64_t vt_last_user; static int vt_order_ok = 1;
static uint32_t vt_pf_seen, vt_w, vt_h;
static int vt_acquire(void *c, uint32_t pf, uint32_t w, uint32_t h, nvg_vt_buf *b)
{
    (void)c; vt_w = w; vt_h = h; vt_pf_seen |= pf;
    b->plane[0] = g_vtplanes[0]; b->plane[1] = g_vtplanes[1]; b->stride[0] = b->stride[1] = 4096; return 0;
}
static void vt_deliver(void *c, nvg_vt_buf *b, uint64_t user, int status)
{
    (void)c; (void)user;
    if (status) { vt_bad++; return; }
    int ok = 1, bps = vt_pf_seen == NVG_VT_PIX_X420 ? 2 : 1;
    for (uint32_t y = 0; y < vt_h && ok; y++) for (size_t x = 0; x < vt_w * (size_t)bps; x++) if (b->plane[0][y * b->stride[0] + x] != (uint8_t)(x + 3 * y)) { ok = 0; break; }
    vt_delivered++;
    if (!ok) vt_bad++;
}
/* AV1 and VP9 through the VideoToolbox-shaped layer: av01 with av1C (as a container gives it), vp09 with no extradata */
static int run_ivf_vt(const char *codec, const char *path, int want_frames)
{
    int is_av1 = !strcmp(codec, "av1");
    g_codec = is_av1 ? 4 : 8; g_distinct = 0;
    nvg_ivf iv; if (nvg_ivf_load(&iv, path)) { printf("cannot read %s\n", path); return 2; }
    nvg_video *v; char why[256];
    int rc = nvg_video_open(f_gipa, "test", &v, why, sizeof why);
    CHECK(rc == 0); if (rc) { printf("open: %s\n", why); return 1; }
    uint8_t av1c[300]; size_t av1c_n = 0;
    if (is_av1) {
        const uint8_t *d = iv.fr[0].d; size_t o = 0;
        while (o < iv.fr[0].n) {
            int type = (d[o] >> 3) & 15, ext = (d[o] >> 2) & 1; size_t h = 1 + (size_t)ext, l = 0; uint64_t sz = 0;
            for (size_t k = 0; k < 8; k++) { sz |= (uint64_t)(d[o + h + k] & 0x7f) << (7 * k); l++; if (!(d[o + h + k] & 0x80)) break; }
            if (type == 1) { av1c[0] = 0x81; av1c[1] = av1c[2] = av1c[3] = 0; memcpy(av1c + 4, d + o, h + l + sz); av1c_n = 4 + h + l + sz; break; }
            o += h + l + sz;
        }
        CHECK(av1c_n > 4);
        nvg_av1_dec *sd = malloc(sizeof *sd); nvg_av1_init(sd); CHECK(nvg_av1_parse_seq_obus(sd, av1c + 4, av1c_n - 4, NULL, NULL) == 0); g_hint_bits = sd->seq.order_hint_bits; free(sd);
        nvg_vt *none = NULL; nvg_vt_ops o0 = { NULL, vt_acquire, vt_deliver };
        CHECK(nvg_vt_create(v, NVG_VT_CODEC_AV01, NULL, 0, &o0, &none, why, sizeof why) == NVG_VT_ERR_BAD_DATA && !none);   /* av01 needs av1C */
    }
    const uint32_t fourcc = is_av1 ? NVG_VT_CODEC_AV01 : NVG_VT_CODEC_VP09;
    uint32_t pfs[4]; size_t np = nvg_vt_pixel_formats(v, fourcc, pfs, 4);
    CHECK(np == 2 && pfs[0] == NVG_VT_PIX_420V && pfs[1] == NVG_VT_PIX_X420);
    nvg_vt *vs = NULL; nvg_vt_ops ops = { NULL, vt_acquire, vt_deliver };
    vt_delivered = vt_bad = 0; vt_pf_seen = 0;
    int st = nvg_vt_create(v, fourcc, is_av1 ? av1c : NULL, av1c_n, &ops, &vs, why, sizeof why);
    if (st) printf("vt create: %d %s\n", st, why);
    CHECK(st == 0); if (st) return 1;
    for (size_t i = 0; i < iv.nfr; i++) {
        st = nvg_vt_decode(vs, iv.fr[i].d, iv.fr[i].n, (uint64_t)i, why, sizeof why);
        if (st) { printf("vt decode %zu: %d %s\n", i, st, why); fails++; break; }
    }
    CHECK(nvg_vt_finish(vs, why, sizeof why) == 0);
    nvg_vt_destroy(vs);
    if (vt_bad || vt_delivered != want_frames) printf("vt: %d bad, %d delivered, %d wanted, %ux%u pf 0x%x\n", vt_bad, vt_delivered, want_frames, vt_w, vt_h, vt_pf_seen);
    CHECK(vt_bad == 0 && vt_delivered >= 1 && (want_frames <= 0 || vt_delivered == want_frames));
    printf("test_video vt-%s %s: %zu samples, %d frames delivered\n", codec, path, iv.nfr, vt_delivered);
    nvg_video_close(v); nvg_ivf_free(&iv);
    return fails || bad_calls ? 1 : 0;
}
static size_t put_be(uint8_t *o, uint32_t v, int bytes) { for (int i = 0; i < bytes; i++) o[i] = (uint8_t)(v >> (8 * (bytes - 1 - i))); return (size_t)bytes; }
/* avcC / hvcC from the first unit's parameter sets */
static size_t build_extradata(int hevc, const nvg_nal *nals, size_t cnt, uint8_t *out)
{
    size_t o = 0;
    if (!hevc) {
        const nvg_nal *sps = NULL, *pps = NULL;
        for (size_t i = 0; i < cnt && !(sps && pps); i++) { int t = nals[i].data[0] & 31; if (t == 7 && !sps) sps = &nals[i]; if (t == 8 && !pps) pps = &nals[i]; }
        if (!sps || !pps) return 0;
        out[o++] = 1; out[o++] = sps->data[1]; out[o++] = sps->data[2]; out[o++] = sps->data[3]; out[o++] = 0xFF; out[o++] = 0xE1;
        o += put_be(out + o, (uint32_t)sps->size, 2); memcpy(out + o, sps->data, sps->size); o += sps->size;
        out[o++] = 1; o += put_be(out + o, (uint32_t)pps->size, 2); memcpy(out + o, pps->data, pps->size); o += pps->size;
        return o;
    }
    const nvg_nal *ps[3] = { NULL, NULL, NULL };
    for (size_t i = 0; i < cnt; i++) { int t = (nals[i].data[0] >> 1) & 63; if (t >= 32 && t <= 34 && !ps[t - 32]) ps[t - 32] = &nals[i]; }
    if (!ps[0] || !ps[1] || !ps[2]) return 0;
    memset(out, 0, 22); out[0] = 1; out[21] = 0x03 | 0x0; o = 22;                   /* 4-byte lengths; the rest of the header is not read */
    out[o++] = 4;
    for (int k = 0; k < 3; k++) { out[o++] = (uint8_t)(32 + k); o += put_be(out + o, 1, 2); o += put_be(out + o, (uint32_t)ps[k]->size, 2); memcpy(out + o, ps[k]->data, ps[k]->size); o += ps[k]->size; }
    /* a prefix SEI array too, as MP4 muxers write (K1 13-dic: refused as a malformed parameter set) */
    static const uint8_t sei[] = { 0x4E, 0x01, 0x05, 0x02, 0x00, 0x00, 0x80 };
    out[o++] = 39; o += put_be(out + o, 1, 2); o += put_be(out + o, sizeof sei, 2); memcpy(out + o, sei, sizeof sei); o += sizeof sei;
    return o;
}
/* the unit's slice NALs, each behind a 4-byte length: what an MP4 sample holds */
static size_t to_lenpfx(int hevc, const uint8_t *buf, const nvg_nal *nals, size_t cnt, size_t a, size_t b, size_t total, uint8_t *out)
{
    size_t o = 0;
    for (size_t i = 0; i < cnt; i++) {
        size_t off = nals[i].start_off; if (off < a || off >= b) continue;
        int t = hevc ? (nals[i].data[0] >> 1) & 63 : nals[i].data[0] & 31;
        if (hevc ? !(t < 32) : !(t == 1 || t == 5)) continue;
        o += put_be(out + o, (uint32_t)nals[i].size, 4); memcpy(out + o, nals[i].data, nals[i].size); o += nals[i].size;
    }
    (void)buf; (void)total; return o;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "profiles"))   /* High 10 goes to the driver as itself */
        return vdec_h264_std_profile(110) == 110 && vdec_h264_std_profile(100) == 100 && vdec_h264_std_profile(122) == 244 ? 0 : 1;
    if (argc < 3) return 2;
    if (!strcmp(argv[1], "av1") || !strcmp(argv[1], "vp9")) {          /* test_video av1|vp9 FILE.ivf [WxH] [FRAMES] [grain|grain-coincide|refused] */
        uint32_t w = 0, h = 0; int frames = argc > 4 ? atoi(argv[4]) : 0;
        if (argc > 3 && strcmp(argv[3], "-")) sscanf(argv[3], "%ux%u", &w, &h);
        return run_ivf(argv[1], argv[2], frames, w, h, argc > 5 ? (!strcmp(argv[5], "grain") ? 1 : !strcmp(argv[5], "grain-coincide") ? 2 : 0) : 0, argc > 5 && !strcmp(argv[5], "refused"));
    }
    if (!strcmp(argv[1], "vt-av1") || !strcmp(argv[1], "vt-vp9"))      /* test_video vt-av1|vt-vp9 FILE.ivf [FRAMES] */
        return run_ivf_vt(argv[1] + 3, argv[2], argc > 3 ? atoi(argv[3]) : 0);
    int vt = !strncmp(argv[1], "vt-", 3); const char *cn = argv[1] + (vt ? 3 : 0);
    int hevc = !strcmp(cn, "hevc"); g_is_h264 = !hevc;
    FILE *f = fopen(argv[2], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)n); if (fread(buf, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);

    nvg_video *v; char why[256];
    int rc = nvg_video_open(f_gipa, "test", &v, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("open: %s\n", why); return 1; }
    const nvg_video_info *vi = nvg_video_get_info(v);
    CHECK(vi->decode_family == 1 && vi->dec[0].probed && vi->dec[1].probed && vi->dec[0].implemented && vi->dec[2].in_queue && vi->dec[3].in_queue && vi->dec[2].probed && vi->dec[3].probed);
    CHECK(vi->dec[0].formats == 0x1 + 0x2 + 0x4 + 0x8 && vi->dec[0].dpb_output_coincide && vi->dec[0].bitstream_size_align == 128);
    CHECK((vi->dec[0].formats & 0x30) == 0);          /* 4:4:4 refused by the double: reported as absent */

    size_t max = 1 << 16; nvg_nal *nals = malloc(max * sizeof *nals);
    size_t cnt = nvg_annexb_split(buf, (size_t)n, nals, max);
    nvg_vdec *d; rc = nvg_vdec_create(v, hevc ? NVG_VCODEC_H265 : NVG_VCODEC_H264, &d, why, sizeof why); CHECK(rc == 0);
    nvg_frame fr[NVG_DPB_MAX_OUT]; int nf, total = 0, pics = 0, probed = 0;
    static uint8_t planes[2][1 << 24]; uint8_t *dst[2] = { planes[0], planes[1] }; size_t stride[2];
    uint32_t want_w = 0, want_h = 0;
    if (argc == 4) sscanf(argv[3], "%ux%u", &want_w, &want_h);
    /* access units, as a container delivers them: a unit closes when a slice starts a new picture; the parameter sets and
     * SEI that follow the last slice belong to the next unit */
    size_t unit_begin = 0, after_last_vcl = 0; int has_vcl = 0;
    for (size_t i = 0; i <= cnt; i++) {
        int vcl = 0, first = 0;
        if (i < cnt) {
            const uint8_t *nd = nals[i].data;
            if (!hevc) { int t = nd[0] & 31; vcl = t == 1 || t == 5; first = vcl && (nd[1] & 0x80); }
            else { int t = (nd[0] >> 1) & 63; vcl = t < 32; first = vcl && (nd[2] & 0x80); }
        }
        if (i == cnt || (vcl && first && has_vcl)) {
            size_t ub = unit_begin, ue = i == cnt ? (size_t)n : after_last_vcl;
            if (vt) {
                static uint8_t ex[4096], sample[1 << 23]; static nvg_vt *vs;
                if (!vs) {
                    size_t en = build_extradata(hevc, nals, cnt, ex); CHECK(en > 0);
                    nvg_vt_ops ops = { NULL, vt_acquire, vt_deliver };
                    int st = nvg_vt_create(v, hevc ? NVG_VT_CODEC_HVC1 : NVG_VT_CODEC_AVC1, ex, en, &ops, &vs, why, sizeof why);
                    if (st) printf("vt create: %d %s\n", st, why);
                    CHECK(st == 0); if (st) return 1;
                    uint32_t pfs[4]; size_t np = nvg_vt_pixel_formats(v, hevc ? NVG_VT_CODEC_HVC1 : NVG_VT_CODEC_AVC1, pfs, 4);
                    CHECK(np == 2 && pfs[0] == NVG_VT_PIX_420V && pfs[1] == NVG_VT_PIX_X420);
                }
                size_t sn = to_lenpfx(hevc, buf, nals, cnt, ub, ue, (size_t)n, sample);
                int st = nvg_vt_decode(vs, sample, sn, (uint64_t)pics, why, sizeof why);
                if (st) { printf("vt decode %d: %d %s\n", pics, st, why); fails++; break; }
                pics++; unit_begin = after_last_vcl; has_vcl = 0;
                /* as AVFoundation does when a movie opens paused: the first picture, FinishDelayedFrames, then the rest */
                if (pics == 1 && i < cnt) CHECK(nvg_vt_finish(vs, why, sizeof why) == 0);
                if (i == cnt) { CHECK(nvg_vt_finish(vs, why, sizeof why) == 0); total = vt_delivered; nvg_vt_destroy(vs); vs = NULL; CHECK(vt_bad == 0 && vt_order_ok); (void)vt_last_user; }
                goto vt_next;
            }
            if (!probed) {
                rc = nvg_vdec_probe(v, hevc ? NVG_VCODEC_H265 : NVG_VCODEC_H264, buf + ub, ue - ub, 1, why, sizeof why);
                if (rc) printf("probe: %s\n", why);
                CHECK(rc == 0); probed = 1;
            }
            rc = nvg_vdec_decode(d, buf + ub, ue - ub, 1, (uint64_t)pics, fr, &nf, why, sizeof why);
            if (rc == NVG_VIDEO_E_RECONFIG) {            /* the format changed: drain, then the same sample again */
                reconfigs++;
                nvg_frame dr[NVG_DPB_MAX_OUT]; int nd2;
                nvg_vdec_flush(d, dr, &nd2, why, sizeof why);
                for (int k = 0; k < nd2; k++) { stride[0] = stride[1] = 4096; CHECK(nvg_vdec_read(d, &dr[k], dst, stride, why, sizeof why) == 0); nvg_vdec_release(d, &dr[k]); }
                total += nd2;
                rc = nvg_vdec_decode(d, buf + ub, ue - ub, 1, (uint64_t)pics, fr, &nf, why, sizeof why);
            }
            if (rc) { printf("decode %d: rc %d %s\n", pics, rc, why); fails++; break; }
            for (int k = 0; k < nf; k++) {
                size_t bps = fr[k].bit_depth > 8 ? 2 : 1;
                stride[0] = stride[1] = 4096;
                CHECK(fr[k].width * bps <= stride[0] && (want_w == 0 || (fr[k].width == want_w && fr[k].height == want_h)));
                check_read_argument_guards(d, &fr[k], dst, stride);
                rc = nvg_vdec_read(d, &fr[k], dst, stride, why, sizeof why); CHECK(rc == 0);
                if (rc == 0) {   /* the double's pattern: plane 0 byte (x + 3y), plane 1 byte (7x + y), origin at the (zero) crop offset */
                    int ok = 1;
                    for (uint32_t y = 0; y < fr[k].height && ok; y++) for (size_t x = 0; x < fr[k].width * bps; x++) if (planes[0][y * stride[0] + x] != (uint8_t)(x + 3 * y)) { ok = 0; break; }
                    for (uint32_t y = 0; y < fr[k].height / 2 && ok; y++) for (size_t x = 0; x < fr[k].width * bps; x++) if (planes[1][y * stride[1] + x] != (uint8_t)(7 * x + y)) { ok = 0; break; }
                    CHECK(ok);
                }
                nvg_vdec_release(d, &fr[k]);
            }
            total += nf; pics++;
            unit_begin = after_last_vcl; has_vcl = 0;
        }
        vt_next:
        if (i < cnt && vcl) { has_vcl = 1; after_last_vcl = i + 1 < cnt ? nals[i + 1].start_off : (size_t)n; }
    }
    nvg_frame tail[NVG_DPB_MAX_OUT]; nvg_vdec_flush(d, tail, &nf, why, sizeof why);
    for (int k = 0; k < nf; k++) { stride[0] = stride[1] = 4096; CHECK(nvg_vdec_read(d, &tail[k], dst, stride, why, sizeof why) == 0); nvg_vdec_release(d, &tail[k]); }
    total += nf;
    CHECK(total == pics && decodes == pics && sessions_created == 1 && g_reset_seen == 1);
    CHECK(params_created >= 1 && params_created <= 3);
    CHECK(g_params_sps >= 1 && g_params_pps >= 1);
    printf("test_video %s: %d decode calls, %d output frames, %d sessions, %d parameter objects, %d copies\n", argv[1], decodes, total, sessions_created, params_created, copies);
    nvg_vdec_destroy(d); nvg_video_close(v); free(nals); free(buf);
    return fails || bad_calls ? 1 : 0;
}
