/* Host test of the Vulkan Video encode backend against a double of the driver's entry points. Nothing here touches a GPU and
 * the "bitstream" is made up: the double checks what the specification demands of every call (scopes, slot activation, layouts,
 * reference lists, rate control, aligned ranges, the copy of the input) and that the packets and GOP the backend builds are
 * coherent. It cannot say whether the hardware's output decodes: that needs the RTX (see README). usage: test_venc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_video.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define BAD(...) do { printf("double: "); printf(__VA_ARGS__); printf("\n"); fails++; } while (0)

struct mem { void *p; size_t n; };
struct dbuf { struct mem *m; size_t size; VkBufferUsageFlags usage; };
struct dimg { uint32_t w, h, layers; VkFormat fmt; VkImageUsageFlags usage; int layout[16]; };
static struct dimg *g_src, *g_dpb;
static uint8_t *g_src_data; static size_t g_src_n;           /* what the copy command put into the input image */
static int g_codec_op;
static int in_coding, query_active, cmd_open, slot_active[16], first_control, rc_disabled, g_encodes, g_status = 1, g_modes = 7;
static int g_idr_seen, g_last_idr, g_expect_refs;
static uint32_t g_slots, g_active, g_cw, g_ch;
static uint32_t g_q[3];
static int g_max_refs = 4, g_minqp = 0, g_maxqp = 51;

