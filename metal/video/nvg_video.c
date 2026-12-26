/* NVGVideo: the driver, its codec capabilities and the device. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

static VkVideoChromaSubsamplingFlagBitsKHR chroma_bits(int chroma)
{
    return chroma == 0 ? VK_VIDEO_CHROMA_SUBSAMPLING_MONOCHROME_BIT_KHR : chroma == 1 ? VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR
         : chroma == 2 ? VK_VIDEO_CHROMA_SUBSAMPLING_422_BIT_KHR : VK_VIDEO_CHROMA_SUBSAMPLING_444_BIT_KHR;
}
static VkVideoComponentBitDepthFlagBitsKHR depth_bits(int depth)
{
    return depth == 8 ? VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR : depth == 10 ? VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR : VK_VIDEO_COMPONENT_BIT_DEPTH_12_BIT_KHR;
}

/* codec-specific profile value: H.264 StdVideoH264ProfileIdc, HEVC StdVideoH265ProfileIdc (as Vulkan names them) */
/* variant: AV1 film grain, or H.264 interlaced (MBAFF/PAFF) coding */
int vdec_fill_profile(vprofile *vp, int codec, int std_profile, int depth, int chroma, int film_grain)
{
    memset(vp, 0, sizeof *vp);
    vp->p.sType = VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR;
    vp->p.chromaSubsampling = chroma_bits(chroma);
    vp->p.lumaBitDepth = depth_bits(depth); vp->p.chromaBitDepth = depth_bits(depth);
    vp->usage.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_USAGE_INFO_KHR;
    vp->usage.videoUsageHints = VK_VIDEO_DECODE_USAGE_DEFAULT_KHR;
    switch (codec) {
    case NVG_VCODEC_H264:
        vp->p.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR;
        vp->c.h264.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PROFILE_INFO_KHR;
        vp->c.h264.stdProfileIdc = (StdVideoH264ProfileIdc)std_profile;
        vp->c.h264.pictureLayout = film_grain ? VK_VIDEO_DECODE_H264_PICTURE_LAYOUT_INTERLACED_INTERLEAVED_LINES_BIT_KHR
                                              : VK_VIDEO_DECODE_H264_PICTURE_LAYOUT_PROGRESSIVE_KHR;
        vp->usage.pNext = &vp->c.h264;
        break;
    case NVG_VCODEC_H265:
        vp->p.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR;
        vp->c.h265.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_PROFILE_INFO_KHR;
        vp->c.h265.stdProfileIdc = (StdVideoH265ProfileIdc)std_profile;
        vp->usage.pNext = &vp->c.h265;
        break;
#ifdef NVG_HAVE_AV1_STD
    case NVG_VCODEC_AV1:
        vp->p.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR;
        vp->c.av1.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_PROFILE_INFO_KHR;
        vp->c.av1.stdProfile = (StdVideoAV1Profile)std_profile;
        vp->c.av1.filmGrainSupport = film_grain ? VK_TRUE : VK_FALSE;
        vp->usage.pNext = &vp->c.av1;
        break;
#endif
#ifdef NVG_HAVE_VP9_STD
    case NVG_VCODEC_VP9:
        vp->p.videoCodecOperation = VK_VIDEO_CODEC_OPERATION_DECODE_VP9_BIT_KHR;
        vp->c.vp9.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_PROFILE_INFO_KHR;
        vp->c.vp9.stdProfile = (StdVideoVP9Profile)std_profile;
        vp->usage.pNext = &vp->c.vp9;
        break;
#endif
    default: return -1;
    }
    vp->p.pNext = &vp->usage;
    vp->list.sType = VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR;
    vp->list.profileCount = 1; vp->list.pProfiles = &vp->p;
    return 0;
}

VkResult vdec_query_caps(nvg_video *v, int codec, vprofile *vp, vcaps *c)
{
    memset(c, 0, sizeof *c);
    c->c.sType = VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR;
    c->dc.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_CAPABILITIES_KHR;
    c->c.pNext = &c->dc;
    switch (codec) {
    case NVG_VCODEC_H264: c->x.h264.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_CAPABILITIES_KHR; c->dc.pNext = &c->x.h264; break;
    case NVG_VCODEC_H265: c->x.h265.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_CAPABILITIES_KHR; c->dc.pNext = &c->x.h265; break;
#ifdef NVG_HAVE_AV1_STD
    case NVG_VCODEC_AV1: c->x.av1.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_CAPABILITIES_KHR; c->dc.pNext = &c->x.av1; break;
#endif
#ifdef NVG_HAVE_VP9_STD
    case NVG_VCODEC_VP9: c->x.vp9.sType = VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_CAPABILITIES_KHR; c->dc.pNext = &c->x.vp9; break;
#endif
    default: return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    return v->vk.GetPhysicalDeviceVideoCapabilitiesKHR(v->phys, &vp->p, &c->c);
}

int vdec_codec_index(int codec) { return codec == NVG_VCODEC_H264 ? 0 : codec == NVG_VCODEC_H265 ? 1 : codec == NVG_VCODEC_AV1 ? 2 : 3; }

/* Vulkan names a profile by the Std profile enum; the stream's profile_idc maps onto it. */
int vdec_h264_std_profile(int profile_idc)
{
    switch (profile_idc) {
    case 66: return STD_VIDEO_H264_PROFILE_IDC_BASELINE;
    case 77: case 88: return STD_VIDEO_H264_PROFILE_IDC_MAIN;
    case 100: return STD_VIDEO_H264_PROFILE_IDC_HIGH;
    /* High 10: the Std enum has no name for it, and NVIDIA refuses these streams under the 4:4:4 profile; passed as
     * 110 it decoded 60 of 60 frames identical to FFmpeg (26-dic, reinicio35). */
    case 110: return 110;
    default: return STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE;   /* 4:2:2 (not tried), 4:4:4 and the intra profiles */
    }
}
int vdec_h265_std_profile(int profile_idc)
{
    switch (profile_idc) {
    case 1: return STD_VIDEO_H265_PROFILE_IDC_MAIN;
    case 2: return STD_VIDEO_H265_PROFILE_IDC_MAIN_10;
    case 3: return STD_VIDEO_H265_PROFILE_IDC_MAIN_STILL_PICTURE;
    default: return STD_VIDEO_H265_PROFILE_IDC_FORMAT_RANGE_EXTENSIONS;
    }
}

static void probe_codec(nvg_video *v, int codec)
{
    nvg_video_codec_info *ci = &v->info.dec[vdec_codec_index(codec)];
    ci->codec = codec;
    ci->in_queue = (v->info.decode_ops & (codec == NVG_VCODEC_H264 ? VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR :
                    codec == NVG_VCODEC_H265 ? VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR :
                    codec == NVG_VCODEC_AV1 ? 0x4u : 0x8u)) != 0;
    ci->implemented = 1;
    if (!ci->in_queue) return;
    struct { int std, depth, chroma; } combos[8];
    int n = 0;
    if (codec == NVG_VCODEC_H264) {
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH, 8, 1 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE, 10, 1 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE, 8, 2 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE, 10, 2 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE, 8, 3 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE, 10, 3 };
    } else if (codec == NVG_VCODEC_H265) {
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_MAIN, 8, 1 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_MAIN_10, 10, 1 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_FORMAT_RANGE_EXTENSIONS, 8, 2 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_FORMAT_RANGE_EXTENSIONS, 10, 2 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_FORMAT_RANGE_EXTENSIONS, 8, 3 };
        combos[n++] = (typeof(combos[0])){ STD_VIDEO_H265_PROFILE_IDC_FORMAT_RANGE_EXTENSIONS, 10, 3 };
    } else {
#ifdef NVG_HAVE_AV1_STD
        if (codec == NVG_VCODEC_AV1) { combos[n++] = (typeof(combos[0])){ STD_VIDEO_AV1_PROFILE_MAIN, 8, 1 }; combos[n++] = (typeof(combos[0])){ STD_VIDEO_AV1_PROFILE_MAIN, 10, 1 }; }
#endif
#ifdef NVG_HAVE_VP9_STD
        if (codec == NVG_VCODEC_VP9) { combos[n++] = (typeof(combos[0])){ STD_VIDEO_VP9_PROFILE_0, 8, 1 }; combos[n++] = (typeof(combos[0])){ STD_VIDEO_VP9_PROFILE_2, 10, 1 }; }
#endif
    }
    for (int i = 0; i < n; i++) {
        vprofile vp; vcaps c;
        if (vdec_fill_profile(&vp, codec, combos[i].std, combos[i].depth, combos[i].chroma, 0)) continue;
        if (vdec_query_caps(v, codec, &vp, &c) != VK_SUCCESS) continue;
        int bit = (combos[i].chroma - 1) * 2 + (combos[i].depth == 10 ? 1 : 0);
        ci->formats |= 1u << bit;
        if (!ci->probed) {
            ci->probed = 1;
            ci->max_width = c.c.maxCodedExtent.width; ci->max_height = c.c.maxCodedExtent.height;
            ci->max_dpb_slots = c.c.maxDpbSlots; ci->max_active_refs = c.c.maxActiveReferencePictures;
            ci->bitstream_offset_align = (uint32_t)c.c.minBitstreamBufferOffsetAlignment;
            ci->bitstream_size_align = (uint32_t)c.c.minBitstreamBufferSizeAlignment;
            ci->dpb_output_coincide = (c.dc.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_COINCIDE_BIT_KHR) != 0;
            ci->dpb_output_distinct = (c.dc.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_DISTINCT_BIT_KHR) != 0;
            ci->std_header_version = c.c.stdHeaderVersion.specVersion;
        }
    }
}