static VkResult VKAPI_CALL f_CreateInstance(const VkInstanceCreateInfo *i, const VkAllocationCallbacks *a, VkInstance *o) { (void)i; (void)a; *o = (VkInstance)(uintptr_t)8; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyInstance(VkInstance i, const VkAllocationCallbacks *a) { (void)i; (void)a; }
static VkResult VKAPI_CALL f_EnumPD(VkInstance i, uint32_t *n, VkPhysicalDevice *p) { (void)i; if (p) p[0] = (VkPhysicalDevice)(uintptr_t)16; *n = 1; return VK_SUCCESS; }
static void VKAPI_CALL f_GetPDProps(VkPhysicalDevice d, VkPhysicalDeviceProperties *p) { (void)d; memset(p, 0, sizeof *p); strcpy(p->deviceName, "double"); p->vendorID = 0x10de; }
static void VKAPI_CALL f_QFP2(VkPhysicalDevice d, uint32_t *n, VkQueueFamilyProperties2 *p)
{
    (void)d; *n = 3;
    if (!p) return;
    p[0].queueFamilyProperties.queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT; p[0].queueFamilyProperties.queueCount = 4;
    p[1].queueFamilyProperties.queueFlags = VK_QUEUE_VIDEO_DECODE_BIT_KHR | VK_QUEUE_TRANSFER_BIT; p[1].queueFamilyProperties.queueCount = 1;
    p[2].queueFamilyProperties.queueFlags = VK_QUEUE_VIDEO_ENCODE_BIT_KHR | VK_QUEUE_TRANSFER_BIT; p[2].queueFamilyProperties.queueCount = 1;
    for (int i = 0; i < 3; i++) {
        VkQueueFamilyVideoPropertiesKHR *v = p[i].pNext;
        if (v && v->sType == VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR)
            v->videoCodecOperations = i == 1 ? VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR
                : i == 2 ? (VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR | VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR | VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR) : 0;
    }
}
static void VKAPI_CALL f_MemProps(VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties *p)
{
    (void)d; memset(p, 0, sizeof *p);
    p->memoryTypeCount = 3; p->memoryHeapCount = 2;
    p->memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    p->memoryTypes[1].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT; p->memoryTypes[1].heapIndex = 1;
    p->memoryTypes[2].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT; p->memoryTypes[2].heapIndex = 1;
}
static const char *g_ext[] = { "VK_KHR_video_queue", "VK_KHR_video_decode_queue", "VK_KHR_video_decode_h264", "VK_KHR_video_encode_queue", "VK_KHR_video_encode_h264",
                               "VK_KHR_video_encode_h265", "VK_KHR_video_encode_av1" };
static VkResult VKAPI_CALL f_EnumExt(VkPhysicalDevice d, const char *l, uint32_t *n, VkExtensionProperties *p)
{
    (void)d; (void)l; *n = 7;
    if (p) for (int i = 0; i < 7; i++) { memset(&p[i], 0, sizeof p[i]); strcpy(p[i].extensionName, g_ext[i]); p[i].specVersion = 1; }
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
static int op_index(VkVideoCodecOperationFlagBitsKHR op) { return op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR ? 0 : op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR ? 1 : op == VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR ? 2 : -1; }
static VkResult VKAPI_CALL f_VideoCaps(VkPhysicalDevice d, const VkVideoProfileInfoKHR *p, VkVideoCapabilitiesKHR *c)
{
    (void)d;
    int ix = op_index(p->videoCodecOperation);
    if (ix < 0) return VK_ERROR_VIDEO_PROFILE_OPERATION_NOT_SUPPORTED_KHR;
    if (p->chromaSubsampling != VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR) return VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR;
    CHECK(p->pNext && ((const VkBaseInStructure *)p->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_USAGE_INFO_KHR);
    c->flags = 0; c->minBitstreamBufferOffsetAlignment = 256; c->minBitstreamBufferSizeAlignment = 128;
    c->pictureAccessGranularity = (VkExtent2D){ 16, 16 }; c->minCodedExtent = (VkExtent2D){ 64, 64 }; c->maxCodedExtent = (VkExtent2D){ 4096, 4096 };
    c->maxDpbSlots = 9; c->maxActiveReferencePictures = 8;
    memset(&c->stdHeaderVersion, 0, sizeof c->stdHeaderVersion); strcpy(c->stdHeaderVersion.extensionName, "std"); c->stdHeaderVersion.specVersion = 1;
    for (VkBaseOutStructure *s = (VkBaseOutStructure *)c->pNext; s; s = s->pNext) {
        if (s->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_CAPABILITIES_KHR) {
            VkVideoEncodeCapabilitiesKHR *e = (void *)s;
            e->rateControlModes = (uint32_t)g_modes; e->maxRateControlLayers = 1; e->maxBitrate = 1000000000ull; e->encodeInputPictureGranularity = (VkExtent2D){ 16, 16 };
            e->supportedEncodeFeedbackFlags = VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BUFFER_OFFSET_BIT_KHR | VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BYTES_WRITTEN_BIT_KHR;
        } else if (s->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_CAPABILITIES_KHR) {
            VkVideoEncodeH264CapabilitiesKHR *h = (void *)s; h->maxLevelIdc = STD_VIDEO_H264_LEVEL_IDC_6_2; h->maxPPictureL0ReferenceCount = (uint32_t)g_max_refs; h->minQp = g_minqp; h->maxQp = g_maxqp;
        } else if (s->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_CAPABILITIES_KHR) {
            VkVideoEncodeH265CapabilitiesKHR *h = (void *)s; h->maxLevelIdc = STD_VIDEO_H265_LEVEL_IDC_6_2; h->maxPPictureL0ReferenceCount = (uint32_t)g_max_refs; h->minQp = g_minqp; h->maxQp = g_maxqp;
            h->ctbSizes = VK_VIDEO_ENCODE_H265_CTB_SIZE_32_BIT_KHR | VK_VIDEO_ENCODE_H265_CTB_SIZE_64_BIT_KHR;
        } else if (s->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_CAPABILITIES_KHR) {
            VkVideoEncodeAV1CapabilitiesKHR *h = (void *)s; h->maxLevel = STD_VIDEO_AV1_LEVEL_6_3; h->codedPictureAlignment = (VkExtent2D){ 8, 8 };
            h->superblockSizes = VK_VIDEO_ENCODE_AV1_SUPERBLOCK_SIZE_64_BIT_KHR; h->maxSingleReferenceCount = (uint32_t)g_max_refs; h->singleReferenceNameMask = 0x7f;
            h->minQIndex = 0; h->maxQIndex = 255;
        }
    }
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_VideoFormats(VkPhysicalDevice d, const VkPhysicalDeviceVideoFormatInfoKHR *i, uint32_t *n, VkVideoFormatPropertiesKHR *p)
{
    (void)d; const VkVideoProfileListInfoKHR *l = i->pNext; *n = 1;
    CHECK(i->imageUsage & (VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR | VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR));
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
    CHECK(c->queueCreateInfoCount == 2 && c->pQueueCreateInfos[0].queueFamilyIndex == 1 && c->pQueueCreateInfos[1].queueFamilyIndex == 2);
    int eq = 0, e264 = 0, e265 = 0, e1 = 0;
    for (uint32_t i = 0; i < c->enabledExtensionCount; i++) {
        const char *n = c->ppEnabledExtensionNames[i];
        eq |= !strcmp(n, "VK_KHR_video_encode_queue"); e264 |= !strcmp(n, "VK_KHR_video_encode_h264"); e265 |= !strcmp(n, "VK_KHR_video_encode_h265"); e1 |= !strcmp(n, "VK_KHR_video_encode_av1");
    }
    CHECK(eq && e264 && e265 && e1);
    *o = (VkDevice)(uintptr_t)24; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyDevice(VkDevice d, const VkAllocationCallbacks *a) { (void)d; (void)a; }
static void VKAPI_CALL f_GetQueue(VkDevice d, uint32_t f, uint32_t i, VkQueue *q) { (void)d; CHECK((f == 1 || f == 2) && i == 0); *q = (VkQueue)(uintptr_t)(32 + f); }

static int g_main, g_sess_idc;   /* H.264 Main asked for; profile_idc of the session's profile */
static VkResult VKAPI_CALL f_CreateSession(VkDevice d, const VkVideoSessionCreateInfoKHR *c, const VkAllocationCallbacks *a, VkVideoSessionKHR *o)
{
    (void)d; (void)a;
    CHECK(c->queueFamilyIndex == 2 && c->pVideoProfile && c->maxDpbSlots >= 2 && c->maxActiveReferencePictures >= 1 && c->maxActiveReferencePictures < c->maxDpbSlots);
    CHECK(c->pictureFormat == c->referencePictureFormat && c->pStdHeaderVersion && c->pNext);
    g_sess_idc = -1;
    for (const VkBaseInStructure *q = c->pVideoProfile->pNext; q; q = q->pNext)
        if (q->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_PROFILE_INFO_KHR) g_sess_idc = (int)((const VkVideoEncodeH264ProfileInfoKHR *)q)->stdProfileIdc;
    g_codec_op = (int)c->pVideoProfile->videoCodecOperation; g_slots = c->maxDpbSlots; g_active = c->maxActiveReferencePictures; g_cw = c->maxCodedExtent.width; g_ch = c->maxCodedExtent.height;
    CHECK(g_cw % 16 == 0 && g_ch % 8 == 0);
    memset(slot_active, 0, sizeof slot_active); first_control = 0; in_coding = 0;
    *o = (VkVideoSessionKHR)(uintptr_t)777; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroySession(VkDevice d, VkVideoSessionKHR s, const VkAllocationCallbacks *a) { (void)d; (void)s; (void)a; }
static VkResult VKAPI_CALL f_SessionMemReq(VkDevice d, VkVideoSessionKHR s, uint32_t *n, VkVideoSessionMemoryRequirementsKHR *r)
{
    (void)d; (void)s; *n = 2;
    if (r) for (int i = 0; i < 2; i++) { r[i].memoryBindIndex = (uint32_t)i; r[i].memoryRequirements.size = 4096; r[i].memoryRequirements.alignment = 256; r[i].memoryRequirements.memoryTypeBits = 1; }
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_BindSessionMem(VkDevice d, VkVideoSessionKHR s, uint32_t n, const VkBindVideoSessionMemoryInfoKHR *b) { (void)d; (void)s; (void)b; CHECK(n == 2); return VK_SUCCESS; }
static VkResult VKAPI_CALL f_CreateParams(VkDevice d, const VkVideoSessionParametersCreateInfoKHR *c, const VkAllocationCallbacks *a, VkVideoSessionParametersKHR *o)
{
    (void)d; (void)a; CHECK(c->videoSession);
    const VkBaseInStructure *p = c->pNext;
    CHECK(p != NULL);
    if (p->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR) {
        const VkVideoEncodeH264SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pParametersAddInfo && h->pParametersAddInfo->stdSPSCount == 1 && h->pParametersAddInfo->stdPPSCount == 1);
        const StdVideoH264SequenceParameterSet *s = h->pParametersAddInfo->pStdSPSs;
        CHECK(s->pic_width_in_mbs_minus1 + 1 == g_cw / 16 && s->pic_height_in_map_units_minus1 + 1 == g_ch / 16 && s->max_num_ref_frames == g_active && s->flags.frame_mbs_only_flag);
        CHECK(s->pic_order_cnt_type == STD_VIDEO_H264_POC_TYPE_0 && s->pSequenceParameterSetVui && s->pSequenceParameterSetVui->time_scale % 2 == 0);
        CHECK(h->pParametersAddInfo->pStdPPSs->seq_parameter_set_id == s->seq_parameter_set_id);
        {   /* the SPS names the session's profile; Main has no 8x8 transform */
            int want = g_main ? STD_VIDEO_H264_PROFILE_IDC_MAIN : STD_VIDEO_H264_PROFILE_IDC_HIGH;
            CHECK((int)s->profile_idc == want && g_sess_idc == want);
            CHECK(!h->pParametersAddInfo->pStdPPSs->flags.transform_8x8_mode_flag == !!g_main);
        }
    } else if (p->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_CREATE_INFO_KHR) {
        const VkVideoEncodeH265SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pParametersAddInfo && h->pParametersAddInfo->stdVPSCount == 1 && h->pParametersAddInfo->stdSPSCount == 1 && h->pParametersAddInfo->stdPPSCount == 1);
        const StdVideoH265SequenceParameterSet *s = h->pParametersAddInfo->pStdSPSs;
        CHECK(s->pic_width_in_luma_samples == g_cw && s->pic_height_in_luma_samples == g_ch && s->pProfileTierLevel && s->pDecPicBufMgr && s->pDecPicBufMgr->max_dec_pic_buffering_minus1[0] == g_active);
        {   /* NVENC codes the transform tree over its whole range: a smaller depth makes every P picture undecodable */
            int depth = (s->log2_min_luma_coding_block_size_minus3 + 3 + s->log2_diff_max_min_luma_coding_block_size) - (s->log2_min_luma_transform_block_size_minus2 + 2);
            CHECK(s->max_transform_hierarchy_depth_inter == depth && s->max_transform_hierarchy_depth_intra == depth);
        }
        CHECK(s->log2_min_luma_coding_block_size_minus3 + 3 + s->log2_diff_max_min_luma_coding_block_size >= 4 && s->log2_diff_max_min_luma_coding_block_size <= 3);
        CHECK(g_cw % (1u << (s->log2_min_luma_coding_block_size_minus3 + 3)) == 0);
    } else if (p->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR) {
        const VkVideoEncodeAV1SessionParametersCreateInfoKHR *h = (const void *)p;
        CHECK(h->pStdSequenceHeader && h->pStdSequenceHeader->pColorConfig && h->stdOperatingPointCount >= 1);
        CHECK((uint32_t)h->pStdSequenceHeader->max_frame_width_minus_1 + 1 == g_cw && (uint32_t)h->pStdSequenceHeader->max_frame_height_minus_1 + 1 == g_ch);
        CHECK(h->pStdSequenceHeader->flags.enable_order_hint && h->pStdSequenceHeader->order_hint_bits_minus_1 == 7);
    } else BAD("unknown parameters create info %d", p->sType);
    *o = (VkVideoSessionParametersKHR)(uintptr_t)64; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyParams(VkDevice d, VkVideoSessionParametersKHR p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
static VkResult VKAPI_CALL f_GetEncParams(VkDevice d, const VkVideoEncodeSessionParametersGetInfoKHR *i, VkVideoEncodeSessionParametersFeedbackInfoKHR *fb, size_t *n, void *data)
{
    (void)d; (void)fb; CHECK(i->videoSessionParameters);
    static const uint8_t h264[] = { 0, 0, 0, 1, 0x67, 1, 2, 3, 0, 0, 0, 1, 0x68, 4 };
    static const uint8_t h265[] = { 0, 0, 0, 1, 0x40, 1, 9, 0, 0, 0, 1, 0x42, 1, 8, 0, 0, 0, 1, 0x44, 1, 7 };
    static const uint8_t av1[] = { 0x0a, 0x05, 1, 2, 3, 4, 5 };
    const uint8_t *src = g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR ? h264 : g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR ? h265 : av1;
    size_t sz = g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR ? sizeof h264 : g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR ? sizeof h265 : sizeof av1;
    if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR) { const VkVideoEncodeH264SessionParametersGetInfoKHR *g = i->pNext; CHECK(g && g->writeStdSPS && g->writeStdPPS); }
    if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR) { const VkVideoEncodeH265SessionParametersGetInfoKHR *g = i->pNext; CHECK(g && g->writeStdVPS && g->writeStdSPS && g->writeStdPPS); }
    if (data) { CHECK(*n >= sz); memcpy(data, src, sz); }
    *n = sz; return VK_SUCCESS;
}
static VkResult VKAPI_CALL f_CreateImage(VkDevice d, const VkImageCreateInfo *c, const VkAllocationCallbacks *a, VkImage *o)
{
    (void)d; (void)a;
    CHECK(c->pNext && ((const VkBaseInStructure *)c->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR);
    struct dimg *i = calloc(1, sizeof *i); i->w = c->extent.width; i->h = c->extent.height; i->layers = c->arrayLayers; i->fmt = c->format; i->usage = c->usage;
    CHECK(i->w == g_cw && i->h == g_ch && i->layers <= 16);
    if (c->usage & VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR) { CHECK((c->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) && c->arrayLayers == 1); g_src = i; }
    else { CHECK((c->usage & VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR) && c->arrayLayers == g_slots); g_dpb = i; }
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
    (void)d; (void)a; CHECK(c->viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY); *o = (VkImageView)((uintptr_t)c->image + 1); return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyView(VkDevice d, VkImageView v, const VkAllocationCallbacks *a) { (void)d; (void)v; (void)a; }
static VkResult VKAPI_CALL f_CreateBuffer(VkDevice d, const VkBufferCreateInfo *c, const VkAllocationCallbacks *a, VkBuffer *o)
{
    (void)d; (void)a; struct dbuf *b = calloc(1, sizeof *b); b->size = c->size; b->usage = c->usage; *o = (VkBuffer)(uintptr_t)b;
    if (c->usage & VK_BUFFER_USAGE_VIDEO_ENCODE_DST_BIT_KHR) CHECK(c->pNext && ((const VkBaseInStructure *)c->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR);
    return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyBuffer(VkDevice d, VkBuffer b, const VkAllocationCallbacks *a) { (void)d; (void)a; free((void *)(uintptr_t)b); }
static void VKAPI_CALL f_BufReq(VkDevice d, VkBuffer b, VkMemoryRequirements *r) { (void)d; r->size = ((struct dbuf *)(uintptr_t)b)->size; r->alignment = 256; r->memoryTypeBits = 0xe; }
static VkResult VKAPI_CALL f_BindBuf(VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize o) { (void)d; CHECK(o == 0); ((struct dbuf *)(uintptr_t)b)->m = (void *)(uintptr_t)m; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_Map(VkDevice d, VkDeviceMemory m, VkDeviceSize o, VkDeviceSize s, VkMemoryMapFlags f, void **p) { (void)d; (void)o; (void)s; (void)f; *p = ((struct mem *)(uintptr_t)m)->p; return VK_SUCCESS; }
static void VKAPI_CALL f_Unmap(VkDevice d, VkDeviceMemory m) { (void)d; (void)m; }
static VkResult VKAPI_CALL f_Flush(VkDevice d, uint32_t n, const VkMappedMemoryRange *r) { (void)d; (void)n; (void)r; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_CreatePool(VkDevice d, const VkCommandPoolCreateInfo *c, const VkAllocationCallbacks *a, VkCommandPool *o) { (void)d; (void)a; CHECK(c->queueFamilyIndex == 2); *o = (VkCommandPool)(uintptr_t)40; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
static VkResult VKAPI_CALL f_AllocCmd(VkDevice d, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *o) { (void)d; (void)i; o[0] = (VkCommandBuffer)(uintptr_t)48; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_BeginCmd(VkCommandBuffer c, const VkCommandBufferBeginInfo *i) { (void)c; (void)i; if (cmd_open) BAD("BeginCommandBuffer while recording"); cmd_open = 1; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_EndCmd(VkCommandBuffer c) { (void)c; if (!cmd_open || in_coding) BAD("EndCommandBuffer inside a video coding scope"); cmd_open = 0; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_ResetCmd(VkCommandBuffer c, VkCommandBufferResetFlags f) { (void)c; (void)f; cmd_open = 0; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_CreateQP(VkDevice d, const VkQueryPoolCreateInfo *c, const VkAllocationCallbacks *a, VkQueryPool *o)
{
    (void)d; (void)a;
    CHECK(c->queryType == VK_QUERY_TYPE_VIDEO_ENCODE_FEEDBACK_KHR && c->queryCount == 1);
    const VkQueryPoolVideoEncodeFeedbackCreateInfoKHR *f = c->pNext;
    CHECK(f && f->sType == VK_STRUCTURE_TYPE_QUERY_POOL_VIDEO_ENCODE_FEEDBACK_CREATE_INFO_KHR && (f->encodeFeedbackFlags & 3) == 3);
    CHECK(f->pNext && ((const VkBaseInStructure *)f->pNext)->sType == VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR);
    *o = (VkQueryPool)(uintptr_t)56; return VK_SUCCESS;
}
static void VKAPI_CALL f_DestroyQP(VkDevice d, VkQueryPool q, const VkAllocationCallbacks *a) { (void)d; (void)q; (void)a; }
static void VKAPI_CALL f_CmdResetQP(VkCommandBuffer c, VkQueryPool q, uint32_t f, uint32_t n) { (void)c; (void)q; (void)f; (void)n; if (in_coding) BAD("vkCmdResetQueryPool inside the video coding scope"); }
static VkResult VKAPI_CALL f_CreateFence(VkDevice d, const VkFenceCreateInfo *c, const VkAllocationCallbacks *a, VkFence *o) { (void)d; (void)c; (void)a; *o = (VkFence)(uintptr_t)72; return VK_SUCCESS; }
static void VKAPI_CALL f_DestroyFence(VkDevice d, VkFence f, const VkAllocationCallbacks *a) { (void)d; (void)f; (void)a; }
static VkResult VKAPI_CALL f_WaitFences(VkDevice d, uint32_t n, const VkFence *f, VkBool32 w, uint64_t t) { (void)d; (void)n; (void)f; (void)w; (void)t; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_ResetFences(VkDevice d, uint32_t n, const VkFence *f) { (void)d; (void)n; (void)f; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_Submit(VkQueue q, uint32_t n, const VkSubmitInfo *s, VkFence f) { CHECK((uintptr_t)q == 34 && n == 1 && s[0].commandBufferCount == 1 && f); return VK_SUCCESS; }
static VkResult VKAPI_CALL f_QWait(VkQueue q) { (void)q; return VK_SUCCESS; }
static VkResult VKAPI_CALL f_GetQR(VkDevice d, VkQueryPool q, uint32_t first, uint32_t n, size_t ds, void *data, VkDeviceSize stride, VkQueryResultFlags fl)
{
    (void)d; (void)q; CHECK(first == 0 && n == 1 && ds >= 12 && stride >= 12 && (fl & VK_QUERY_RESULT_WITH_STATUS_BIT_KHR));
    memcpy(data, g_q, 12); return VK_SUCCESS;
}
static void VKAPI_CALL f_CmdBeginQ(VkCommandBuffer c, VkQueryPool q, uint32_t i, VkQueryControlFlags f) { (void)c; (void)q; (void)i; (void)f; if (!in_coding) BAD("BeginQuery outside the video coding scope"); query_active = 1; }
static void VKAPI_CALL f_CmdEndQ(VkCommandBuffer c, VkQueryPool q, uint32_t i) { (void)c; (void)q; (void)i; if (!query_active) BAD("EndQuery without BeginQuery"); query_active = 0; }
static void VKAPI_CALL f_Barrier2(VkCommandBuffer c, const VkDependencyInfo *di)
{
    (void)c;
    for (uint32_t k = 0; k < di->imageMemoryBarrierCount; k++) {
        const VkImageMemoryBarrier2 *b = &di->pImageMemoryBarriers[k];
        struct dimg *i = (void *)(uintptr_t)b->image;
        if (in_coding) BAD("barrier inside the video coding scope");
        for (uint32_t l = b->subresourceRange.baseArrayLayer; l < b->subresourceRange.baseArrayLayer + b->subresourceRange.layerCount; l++) {
            if (b->oldLayout != VK_IMAGE_LAYOUT_UNDEFINED && i->layout[l] != (int)b->oldLayout) BAD("barrier old layout %d but the image is in %d", b->oldLayout, i->layout[l]);
            i->layout[l] = (int)b->newLayout;
        }
    }
}
static void VKAPI_CALL f_CopyB2I(VkCommandBuffer c, VkBuffer b, VkImage im, VkImageLayout l, uint32_t n, const VkBufferImageCopy *r)
{
    (void)c; struct dbuf *buf = (void *)(uintptr_t)b; struct dimg *img = (void *)(uintptr_t)im;
    CHECK(img == g_src && l == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && img->layout[0] == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && n == 2);
    CHECK(r[0].imageSubresource.aspectMask == VK_IMAGE_ASPECT_PLANE_0_BIT && r[1].imageSubresource.aspectMask == VK_IMAGE_ASPECT_PLANE_1_BIT);
    size_t bps = img->fmt == VK_FORMAT_G8_B8R8_2PLANE_420_UNORM ? 1 : 2;
    CHECK(r[0].imageExtent.width == img->w && r[0].imageExtent.height == img->h && r[1].imageExtent.width == img->w / 2 && r[1].imageExtent.height == img->h / 2);
    CHECK(r[0].bufferOffset == 0 && r[1].bufferOffset == (size_t)img->w * img->h * bps && r[0].bufferRowLength == img->w && r[1].bufferRowLength == img->w / 2);
    size_t need = (size_t)img->w * img->h * bps * 3 / 2; CHECK(buf->size >= need);
    free(g_src_data); g_src_data = malloc(need); memcpy(g_src_data, buf->m->p, need); g_src_n = need;
}
static void VKAPI_CALL f_CmdDecode(VkCommandBuffer c, const VkVideoDecodeInfoKHR *i) { (void)c; (void)i; BAD("decode called"); }

static void VKAPI_CALL f_CmdBegin(VkCommandBuffer c, const VkVideoBeginCodingInfoKHR *b)
{
    (void)c; if (in_coding) BAD("nested begin"); in_coding = 1;
    CHECK(b->videoSession && b->videoSessionParameters);
    for (uint32_t i = 0; i < b->referenceSlotCount; i++) {
        const VkVideoReferenceSlotInfoKHR *s = &b->pReferenceSlots[i];
        CHECK(s->pPictureResource != NULL);
        if (s->slotIndex >= 0) {
            if (!slot_active[s->slotIndex]) BAD("begin lists inactive slot %d as a reference", s->slotIndex);
            CHECK(s->pPictureResource->baseArrayLayer == (uint32_t)s->slotIndex);
        }
    }
}
static void VKAPI_CALL f_CmdEnd(VkCommandBuffer c, const VkVideoEndCodingInfoKHR *e) { (void)c; (void)e; if (!in_coding) BAD("end without begin"); if (query_active) BAD("end with an active query"); in_coding = 0; }
static void VKAPI_CALL f_CmdControl(VkCommandBuffer c, const VkVideoCodingControlInfoKHR *i)
{
    (void)c; if (!in_coding) BAD("control outside the scope");
    if (!first_control && !(i->flags & VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR)) BAD("first control without RESET");
    first_control = 1;
    if (i->flags & VK_VIDEO_CODING_CONTROL_ENCODE_RATE_CONTROL_BIT_KHR) {
        const VkVideoEncodeRateControlInfoKHR *rc = i->pNext;
        CHECK(rc && rc->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_RATE_CONTROL_INFO_KHR && rc->pNext);
        rc_disabled = rc->rateControlMode == VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR;
        if (rc_disabled) CHECK(rc->layerCount == 0);
        else { CHECK(rc->layerCount == 1 && rc->pLayers && rc->pLayers[0].averageBitrate > 0 && rc->pLayers[0].maxBitrate >= rc->pLayers[0].averageBitrate && rc->pLayers[0].frameRateDenominator > 0 && rc->virtualBufferSizeInMs > 0); }
    }
}

static void VKAPI_CALL f_CmdEncode(VkCommandBuffer c, const VkVideoEncodeInfoKHR *e)
{
    (void)c;
    if (!in_coding || !query_active) { BAD("encode outside the scope or without the feedback query"); return; }
    struct dbuf *dst = (void *)(uintptr_t)e->dstBuffer;
    CHECK(dst->usage & VK_BUFFER_USAGE_VIDEO_ENCODE_DST_BIT_KHR);
    CHECK(e->dstBufferOffset % 256 == 0 && e->dstBufferRange % 128 == 0 && e->dstBufferOffset + e->dstBufferRange <= dst->size && e->dstBufferRange > 0);
    CHECK(g_src && g_src->layout[0] == VK_IMAGE_LAYOUT_VIDEO_ENCODE_SRC_KHR);
    CHECK(e->srcPictureResource.codedExtent.width == g_cw && e->srcPictureResource.codedExtent.height == g_ch && e->srcPictureResource.baseArrayLayer == 0);
    CHECK(e->pSetupReferenceSlot && e->pSetupReferenceSlot->slotIndex >= 0 && (uint32_t)e->pSetupReferenceSlot->slotIndex < g_slots && e->pSetupReferenceSlot->pPictureResource);
    CHECK(e->pSetupReferenceSlot->pPictureResource->baseArrayLayer == (uint32_t)e->pSetupReferenceSlot->slotIndex);
    CHECK(e->referenceSlotCount <= g_active);
    for (uint32_t i = 0; i < e->referenceSlotCount; i++) {
        CHECK(e->pReferenceSlots[i].slotIndex != e->pSetupReferenceSlot->slotIndex && e->pReferenceSlots[i].slotIndex >= 0 && slot_active[e->pReferenceSlots[i].slotIndex]);
        CHECK(e->pReferenceSlots[i].pPictureResource && e->pReferenceSlots[i].pNext);
    }
    int idr = 0; int32_t qp = -1;
    uint32_t nref = e->referenceSlotCount;
    if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR) {
        const VkVideoEncodeH264PictureInfoKHR *pi = e->pNext;
        CHECK(pi && pi->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_PICTURE_INFO_KHR && pi->naluSliceEntryCount == 1 && pi->pStdPictureInfo && pi->pNaluSliceEntries[0].pStdSliceHeader);
        const StdVideoEncodeH264PictureInfo *p = pi->pStdPictureInfo; const StdVideoEncodeH264SliceHeader *sh = pi->pNaluSliceEntries[0].pStdSliceHeader;
        idr = p->flags.IdrPicFlag; qp = pi->pNaluSliceEntries[0].constantQp;
        CHECK(p->flags.is_reference && p->pRefLists);
        if (idr) { CHECK(nref == 0 && p->primary_pic_type == STD_VIDEO_H264_PICTURE_TYPE_IDR && sh->slice_type == STD_VIDEO_H264_SLICE_TYPE_I && p->frame_num == 0 && p->PicOrderCnt == 0); }
        else {
            CHECK(nref >= 1 && p->primary_pic_type == STD_VIDEO_H264_PICTURE_TYPE_P && sh->slice_type == STD_VIDEO_H264_SLICE_TYPE_P && p->PicOrderCnt == 2 * (int32_t)p->frame_num);
            CHECK((uint32_t)p->pRefLists->num_ref_idx_l0_active_minus1 + 1 == nref && sh->flags.num_ref_idx_active_override_flag == (nref != 1));
            for (uint32_t k = 0; k < 16; k++) CHECK(p->pRefLists->RefPicList0[k] == (k < nref ? e->pReferenceSlots[k].slotIndex : 0xFF) && p->pRefLists->RefPicList1[k] == 0xFF);
            /* newest first: frame_num strictly decreasing along the list */
            uint32_t prev = p->frame_num;
            for (uint32_t k = 0; k < nref; k++) { const VkVideoEncodeH264DpbSlotInfoKHR *ds = e->pReferenceSlots[k].pNext; CHECK(ds && ds->pStdReferenceInfo && ds->pStdReferenceInfo->FrameNum < prev); prev = ds->pStdReferenceInfo->FrameNum; }
        }
        const VkVideoEncodeH264DpbSlotInfoKHR *su = e->pSetupReferenceSlot->pNext;
        CHECK(su && su->pStdReferenceInfo && su->pStdReferenceInfo->FrameNum == p->frame_num && su->pStdReferenceInfo->PicOrderCnt == p->PicOrderCnt);
    } else if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR) {
        const VkVideoEncodeH265PictureInfoKHR *pi = e->pNext;
        CHECK(pi && pi->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_PICTURE_INFO_KHR && pi->naluSliceSegmentEntryCount == 1 && pi->pStdPictureInfo && pi->pNaluSliceSegmentEntries[0].pStdSliceSegmentHeader);
        const StdVideoEncodeH265PictureInfo *p = pi->pStdPictureInfo; const StdVideoEncodeH265SliceSegmentHeader *sh = pi->pNaluSliceSegmentEntries[0].pStdSliceSegmentHeader;
        idr = p->pic_type == STD_VIDEO_H265_PICTURE_TYPE_IDR; qp = pi->pNaluSliceSegmentEntries[0].constantQp;
        CHECK(p->flags.is_reference && p->pRefLists && sh->flags.first_slice_segment_in_pic_flag);
        if (idr) { CHECK(nref == 0 && sh->slice_type == STD_VIDEO_H265_SLICE_TYPE_I && p->PicOrderCntVal == 0 && p->flags.IrapPicFlag); }
        else {
            CHECK(nref >= 1 && sh->slice_type == STD_VIDEO_H265_SLICE_TYPE_P && p->pShortTermRefPicSet && p->pShortTermRefPicSet->num_negative_pics == nref && p->pShortTermRefPicSet->num_positive_pics == 0);
            CHECK(p->pShortTermRefPicSet->used_by_curr_pic_s0_flag == (1u << nref) - 1);
            int32_t poc = p->PicOrderCntVal;
            for (uint32_t k = 0; k < nref; k++) {
                const VkVideoEncodeH265DpbSlotInfoKHR *ds = e->pReferenceSlots[k].pNext; CHECK(ds && ds->pStdReferenceInfo);
                poc -= p->pShortTermRefPicSet->delta_poc_s0_minus1[k] + 1;
                CHECK(ds->pStdReferenceInfo->PicOrderCntVal == poc);               /* the RPS names exactly the pictures in the list */
                CHECK(p->pRefLists->RefPicList0[k] == e->pReferenceSlots[k].slotIndex);
            }
            CHECK((uint32_t)p->pRefLists->num_ref_idx_l0_active_minus1 + 1 == nref && p->pRefLists->RefPicList0[nref] == 0xFF);
        }
        CHECK(sh->MaxNumMergeCand >= 1);
    } else {
        const VkVideoEncodeAV1PictureInfoKHR *pi = e->pNext;
        CHECK(pi && pi->sType == VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_PICTURE_INFO_KHR && pi->pStdPictureInfo);
        const StdVideoEncodeAV1PictureInfo *p = pi->pStdPictureInfo;
        idr = p->frame_type == STD_VIDEO_AV1_FRAME_TYPE_KEY; qp = (int32_t)pi->constantQIndex;
        CHECK(p->pTileInfo && p->pTileInfo->pMiColStarts && p->pTileInfo->pMiRowStarts && p->pTileInfo->pWidthInSbsMinus1 && p->pQuantization && p->pSegmentation && p->pLoopFilter && p->pCDEF && p->pLoopRestoration && p->pGlobalMotion);
        CHECK(p->flags.show_frame && p->pQuantization->base_q_idx == (rc_disabled ? pi->constantQIndex : p->pQuantization->base_q_idx));
        CHECK(p->pTileInfo->pMiColStarts[1] == 2 * ((g_cw + 7) >> 3) && p->pTileInfo->pMiRowStarts[1] == 2 * ((g_ch + 7) >> 3));
        if (idr) { CHECK(nref == 0 && pi->predictionMode == VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_INTRA_ONLY_KHR && p->refresh_frame_flags == 0xFF && p->primary_ref_frame == STD_VIDEO_AV1_PRIMARY_REF_NONE); }
        else {
            CHECK(nref >= 1 && pi->predictionMode == VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_SINGLE_REFERENCE_KHR && p->primary_ref_frame == 0);
            CHECK(p->refresh_frame_flags == (1u << e->pSetupReferenceSlot->slotIndex));
            int named = 0;
            for (int n = 0; n < 7; n++) {
                int s = pi->referenceNameSlotIndices[n];
                if (s < 0) continue;
                named++; int found = 0;
                for (uint32_t k = 0; k < nref; k++) found |= e->pReferenceSlots[k].slotIndex == s;
                CHECK(found && p->ref_frame_idx[n] == s);
            }
            CHECK((uint32_t)named == nref);
            CHECK(pi->referenceNameSlotIndices[0] == e->pReferenceSlots[0].slotIndex);   /* LAST is the newest picture */
        }
    }
    if (rc_disabled) CHECK(qp >= g_minqp && qp <= (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR ? 255 : g_maxqp)); else if (g_codec_op != VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR) CHECK(qp == 0);
    CHECK(g_encodes == 0 || idr == (g_expect_refs == 0));
    g_last_idr = idr; g_idr_seen += idr; g_encodes++;
    slot_active[e->pSetupReferenceSlot->slotIndex] = 1;
    if (idr) { for (uint32_t s = 0; s < g_slots; s++) if ((int)s != e->pSetupReferenceSlot->slotIndex) slot_active[s] = 0; }
    /* the "bitstream": a NAL/OBU header and a payload that depends on the picture */
    uint8_t *w = (uint8_t *)dst->m->p + e->dstBufferOffset;
    size_t n = idr ? 900 : 200, k = 0;
    if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR) { w[k++] = 0; w[k++] = 0; w[k++] = 0; w[k++] = 1; w[k++] = idr ? 0x65 : 0x41; }
    else if (g_codec_op == VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR) { w[k++] = 0; w[k++] = 0; w[k++] = 0; w[k++] = 1; w[k++] = idr ? 0x26 : 0x02; w[k++] = 1; }
    else { w[k++] = 0x32; w[k++] = 0x80; }
    for (; k < n; k++) w[k] = (uint8_t)(k * 7 + (uint8_t)g_encodes);
    g_q[0] = (uint32_t)e->dstBufferOffset; g_q[1] = (uint32_t)n; g_q[2] = (uint32_t)g_status;
}

struct fn { const char *n; void *f; };
static const struct fn g_fns[] = {
    { "vkCreateInstance", f_CreateInstance }, { "vkDestroyInstance", f_DestroyInstance }, { "vkEnumeratePhysicalDevices", f_EnumPD }, { "vkGetPhysicalDeviceProperties", f_GetPDProps },
    { "vkGetPhysicalDeviceQueueFamilyProperties2", f_QFP2 }, { "vkGetPhysicalDeviceMemoryProperties", f_MemProps }, { "vkEnumerateDeviceExtensionProperties", f_EnumExt },
    { "vkGetPhysicalDeviceFeatures2", f_Features2 }, { "vkGetPhysicalDeviceVideoCapabilitiesKHR", f_VideoCaps }, { "vkGetPhysicalDeviceVideoFormatPropertiesKHR", f_VideoFormats },
    { "vkCreateDevice", f_CreateDevice }, { "vkDestroyDevice", f_DestroyDevice }, { "vkGetDeviceQueue", f_GetQueue }, { "vkCreateVideoSessionKHR", f_CreateSession },
    { "vkDestroyVideoSessionKHR", f_DestroySession }, { "vkGetVideoSessionMemoryRequirementsKHR", f_SessionMemReq }, { "vkBindVideoSessionMemoryKHR", f_BindSessionMem },
    { "vkCreateVideoSessionParametersKHR", f_CreateParams }, { "vkDestroyVideoSessionParametersKHR", f_DestroyParams }, { "vkGetEncodedVideoSessionParametersKHR", f_GetEncParams },
    { "vkCreateImage", f_CreateImage }, { "vkDestroyImage", f_DestroyImage }, { "vkGetImageMemoryRequirements", f_ImgReq }, { "vkAllocateMemory", f_AllocMem }, { "vkFreeMemory", f_FreeMem },
    { "vkBindImageMemory", f_BindImg }, { "vkCreateImageView", f_CreateView }, { "vkDestroyImageView", f_DestroyView }, { "vkCreateBuffer", f_CreateBuffer }, { "vkDestroyBuffer", f_DestroyBuffer },
    { "vkGetBufferMemoryRequirements", f_BufReq }, { "vkBindBufferMemory", f_BindBuf }, { "vkMapMemory", f_Map }, { "vkUnmapMemory", f_Unmap }, { "vkFlushMappedMemoryRanges", f_Flush },
    { "vkInvalidateMappedMemoryRanges", f_Flush }, { "vkCreateCommandPool", f_CreatePool }, { "vkDestroyCommandPool", f_DestroyPool }, { "vkAllocateCommandBuffers", f_AllocCmd },
    { "vkBeginCommandBuffer", f_BeginCmd }, { "vkEndCommandBuffer", f_EndCmd }, { "vkResetCommandBuffer", f_ResetCmd }, { "vkCmdBeginVideoCodingKHR", f_CmdBegin },
    { "vkCmdEndVideoCodingKHR", f_CmdEnd }, { "vkCmdControlVideoCodingKHR", f_CmdControl }, { "vkCmdDecodeVideoKHR", f_CmdDecode }, { "vkCmdEncodeVideoKHR", f_CmdEncode },
    { "vkCmdPipelineBarrier2", f_Barrier2 }, { "vkCmdCopyBufferToImage", f_CopyB2I }, { "vkCreateFence", f_CreateFence }, { "vkDestroyFence", f_DestroyFence },
    { "vkWaitForFences", f_WaitFences }, { "vkResetFences", f_ResetFences }, { "vkQueueSubmit", f_Submit }, { "vkCreateQueryPool", f_CreateQP }, { "vkDestroyQueryPool", f_DestroyQP },
    { "vkCmdResetQueryPool", f_CmdResetQP }, { "vkGetQueryPoolResults", f_GetQR }, { "vkCmdBeginQuery", f_CmdBeginQ }, { "vkCmdEndQuery", f_CmdEndQ }, { "vkQueueWaitIdle", f_QWait },
};
static PFN_vkVoidFunction VKAPI_CALL gdpa(VkDevice d, const char *n);
static PFN_vkVoidFunction VKAPI_CALL gipa(VkInstance i, const char *n)
{
    if (!strcmp(n, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)gdpa;
    (void)i;
    for (size_t k = 0; k < sizeof g_fns / sizeof *g_fns; k++) if (!strcmp(g_fns[k].n, n)) return (PFN_vkVoidFunction)g_fns[k].f;
    return NULL;
}
static PFN_vkVoidFunction VKAPI_CALL gdpa(VkDevice d, const char *n) { (void)d; return gipa(NULL, n); }

/* ---------------------------------------------------------------- tests */
static nvg_video *g_v;
static void reset_double(void) { memset(slot_active, 0, sizeof slot_active); g_encodes = g_idr_seen = 0; g_status = 1; first_control = 0; free(g_src_data); g_src_data = NULL; }

/* the padded input the backend must have put into the input image */
static void check_input(const nvg_venc_config *c, uint32_t cw, uint32_t ch, const uint8_t *y, size_t ys, const uint8_t *uv, size_t uvs)
{
    size_t bps = c->bit_depth == 8 ? 1 : 2;
    CHECK(g_src_data && g_src_n == (size_t)cw * ch * bps * 3 / 2);
    if (!g_src_data) return;
    for (uint32_t r = 0; r < ch; r++) for (uint32_t x = 0; x < cw; x++) {
        uint32_t sx = x < c->width ? x : c->width - 1, sy = r < c->height ? r : c->height - 1;
        if (memcmp(g_src_data + ((size_t)r * cw + x) * bps, y + sy * ys + sx * bps, bps)) { CHECK(0 && "luma"); return; }
    }
    const uint8_t *cp = g_src_data + (size_t)cw * ch * bps;
    for (uint32_t r = 0; r < ch / 2; r++) for (uint32_t x = 0; x < cw / 2; x++) {
        uint32_t sx = x < c->width / 2 ? x : c->width / 2 - 1, sy = r < c->height / 2 ? r : c->height / 2 - 1;
        if (memcmp(cp + ((size_t)r * (cw / 2) + x) * 2 * bps, uv + sy * uvs + sx * 2 * bps, 2 * bps)) { CHECK(0 && "chroma"); return; }
    }
}

static void run_codec(int codec, int depth, int rate, uint32_t w, uint32_t h, int refs, uint32_t period, int expect_ok)
{
    nvg_venc_config c = { codec, w, h, depth, 30, 1, rate, 0, rate ? 4000000 : 0, 0, period, refs, g_main };
    nvg_venc *e = NULL; char why[256];
    reset_double();
    int rc = nvg_venc_create(g_v, &c, &e, why, sizeof why);
    if (!expect_ok) { CHECK(rc != 0 && e == NULL); printf("  refused as expected (%s)\n", why); return; }
    if (rc) { printf("FAIL create: %d %s\n", rc, why); fails++; return; }
    const uint8_t *hd; size_t hn; CHECK(nvg_venc_headers(e, &hd, &hn) == 0 && hn > 4);
    size_t bps = depth == 8 ? 1 : 2;
    uint8_t *y = malloc((size_t)w * h * bps), *uv = malloc((size_t)w * h * bps / 2);
    int keys = 0, n = 24, forced = 12;
    uint32_t cw = (w + 15) / 16 * 16, ch = (h + 15) / 16 * 16;
    if (codec == NVG_VCODEC_AV1) { cw = (w + 7) / 8 * 8; ch = (h + 7) / 8 * 8; }
    cw = (cw + 15) / 16 * 16; ch = (ch + 15) / 16 * 16;       /* the double's granularity */
    size_t total = 0;
    for (int i = 0; i < n; i++) {
        for (size_t k = 0; k < (size_t)w * h * bps; k++) y[k] = (uint8_t)(k * 3 + i);
        for (size_t k = 0; k < (size_t)w * h * bps / 2; k++) uv[k] = (uint8_t)(k * 5 + i);
        const uint8_t *pl[2] = { y, uv }; size_t st[2] = { (size_t)w * bps, (size_t)w * bps };
        nvg_packet pk;
        int force = i == forced;
        uint32_t since = (uint32_t)i;      /* frames since the last key */
        (void)since;
        g_expect_refs = 0;
        /* what the GOP says: key at 0, every `period`, and when forced */
        static int last_key; if (i == 0) last_key = 0;
        int key = i == 0 || force || (uint32_t)(i - last_key) >= period;
        if (key) last_key = i;
        g_expect_refs = key ? 0 : 1;
        rc = nvg_venc_encode(e, pl, st, force, 1000 + (uint64_t)i, &pk, why, sizeof why);
        if (rc) { printf("FAIL encode %d: %d %s\n", i, rc, why); fails++; break; }
        CHECK(pk.user == 1000 + (uint64_t)i && pk.size > 100 && pk.key == key);
        keys += pk.key; total += pk.size;
        if (codec == NVG_VCODEC_AV1) { CHECK(pk.data[0] == 0x12 && pk.data[1] == 0x00); if (key) CHECK(pk.data[2] == 0x0a); }
        else if (key) CHECK(memcmp(pk.data, hd, hn) == 0);
        else CHECK(pk.data[0] == 0 && pk.data[3] == 1);
        check_input(&c, cw, ch, y, st[0], uv, st[1]);
    }
    int exp_keys = 1; { int lk = 0; for (int i = 1; i < n; i++) if (i == forced || (uint32_t)(i - lk) >= period) { exp_keys++; lk = i; } }
    CHECK(keys == exp_keys);
    printf("  %s %d-bit %ux%u rc=%d refs=%d period=%u: %d packets, %d key frames, %zu bytes\n", codec == NVG_VCODEC_H264 ? "H.264" : codec == NVG_VCODEC_H265 ? "HEVC" : "AV1", depth, w, h, rate, refs, period, n, keys, total);
    free(y); free(uv);
    nvg_venc_destroy(e);
}

int main(void)
{
    char why[256];
    CHECK(nvg_video_open(gipa, "test", &g_v, why, sizeof why) == 0);
    if (!g_v) { printf("open: %s\n", why); return 1; }
    const nvg_video_info *vi = nvg_video_get_info(g_v);
    CHECK(vi->encode_family == 2 && vi->decode_family == 1);
    for (int k = 0; k < 3; k++) {
        const nvg_video_enc_info *ei = &vi->enc[k];
        CHECK(ei->in_queue && ei->probed && ei->implemented && (ei->formats & 1));
        CHECK(ei->max_p_refs == 4 && ei->max_dpb_slots == 9 && ei->rate_control_modes == 7);
        CHECK(!(k == 0) == !!(ei->formats & 2));              /* H.264: 8-bit only */
    }
    printf("encode double: H.264\n");
    run_codec(NVG_VCODEC_H264, 8, 0, 100, 60, 1, 8, 1);
    run_codec(NVG_VCODEC_H264, 8, 0, 128, 64, 3, 8, 1);
    run_codec(NVG_VCODEC_H264, 8, 1, 130, 66, 4, 100, 1);
    run_codec(NVG_VCODEC_H264, 10, 0, 128, 64, 1, 8, 0);
    printf("encode double: H.264 Main (screen recording)\n");
    g_main = 1;
    run_codec(NVG_VCODEC_H264, 8, 0, 100, 60, 1, 8, 1);
    run_codec(NVG_VCODEC_H264, 8, 1, 128, 64, 3, 30, 1);
    g_main = 0;
    printf("encode double: HEVC\n");
    run_codec(NVG_VCODEC_H265, 8, 0, 100, 60, 1, 8, 1);
    run_codec(NVG_VCODEC_H265, 8, 0, 128, 64, 4, 8, 1);
    run_codec(NVG_VCODEC_H265, 10, 2, 126, 70, 2, 7, 1);
    printf("encode double: AV1\n");
    run_codec(NVG_VCODEC_AV1, 8, 0, 100, 60, 1, 8, 1);
    run_codec(NVG_VCODEC_AV1, 8, 0, 128, 64, 4, 8, 1);
    run_codec(NVG_VCODEC_AV1, 10, 1, 122, 66, 3, 5, 1);
    printf("refusals\n");
    run_codec(NVG_VCODEC_H264, 8, 0, 101, 60, 1, 8, 0);                 /* odd size */
    run_codec(NVG_VCODEC_H264, 8, 0, 100, 60, 5, 8, 0);                 /* more references than the hardware's 4 */
    run_codec(NVG_VCODEC_H265, 8, 0, 32, 32, 1, 8, 0);                  /* below the minimum coded size */
    g_modes = VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR;
    nvg_video_close(g_v); g_v = NULL;
    CHECK(nvg_video_open(gipa, "test", &g_v, why, sizeof why) == 0);
    run_codec(NVG_VCODEC_H264, 8, 1, 100, 60, 1, 8, 0);                 /* CBR not listed */
    run_codec(NVG_VCODEC_H264, 8, 0, 100, 60, 1, 8, 1);
    printf("device failure\n");
    {
        nvg_venc_config c = { NVG_VCODEC_H265, 100, 60, 8, 30, 1, 0, 0, 0, 0, 8, 1 }; nvg_venc *e; reset_double();
        CHECK(nvg_venc_create(g_v, &c, &e, why, sizeof why) == 0);
        uint8_t y[100 * 60], uv[100 * 30]; memset(y, 1, sizeof y); memset(uv, 2, sizeof uv);
        const uint8_t *pl[2] = { y, uv }; size_t st[2] = { 100, 100 }; nvg_packet pk;
        g_status = -1; g_expect_refs = 0;
        int rc = nvg_venc_encode(e, pl, st, 0, 1, &pk, why, sizeof why);
        CHECK(rc != 0 && strstr(why, "failed")); printf("  status -1 -> %d (%s)\n", rc, why);
        nvg_venc_destroy(e);
    }
    nvg_video_close(g_v);
    if (fails) { printf("test_venc FAIL (%d)\n", fails); return 1; }
    printf("test_venc PASS\n");
    return 0;
}