/* ------------------------------------------------------------------ device */

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return 1;
    return 0;
}

int nvg_video_open(PFN_vkGetInstanceProcAddr gipa, const char *app, nvg_video **out, char *why, size_t why_len)
{
    say(why, why_len, "ok");
    *out = NULL;
    if (!gipa) { say(why, why_len, "no vkGetInstanceProcAddr"); return NVG_VIDEO_E_DEVICE; }
    nvg_video *v = calloc(1, sizeof *v);
    if (!v) { say(why, why_len, "out of memory"); return NVG_VIDEO_E_NOMEM; }
    pthread_mutex_init(&v->qmu, NULL); pthread_mutex_init(&v->eqmu, NULL);
    v->gipa = gipa;
    v->info.decode_family = v->info.encode_family = UINT32_MAX;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!CreateInstance) { say(why, why_len, "the driver has no vkCreateInstance"); goto fail; }
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, app ? app : "nvgvideo", 1, "nvgvideo", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    VkResult r = CreateInstance(&ici, NULL, &v->instance);
    if (r) { say(why, why_len, "vkCreateInstance: %d", r); v->instance = VK_NULL_HANDLE; goto fail; }
    INSTANCE_FNS(IPA)
#define NEED(n) if (!v->vk.n) { say(why, why_len, "the driver lacks vk" #n); goto fail; }
    NEED(EnumeratePhysicalDevices) NEED(GetPhysicalDeviceQueueFamilyProperties2) NEED(GetPhysicalDeviceVideoCapabilitiesKHR) NEED(CreateDevice) NEED(GetDeviceProcAddr)
    uint32_t np = 0;
    v->vk.EnumeratePhysicalDevices(v->instance, &np, NULL);
    VkPhysicalDevice *pd = calloc(np ? np : 1, sizeof *pd);
    if (!pd) { say(why, why_len, "out of memory"); goto fail; }
    v->vk.EnumeratePhysicalDevices(v->instance, &np, pd);
    int found = 0;
    for (uint32_t i = 0; i < np && !found; i++) {
        uint32_t nq = 0;
        v->vk.GetPhysicalDeviceQueueFamilyProperties2(pd[i], &nq, NULL);
        VkQueueFamilyProperties2 *qf = calloc(nq ? nq : 1, sizeof *qf);
        VkQueueFamilyVideoPropertiesKHR *qv = calloc(nq ? nq : 1, sizeof *qv);
        if (!qf || !qv) { free(qf); free(qv); continue; }
        for (uint32_t k = 0; k < nq; k++) {
            qf[k].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2;
            qv[k].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR;
            qf[k].pNext = &qv[k];
        }
        v->vk.GetPhysicalDeviceQueueFamilyProperties2(pd[i], &nq, qf);
        uint32_t dfam = UINT32_MAX, efam = UINT32_MAX, dops = 0, eops = 0;
        for (uint32_t k = 0; k < nq; k++) {
            VkQueueFlags f = qf[k].queueFamilyProperties.queueFlags;
            if ((f & VK_QUEUE_VIDEO_DECODE_BIT_KHR) && qv[k].videoCodecOperations && dfam == UINT32_MAX) { dfam = k; dops = qv[k].videoCodecOperations; }
            if ((f & VK_QUEUE_VIDEO_ENCODE_BIT_KHR) && qv[k].videoCodecOperations && efam == UINT32_MAX) { efam = k; eops = qv[k].videoCodecOperations; }
        }
        free(qf); free(qv);
        if (dfam != UINT32_MAX) {
            v->phys = pd[i]; v->info.decode_family = dfam; v->info.decode_ops = dops; v->info.encode_family = efam; v->info.encode_ops = eops;
            found = 1;
        }
    }
    free(pd);
    if (!found) { say(why, why_len, "no device exposes a video decode queue family (VK_QUEUE_VIDEO_DECODE_BIT_KHR with codec operations)"); goto fail; }
    if (v->vk.GetPhysicalDeviceProperties) {
        VkPhysicalDeviceProperties pr; v->vk.GetPhysicalDeviceProperties(v->phys, &pr);
        snprintf(v->info.device_name, sizeof v->info.device_name, "%s", pr.deviceName); v->info.vendor_id = pr.vendorID;
    }
    uint32_t ne = 0;
    v->vk.EnumerateDeviceExtensionProperties(v->phys, NULL, &ne, NULL);
    VkExtensionProperties *ext = calloc(ne ? ne : 1, sizeof *ext);
    if (!ext) { say(why, why_len, "out of memory"); goto fail; }
    v->vk.EnumerateDeviceExtensionProperties(v->phys, NULL, &ne, ext);
    const char *names[25]; uint32_t nn = 0;
    const char *want[] = { "VK_KHR_video_queue", "VK_KHR_video_decode_queue", "VK_KHR_video_decode_h264", "VK_KHR_video_decode_h265",
                           "VK_KHR_video_decode_av1", "VK_KHR_video_decode_vp9" };
    for (size_t k = 0; k < sizeof want / sizeof *want; k++) {
        int must = k < 2;
        if (has_ext(ext, ne, want[k])) names[nn++] = want[k];
        else if (must) { say(why, why_len, "the driver does not offer %s", want[k]); free(ext); goto fail; }
    }
    if (v->info.encode_family != UINT32_MAX && has_ext(ext, ne, "VK_KHR_video_encode_queue")) {
        v->enc_ok = 1;
        names[nn++] = "VK_KHR_video_encode_queue";
        static const char *const eexts[] = { "VK_KHR_video_encode_h264", "VK_KHR_video_encode_h265", "VK_KHR_video_encode_av1" };
        for (size_t k = 0; k < 3; k++) if (has_ext(ext, ne, eexts[k])) names[nn++] = eexts[k];
    }
    /* PA7: frames written straight into the CVPixelBuffer's pages (nvg_vdec_read_host). On by default, with the pages'
     * import kept for the surface's next pictures and a canary that drops it if the surface's pages moved (that frame goes
     * by the CPU and "pages moved" is logged). NVGVIDEO_HOST=0 turns it off, =1 imports the pages for each frame (slower).
     * Checked by eye on Angry Birds' Apple Arcade video (21-dic): no flicker, the case that made it opt-in on 20-dic. */
    const char *hs = getenv("NVGVIDEO_HOST");
    const int want_host = !(hs && hs[0] == '0') && has_ext(ext, ne, "VK_EXT_external_memory_host") && v->vk.GetPhysicalDeviceProperties2;
    if (want_host) names[nn++] = "VK_EXT_external_memory_host";
    free(ext);
    VkPhysicalDeviceVulkan13Features f13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceHostQueryResetFeatures fq = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES };
    VkPhysicalDeviceFeatures2 pf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f13.pNext = &fq; pf.pNext = &f13;
    v->vk.GetPhysicalDeviceFeatures2(v->phys, &pf);
    if (!f13.synchronization2) { say(why, why_len, "the driver lacks synchronization2"); goto fail; }
    v->has_query_reset = fq.hostQueryReset != 0;
    VkPhysicalDeviceVulkan13Features e13 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceHostQueryResetFeatures eq = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES };
    e13.synchronization2 = VK_TRUE; e13.pNext = &eq; eq.hostQueryReset = fq.hostQueryReset;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci[2] = { { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, v->info.decode_family, 1, &prio },
                                       { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, v->info.encode_family, 1, &prio } };
    uint32_t nqci = v->enc_ok && v->info.encode_family != v->info.decode_family ? 2 : 1;
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &e13, 0, nqci, qci, 0, NULL, nn, names, NULL };
    if ((r = v->vk.CreateDevice(v->phys, &dci, NULL, &v->dev))) { say(why, why_len, "vkCreateDevice: %d", r); v->dev = VK_NULL_HANDLE; goto fail; }
#define DPA(name) (v->vk.name = (PFN_vk##name)v->vk.GetDeviceProcAddr(v->dev, "vk" #name));
    DEVICE_FNS(DPA)
#define NEEDD(n) if (!v->vk.n) { say(why, why_len, "the driver's device lacks vk" #n); goto fail; }
    NEEDD(GetDeviceQueue) NEEDD(CreateVideoSessionKHR) NEEDD(CmdDecodeVideoKHR) NEEDD(CmdPipelineBarrier2) NEEDD(QueueSubmit) NEEDD(CreateImage)
    v->vk.GetDeviceQueue(v->dev, v->info.decode_family, 0, &v->queue);
    if (v->enc_ok) v->vk.GetDeviceQueue(v->dev, v->info.encode_family, 0, &v->equeue);
    v->vk.GetPhysicalDeviceMemoryProperties(v->phys, &v->mem);
    if (want_host && v->vk.GetMemoryHostPointerPropertiesEXT) {
        VkPhysicalDeviceExternalMemoryHostPropertiesEXT hp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT };
        VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &hp };
        v->vk.GetPhysicalDeviceProperties2(v->phys, &p2);
        const uint64_t a = hp.minImportedHostPointerAlignment;
        if (a && !(a & (a - 1))) v->host_align = a;
    }
    for (int c = NVG_VCODEC_H264; c <= NVG_VCODEC_VP9; c <<= 1) probe_codec(v, c);
    if (v->enc_ok) nvg_venc_probe(v);
    *out = v;
    return NVG_VIDEO_OK;
fail:
    nvg_video_close(v);
    return NVG_VIDEO_E_DEVICE;
}

void nvg_video_close(nvg_video *v)
{
    if (!v) return;
    if (v->lost) return;                /* nothing is destroyed under a GPU that may still run (the process ends anyway) */
    if (v->dev && v->vk.DestroyDevice) v->vk.DestroyDevice(v->dev, NULL);
    if (v->instance && v->vk.DestroyInstance) v->vk.DestroyInstance(v->instance, NULL);
    pthread_mutex_destroy(&v->qmu); pthread_mutex_destroy(&v->eqmu);
    free(v);
}

const nvg_video_info *nvg_video_get_info(const nvg_video *v) { return &v->info; }

int nvg_find_mem(const nvg_video *v, uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    for (uint32_t i = 0; i < v->mem.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (v->mem.memoryTypes[i].propertyFlags & want) == want && !(v->mem.memoryTypes[i].propertyFlags & avoid)) return (int)i;
    return -1;
}
