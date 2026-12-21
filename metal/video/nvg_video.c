/* NVGVideo: Vulkan Video decode backend. See nvg_video.h. Apache-2.0. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_video.h"
#include "nvg_video_priv.h"
#include "nvg_dpb.h"
#include "nvg_nal.h"

#include "nvg_av1.h"
#include "nvg_vp9.h"
#include "nvg_fdpb.h"
#define NVG_HAVE_AV1_STD 1      /* the Vulkan headers must carry the AV1 and VP9 Std headers (1.4.317 or newer) */
#define NVG_HAVE_VP9_STD 1

#define MAXSLICES 1024
#define NSLOTS_MAX NVG_DPB_MAX_SLOTS

/* ------------------------------------------------------------------ profiles */

typedef struct vprofile {
    VkVideoProfileInfoKHR p;
    VkVideoDecodeUsageInfoKHR usage;
    union {
        VkVideoDecodeH264ProfileInfoKHR h264;
        VkVideoDecodeH265ProfileInfoKHR h265;
#ifdef NVG_HAVE_AV1_STD
        VkVideoDecodeAV1ProfileInfoKHR av1;
#endif
#ifdef NVG_HAVE_VP9_STD
        VkVideoDecodeVP9ProfileInfoKHR vp9;
#endif
    } c;
    VkVideoProfileListInfoKHR list;
} vprofile;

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
static int fill_profile(vprofile *vp, int codec, int std_profile, int depth, int chroma, int film_grain)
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

typedef struct vcaps {
    VkVideoCapabilitiesKHR c;
    VkVideoDecodeCapabilitiesKHR dc;
    union { VkVideoDecodeH264CapabilitiesKHR h264; VkVideoDecodeH265CapabilitiesKHR h265;
#ifdef NVG_HAVE_AV1_STD
            VkVideoDecodeAV1CapabilitiesKHR av1;
#endif
#ifdef NVG_HAVE_VP9_STD
            VkVideoDecodeVP9CapabilitiesKHR vp9;
#endif
    } x;
} vcaps;

static VkResult query_caps(nvg_video *v, int codec, vprofile *vp, vcaps *c)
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

static int codec_index(int codec) { return codec == NVG_VCODEC_H264 ? 0 : codec == NVG_VCODEC_H265 ? 1 : codec == NVG_VCODEC_AV1 ? 2 : 3; }

/* Vulkan names a profile by the Std profile enum; the stream's profile_idc maps onto it. */
static int h264_std_profile(int profile_idc)
{
    switch (profile_idc) {
    case 66: return STD_VIDEO_H264_PROFILE_IDC_BASELINE;
    case 77: case 88: return STD_VIDEO_H264_PROFILE_IDC_MAIN;
    case 100: return STD_VIDEO_H264_PROFILE_IDC_HIGH;
    default: return STD_VIDEO_H264_PROFILE_IDC_HIGH_444_PREDICTIVE;   /* High 10/4:2:2/4:4:4 and the intra profiles */
    }
}
static int h265_std_profile(int profile_idc)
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
    nvg_video_codec_info *ci = &v->info.dec[codec_index(codec)];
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
        if (fill_profile(&vp, codec, combos[i].std, combos[i].depth, combos[i].chroma, 0)) continue;
        if (query_caps(v, codec, &vp, &c) != VK_SUCCESS) continue;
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

#define IPA(name) (v->vk.name = (PFN_vk##name)v->gipa(v->instance, "vk" #name));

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
    /* PA7: frames written straight into the CVPixelBuffer's pages (nvg_vdec_read_host). Opt-in (NVGVIDEO_HOST=1): on by
     * default it brought back the flicker of Angry Birds' Apple Arcade video (reinicio14, 20-dic; gone with =0). The GPU's
     * write into the pages is not ordered with NVGA's page-off/page-on of the same surface, which the CPU route goes through
     * under the IOSurface lock. A kept import pins the physical pages it was made on; if the surface's pages are swapped
     * under the same address the frames go to the old ones, the way the reference re-imports when a surface's pages move.
     * So =1 imports the pages for each frame and lets them go after it (nvg_vt.c), =2 keeps them as 529d09c did. */
    const char *hs = getenv("NVGVIDEO_HOST");
    const int want_host = hs && (hs[0] == '1' || hs[0] == '2') && has_ext(ext, ne, "VK_EXT_external_memory_host") && v->vk.GetPhysicalDeviceProperties2;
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

/* ------------------------------------------------------------------ decoder session */

typedef struct buf { VkBuffer b; VkDeviceMemory m; void *p; size_t size; int coherent; } buf;

typedef struct rawps { uint8_t *d; size_t n; } rawps;

struct nvg_vdec {
    nvg_video *v;
    int codec;
    int nal_len_size;                    /* 0 = Annex B */
    /* parameter sets */
    nvg_h264_sps sps264[NVG_H264_MAX_SPS]; nvg_h264_pps pps264[NVG_H264_MAX_PPS];
    nvg_hevc_ps ps265;
    rawps raw_sps[NVG_H264_MAX_SPS > NVG_HEVC_MAX_SPS ? NVG_H264_MAX_SPS : NVG_HEVC_MAX_SPS];
    rawps raw_pps[NVG_H264_MAX_PPS];
    rawps raw_vps[NVG_HEVC_MAX_VPS];
    int params_dirty;
    /* active stream properties */
    int have_stream; uint32_t cw, ch, crop_x, crop_y, crop_w, crop_h; int depth, chroma, profile_std, profile_idc;
    int max_dpb_frames, num_reorder;
    int sps_gen;                         /* the SPS identity the session was built for */
    /* Vulkan objects */
    VkVideoSessionKHR session; VkDeviceMemory *sess_mem; uint32_t nsess_mem;
    VkVideoSessionParametersKHR params;
    VkImage dpb_img, out_img; VkDeviceMemory dpb_mem, out_mem; VkImageView dpb_view, out_view;
    VkFormat format; int distinct, coincide;   /* coincide: the DPB picture can be the output; both set: only pictures with film grain use out_img */
    uint8_t slot_out[NVG_FDPB_SLOTS];       /* the slot's output picture is in out_img */
    uint32_t nslots, img_w, img_h;
    VkCommandPool pool; VkCommandBuffer cmd; VkFence fence; VkQueryPool qp;
    buf bs, stage;
    uint32_t bs_off_align, bs_size_align;
    int need_reset;
    nvg_dpb dpb;
    vprofile prof;
    /* AV1 and VP9 (frame codecs): output is in decode order, references are eight names over a few DPB slots */
    int frame_codec, film_grain;
    int interlaced;                     /* H.264 with frame_mbs_only_flag 0: the interlaced profile */
    nvg_fdpb fdpb; nvg_av1_dec av1; nvg_vp9_state vp9; nvg_av1_tu *tu;
    int32_t out_count; uint32_t slot_w[NVG_FDPB_SLOTS], slot_h[NVG_FDPB_SLOTS];
    /* PA7: imports of the CVPixelBuffers' pages kept for the next frames (a pool cycles through a few buffers) */
    struct hostimp { uint64_t key, base, size, used; VkBuffer b; VkDeviceMemory m; nvg_host_keep keep; } host[8];
    uint64_t host_clock;
    struct hostimp host_tmp;             /* the import of a frame read without a key */
    uint64_t host_moved;                 /* PA7: kept imports found on pages the surface no longer uses */
};

static void buf_destroy(nvg_vdec *d, buf *b)
{
    nvg_video *v = d->v;
    if (b->p) v->vk.UnmapMemory(v->dev, b->m);
    if (b->b) v->vk.DestroyBuffer(v->dev, b->b, NULL);
    if (b->m) v->vk.FreeMemory(v->dev, b->m, NULL);
    memset(b, 0, sizeof *b);
}

static int buf_create(nvg_vdec *d, buf *b, size_t size, VkBufferUsageFlags usage, int video_src, int cached, char *why, size_t wl)
{
    nvg_video *v = d->v;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, video_src ? (const void *)&d->prof.list : NULL, 0, size, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = v->vk.CreateBuffer(v->dev, &bi, NULL, &b->b);
    if (r) { say(why, wl, "vkCreateBuffer: %d", r); b->b = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
    VkMemoryRequirements mr; v->vk.GetBufferMemoryRequirements(v->dev, b->b, &mr);
    int mt = cached ? find_mem(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0) : -1;
    b->coherent = 0;
    if (mt >= 0) b->coherent = (v->mem.memoryTypes[mt].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    if (mt < 0) { mt = find_mem(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0); b->coherent = 1; }
    if (mt < 0) { say(why, wl, "no host-visible memory type for a %zu byte buffer", size); buf_destroy(d, b); return NVG_VIDEO_E_DEVICE; }
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)mt };
    if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &b->m))) { say(why, wl, "vkAllocateMemory: %d", r); b->m = VK_NULL_HANDLE; buf_destroy(d, b); return NVG_VIDEO_E_NOMEM; }
    if ((r = v->vk.BindBufferMemory(v->dev, b->b, b->m, 0)) || (r = v->vk.MapMemory(v->dev, b->m, 0, VK_WHOLE_SIZE, 0, &b->p))) {
        say(why, wl, "bind/map buffer: %d", r); b->p = NULL; buf_destroy(d, b); return NVG_VIDEO_E_DEVICE;
    }
    b->size = size;
    return 0;
}

static void session_teardown(nvg_vdec *d)
{
    nvg_video *v = d->v;
    if (!v->dev || v->lost) return;     /* lost: leaked on purpose, the GPU may still use them */
    /* PA7: every submit of this decoder was waited on its own fence (submit_wait), so nothing of it is pending. A queue-wide
     * wait here also stalled every other session of the process (QuickTime runs several) at each resolution change. */
    if (d->params) v->vk.DestroyVideoSessionParametersKHR(v->dev, d->params, NULL);
    if (d->session) v->vk.DestroyVideoSessionKHR(v->dev, d->session, NULL);
    for (uint32_t i = 0; i < d->nsess_mem; i++) v->vk.FreeMemory(v->dev, d->sess_mem[i], NULL);
    free(d->sess_mem);
    if (d->dpb_view) v->vk.DestroyImageView(v->dev, d->dpb_view, NULL);
    if (d->out_view) v->vk.DestroyImageView(v->dev, d->out_view, NULL);
    if (d->dpb_img) v->vk.DestroyImage(v->dev, d->dpb_img, NULL);
    if (d->out_img) v->vk.DestroyImage(v->dev, d->out_img, NULL);
    if (d->dpb_mem) v->vk.FreeMemory(v->dev, d->dpb_mem, NULL);
    if (d->out_mem) v->vk.FreeMemory(v->dev, d->out_mem, NULL);
    if (d->qp) v->vk.DestroyQueryPool(v->dev, d->qp, NULL);
    if (d->fence) v->vk.DestroyFence(v->dev, d->fence, NULL);
    if (d->pool) v->vk.DestroyCommandPool(v->dev, d->pool, NULL);
    buf_destroy(d, &d->bs); buf_destroy(d, &d->stage);
    d->params = VK_NULL_HANDLE; d->session = VK_NULL_HANDLE; d->sess_mem = NULL; d->nsess_mem = 0;
    d->dpb_view = d->out_view = VK_NULL_HANDLE; d->dpb_img = d->out_img = VK_NULL_HANDLE; d->dpb_mem = d->out_mem = VK_NULL_HANDLE;
    d->qp = VK_NULL_HANDLE; d->fence = VK_NULL_HANDLE; d->pool = VK_NULL_HANDLE; d->cmd = VK_NULL_HANDLE;
    d->have_stream = 0;
}

int nvg_vdec_create(nvg_video *v, int codec, nvg_vdec **out, char *why, size_t wl)
{
    say(why, wl, "ok");
    *out = NULL;
    if (codec != NVG_VCODEC_H264 && codec != NVG_VCODEC_H265 && codec != NVG_VCODEC_AV1 && codec != NVG_VCODEC_VP9) { say(why, wl, "decoding codec %d is not implemented in this build", codec); return NVG_VIDEO_E_UNSUPPORTED; }
    const nvg_video_codec_info *ci = &v->info.dec[codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    nvg_vdec *d = calloc(1, sizeof *d);
    if (!d) { say(why, wl, "out of memory"); return NVG_VIDEO_E_NOMEM; }
    d->v = v; d->codec = codec;
    d->frame_codec = codec == NVG_VCODEC_AV1 || codec == NVG_VCODEC_VP9;
    nvg_av1_init(&d->av1); nvg_vp9_reset(&d->vp9);
    *out = d;
    return NVG_VIDEO_OK;
}

static void host_drop(nvg_vdec *d, struct hostimp *h);

void nvg_vdec_destroy(nvg_vdec *d)
{
    if (!d) return;
    session_teardown(d);
    for (size_t i = 0; i < sizeof d->host / sizeof *d->host; i++) if (d->host[i].b) host_drop(d, &d->host[i]);
    free(d->tu);
    for (size_t i = 0; i < sizeof d->raw_sps / sizeof *d->raw_sps; i++) free(d->raw_sps[i].d);
    for (size_t i = 0; i < sizeof d->raw_pps / sizeof *d->raw_pps; i++) free(d->raw_pps[i].d);
    for (size_t i = 0; i < sizeof d->raw_vps / sizeof *d->raw_vps; i++) free(d->raw_vps[i].d);
    free(d);
}

/* a parameter set arrived: remember its bytes, mark the parameters dirty only when they changed */
static int store_raw(rawps *r, const uint8_t *nal, size_t n)
{
    if (r->d && r->n == n && !memcmp(r->d, nal, n)) return 0;
    uint8_t *c = realloc(r->d, n);
    if (!c) return -1;
    memcpy(c, nal, n); r->d = c; r->n = n;
    return 1;
}

static int h264_param_nal(nvg_vdec *d, const uint8_t *nal, size_t n, char *why, size_t wl)
{
    int t = nal[0] & 31;
    if (t == 7) {
        nvg_h264_sps s;
        int rc = nvg_h264_parse_sps(nal, n, &s, NULL, NULL);
        if (rc) { say(why, wl, "malformed SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        int id = s.std.seq_parameter_set_id, ch = store_raw(&d->raw_sps[id], nal, n);
        if (ch < 0) return NVG_VIDEO_E_NOMEM;
        d->sps264[id] = s; nvg_h264_sps_fix(&d->sps264[id]);
        if (ch) d->params_dirty = 1;
    } else if (t == 8) {
        nvg_h264_pps p;
        int rc = nvg_h264_parse_pps(nal, n, d->sps264, &p, NULL, NULL);
        if (rc == -2) { say(why, wl, "PPS with slice groups (FMO/ASO) is not decoded by the hardware"); return NVG_VIDEO_E_UNSUPPORTED; }
        if (rc) { say(why, wl, "malformed PPS"); return NVG_VIDEO_E_BAD_STREAM; }
        int id = p.std.pic_parameter_set_id, ch = store_raw(&d->raw_pps[id], nal, n);
        if (ch < 0) return NVG_VIDEO_E_NOMEM;
        d->pps264[id] = p; nvg_h264_pps_fix(&d->pps264[id]);
        if (ch) d->params_dirty = 1;
    }
    return 0;
}

static int h265_param_nal(nvg_vdec *d, const uint8_t *nal, size_t n, char *why, size_t wl)
{
    int t = (nal[0] >> 1) & 63;
    if (t < 32 || t > 34) return 0;              /* hvcC arrays may also carry SEI (39, 40): nothing for the session (K1 13-dic: refused) */
    int rc = nvg_hevc_parse_param_nal(&d->ps265, nal, n, NULL, NULL);
    if (rc == -1) { say(why, wl, "malformed HEVC parameter set (type %d)", t); return NVG_VIDEO_E_BAD_STREAM; }
    if (rc == -2) say(why, wl, "HEVC multilayer, 3D or screen-content parameter set (type %d)", t);
    /* -2: stored with unsupported set; it errors when a picture needs it */
    rawps *r = t == 32 ? &d->raw_vps[d->ps265.last_id] : t == 33 ? &d->raw_sps[d->ps265.last_id] : &d->raw_pps[d->ps265.last_id];
    int ch = store_raw(r, nal, n);
    if (ch < 0) return NVG_VIDEO_E_NOMEM;
    if (ch) d->params_dirty = 1;
    return rc;
}

int nvg_vdec_set_extradata(nvg_vdec *d, const uint8_t *x, size_t n, char *why, size_t wl)
{
    nvg_ps_list pl;
    say(why, wl, "ok");
    if (d->codec == NVG_VCODEC_VP9) return 0;                    /* vpcC carries nothing the frame headers do not */
    if (d->codec == NVG_VCODEC_AV1) {                            /* av1C: marker/version, profile, flags, then configOBUs (the sequence header) */
        if (n < 4 || !(x[0] & 0x80)) { say(why, wl, "malformed av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        if (n > 4 && nvg_av1_parse_seq_obus(&d->av1, x + 4, n - 4, NULL, NULL)) { say(why, wl, "malformed sequence header in av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        d->params_dirty = 1;
        return 0;
    }
    int rc = d->codec == NVG_VCODEC_H264 ? nvg_avcc_parse(x, n, &pl) : nvg_hvcc_parse(x, n, &pl);
    if (rc) { say(why, wl, "malformed %s", d->codec == NVG_VCODEC_H264 ? "avcC" : "hvcC"); return NVG_VIDEO_E_BAD_STREAM; }
    d->nal_len_size = pl.nal_len_size;
    for (size_t i = 0; i < pl.count; i++) {
        rc = d->codec == NVG_VCODEC_H264 ? h264_param_nal(d, pl.nals[i].data, pl.nals[i].size, why, wl) : h265_param_nal(d, pl.nals[i].data, pl.nals[i].size, why, wl);
        if (rc) return rc;
    }
    return 0;
}

/* ------------------------------------------------------------------ session building */

static const char *codec_name(int c) { return c == NVG_VCODEC_H264 ? "H.264" : c == NVG_VCODEC_H265 ? "HEVC" : c == NVG_VCODEC_AV1 ? "AV1" : "VP9"; }

static int build_session(nvg_vdec *d, char *why, size_t wl)
{
    nvg_video *v = d->v;
    const nvg_video_codec_info *ci = &v->info.dec[codec_index(d->codec)];
    VkResult r;
    if (fill_profile(&d->prof, d->codec, d->profile_std, d->depth, d->chroma, d->codec == NVG_VCODEC_H264 ? d->interlaced : d->film_grain)) { say(why, wl, "bad profile"); return NVG_VIDEO_E_UNSUPPORTED; }
    vcaps c;
    r = query_caps(v, d->codec, &d->prof, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%s, %d-bit, %s): vkGetPhysicalDeviceVideoCapabilitiesKHR %d",
                 codec_name(d->codec), d->depth, d->chroma == 1 ? "4:2:0" : d->chroma == 2 ? "4:2:2" : "4:4:4", r);
             return NVG_VIDEO_E_UNSUPPORTED; }
    if (d->cw > c.c.maxCodedExtent.width || d->ch > c.c.maxCodedExtent.height || d->cw < c.c.minCodedExtent.width || d->ch < c.c.minCodedExtent.height) {
        say(why, wl, "coded size %ux%u outside the hardware's %ux%u..%ux%u", d->cw, d->ch, c.c.minCodedExtent.width, c.c.minCodedExtent.height,
            c.c.maxCodedExtent.width, c.c.maxCodedExtent.height);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    (void)ci;
    int coincide = (c.dc.flags & VK_VIDEO_DECODE_CAPABILITY_DPB_AND_OUTPUT_COINCIDE_BIT_KHR) != 0;
    d->coincide = coincide; d->distinct = !coincide || d->film_grain;     /* grain is applied on the way to a separate output picture, also where the two coincide */
    d->bs_off_align = (uint32_t)c.c.minBitstreamBufferOffsetAlignment ? (uint32_t)c.c.minBitstreamBufferOffsetAlignment : 1;
    d->bs_size_align = (uint32_t)c.c.minBitstreamBufferSizeAlignment ? (uint32_t)c.c.minBitstreamBufferSizeAlignment : 1;
    uint32_t gw = c.c.pictureAccessGranularity.width ? c.c.pictureAccessGranularity.width : 1, gh = c.c.pictureAccessGranularity.height ? c.c.pictureAccessGranularity.height : 1;
    d->img_w = (d->cw + gw - 1) / gw * gw; d->img_h = (d->ch + gh - 1) / gh * gh;
    d->img_w = (d->img_w + 1) & ~1u; d->img_h = (d->img_h + 1) & ~1u;     /* whole chroma samples for odd coded sizes */
    uint32_t maxdpb = c.c.maxDpbSlots;
    if (d->frame_codec) {
        if (maxdpb < 9) { say(why, wl, "the hardware offers %u DPB slots, %s needs 9 (eight reference names and the current picture)", maxdpb, codec_name(d->codec)); return NVG_VIDEO_E_UNSUPPORTED; }
        d->nslots = maxdpb < NVG_FDPB_SLOTS ? maxdpb : NVG_FDPB_SLOTS;
        nvg_fdpb_init(&d->fdpb, (int)d->nslots);
    } else {
    d->max_dpb_frames = d->max_dpb_frames < 1 ? 1 : d->max_dpb_frames;
    nvg_dpb_init(&d->dpb, d->max_dpb_frames, d->num_reorder, 0);
    d->nslots = (uint32_t)d->dpb.nslots;
    if (d->nslots > maxdpb) {
        if ((uint32_t)d->max_dpb_frames + 1 > maxdpb) { say(why, wl, "the stream needs %d DPB slots, the hardware offers %u", d->max_dpb_frames + 1, maxdpb); return NVG_VIDEO_E_UNSUPPORTED; }
        d->dpb.nslots = (int)maxdpb; d->nslots = maxdpb;
    }
    }
    /* picture format from what the driver lists for the usages we need */
    VkImageUsageFlags dpb_usage = VK_IMAGE_USAGE_VIDEO_DECODE_DPB_BIT_KHR | (coincide ? (VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) : 0);
    VkPhysicalDeviceVideoFormatInfoKHR fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR, &d->prof.list, dpb_usage };
    uint32_t nf = 0;
    if ((r = v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fi, &nf, NULL)) || nf == 0) { say(why, wl, "no video format for the decode DPB (%d, %u)", r, nf); return NVG_VIDEO_E_UNSUPPORTED; }
    VkVideoFormatPropertiesKHR *fp = calloc(nf, sizeof *fp);
    if (!fp) return NVG_VIDEO_E_NOMEM;
    for (uint32_t i = 0; i < nf; i++) fp[i].sType = VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR;
    v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fi, &nf, fp);
    VkVideoFormatPropertiesKHR dpbf = fp[0];
    VkVideoFormatPropertiesKHR outf = fp[0];
    free(fp);
    d->format = dpbf.format;
    if (d->distinct) {
        VkPhysicalDeviceVideoFormatInfoKHR fo = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR, &d->prof.list, VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
        nf = 0;
        if ((r = v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fo, &nf, NULL)) || nf == 0) { say(why, wl, "no video format for the decode output (%d, %u)", r, nf); return NVG_VIDEO_E_UNSUPPORTED; }
        fp = calloc(nf, sizeof *fp); if (!fp) return NVG_VIDEO_E_NOMEM;
        for (uint32_t i = 0; i < nf; i++) fp[i].sType = VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR;
        v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fo, &nf, fp);
        outf = fp[0]; free(fp);
    }
    /* session */
    VkExtensionProperties hv = c.c.stdHeaderVersion;
    VkVideoSessionCreateInfoKHR sci = { VK_STRUCTURE_TYPE_VIDEO_SESSION_CREATE_INFO_KHR, NULL, v->info.decode_family, 0, &d->prof.p, d->format,
        { d->cw, d->ch }, d->format, d->nslots, c.c.maxActiveReferencePictures < 16 ? c.c.maxActiveReferencePictures : 16, &hv };
    if (d->frame_codec) { uint32_t want = d->codec == NVG_VCODEC_AV1 ? 7 : 3; sci.maxActiveReferencePictures = c.c.maxActiveReferencePictures < want ? c.c.maxActiveReferencePictures : want; }
    if (sci.maxActiveReferencePictures > d->nslots - 1) sci.maxActiveReferencePictures = d->nslots - 1;   /* the current picture is never its own reference */
    if (sci.maxActiveReferencePictures < 1) sci.maxActiveReferencePictures = 1;
    if ((r = v->vk.CreateVideoSessionKHR(v->dev, &sci, NULL, &d->session))) { say(why, wl, "vkCreateVideoSessionKHR: %d", r); d->session = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
    uint32_t nm = 0;
    v->vk.GetVideoSessionMemoryRequirementsKHR(v->dev, d->session, &nm, NULL);
    VkVideoSessionMemoryRequirementsKHR *mr = calloc(nm ? nm : 1, sizeof *mr);
    VkBindVideoSessionMemoryInfoKHR *bi = calloc(nm ? nm : 1, sizeof *bi);
    d->sess_mem = calloc(nm ? nm : 1, sizeof *d->sess_mem);
    if (!mr || !bi || !d->sess_mem) { free(mr); free(bi); return NVG_VIDEO_E_NOMEM; }
    for (uint32_t i = 0; i < nm; i++) mr[i].sType = VK_STRUCTURE_TYPE_VIDEO_SESSION_MEMORY_REQUIREMENTS_KHR;
    v->vk.GetVideoSessionMemoryRequirementsKHR(v->dev, d->session, &nm, mr);
    for (uint32_t i = 0; i < nm; i++) {
        int mt = find_mem(v, mr[i].memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        if (mt < 0) mt = find_mem(v, mr[i].memoryRequirements.memoryTypeBits, 0, 0);
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr[i].memoryRequirements.size, (uint32_t)(mt < 0 ? 0 : mt) };
        if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &d->sess_mem[i]))) { say(why, wl, "session memory %u: %d", i, r); d->sess_mem[i] = VK_NULL_HANDLE; free(mr); free(bi); return NVG_VIDEO_E_NOMEM; }
        d->nsess_mem = i + 1;
        bi[i] = (VkBindVideoSessionMemoryInfoKHR){ VK_STRUCTURE_TYPE_BIND_VIDEO_SESSION_MEMORY_INFO_KHR, NULL, mr[i].memoryBindIndex, d->sess_mem[i], 0, mr[i].memoryRequirements.size };
    }
    r = v->vk.BindVideoSessionMemoryKHR(v->dev, d->session, nm, bi);
    free(mr); free(bi);
    if (r) { say(why, wl, "vkBindVideoSessionMemoryKHR: %d", r); return NVG_VIDEO_E_DEVICE; }
    /* images */
    for (int k = 0; k < (d->distinct ? 2 : 1); k++) {
        const VkVideoFormatPropertiesKHR *f = k ? &outf : &dpbf;
        VkImageUsageFlags usage = k ? (VK_IMAGE_USAGE_VIDEO_DECODE_DST_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_SRC_BIT) : dpb_usage;
        VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &d->prof.list, f->imageCreateFlags, VK_IMAGE_TYPE_2D, f->format,
            { d->img_w, d->img_h, 1 }, 1, d->nslots, VK_SAMPLE_COUNT_1_BIT, f->imageTiling, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
        VkImage *img = k ? &d->out_img : &d->dpb_img;
        VkDeviceMemory *mem = k ? &d->out_mem : &d->dpb_mem;
        VkImageView *view = k ? &d->out_view : &d->dpb_view;
        if ((r = v->vk.CreateImage(v->dev, &ii, NULL, img))) { say(why, wl, "vkCreateImage: %d", r); *img = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
        VkMemoryRequirements imr; v->vk.GetImageMemoryRequirements(v->dev, *img, &imr);
        int mt = find_mem(v, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, imr.size, (uint32_t)(mt < 0 ? 0 : mt) };
        if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, mem))) { say(why, wl, "image memory: %d", r); *mem = VK_NULL_HANDLE; return NVG_VIDEO_E_NOMEM; }
        if ((r = v->vk.BindImageMemory(v->dev, *img, *mem, 0))) { say(why, wl, "vkBindImageMemory: %d", r); return NVG_VIDEO_E_DEVICE; }
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, *img, VK_IMAGE_VIEW_TYPE_2D_ARRAY, f->format, f->componentMapping,
            { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, d->nslots } };
        if ((r = v->vk.CreateImageView(v->dev, &vi, NULL, view))) { say(why, wl, "vkCreateImageView: %d", r); *view = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
    }
    /* commands, fence, status query */
    VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, v->info.decode_family };
    if ((r = v->vk.CreateCommandPool(v->dev, &pi, NULL, &d->pool))) { say(why, wl, "vkCreateCommandPool: %d", r); d->pool = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, d->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    if ((r = v->vk.AllocateCommandBuffers(v->dev, &cai, &d->cmd))) { say(why, wl, "vkAllocateCommandBuffers: %d", r); return NVG_VIDEO_E_DEVICE; }
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    if ((r = v->vk.CreateFence(v->dev, &fci, NULL, &d->fence))) { say(why, wl, "vkCreateFence: %d", r); d->fence = VK_NULL_HANDLE; return NVG_VIDEO_E_DEVICE; }
    if (v->has_query_reset) {
        VkQueryPoolCreateInfo qi = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, &d->prof.p, 0, VK_QUERY_TYPE_RESULT_STATUS_ONLY_KHR, 1, 0 };
        if (v->vk.CreateQueryPool(v->dev, &qi, NULL, &d->qp)) d->qp = VK_NULL_HANDLE;
    }
    d->need_reset = 1;
    d->have_stream = 1;
    return 0;
}

/* ------------------------------------------------------------------ parameters object */

static int rebuild_params(nvg_vdec *d, char *why, size_t wl)
{
    nvg_video *v = d->v;
    VkVideoSessionParametersKHR np = VK_NULL_HANDLE; VkResult r;
    if (d->codec == NVG_VCODEC_VP9) { d->params_dirty = 0; return 0; }          /* VP9 has no session parameters object */
    if (d->codec == NVG_VCODEC_AV1) {
        nvg_av1_seq_fix(&d->av1.seq);
        VkVideoDecodeAV1SessionParametersCreateInfoKHR ci = { VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, &d->av1.seq.std };
        VkVideoSessionParametersCreateInfoKHR pc = { VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, &ci, 0, VK_NULL_HANDLE, d->session };
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &np);
    } else if (d->codec == NVG_VCODEC_H264) {
        StdVideoH264SequenceParameterSet sps[NVG_H264_MAX_SPS]; StdVideoH264PictureParameterSet *pps = malloc(NVG_H264_MAX_PPS * sizeof *pps);
        if (!pps) return NVG_VIDEO_E_NOMEM;
        uint32_t ns = 0, npp = 0;
        for (int i = 0; i < NVG_H264_MAX_SPS; i++) if (d->sps264[i].valid) sps[ns++] = d->sps264[i].std;
        for (int i = 0; i < NVG_H264_MAX_PPS; i++) if (d->pps264[i].valid && d->pps264[i].num_slice_groups_minus1 == 0) pps[npp++] = d->pps264[i].std;
        /* diagnostic (K1 14-dic, a 4K stream that says level 4.1): NVGVIDEO_H264_LEVEL=max hands the driver level 6.2 instead of
         * the stream's, a number hands it that StdVideoH264LevelIdc */
        const char *lv = getenv("NVGVIDEO_H264_LEVEL");
        if (lv && lv[0]) for (uint32_t i = 0; i < ns; i++) sps[i].level_idc = !strcmp(lv, "max") ? STD_VIDEO_H264_LEVEL_IDC_6_2 : (StdVideoH264LevelIdc)atoi(lv);
        VkVideoDecodeH264SessionParametersAddInfoKHR add = { VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, ns, sps, npp, pps };
        VkVideoDecodeH264SessionParametersCreateInfoKHR ci = { VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, ns ? ns : 1, npp ? npp : 1, &add };
        VkVideoSessionParametersCreateInfoKHR pc = { VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, &ci, 0, VK_NULL_HANDLE, d->session };
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &np);
        free(pps);
    } else {
        StdVideoH265VideoParameterSet vps[NVG_HEVC_MAX_VPS]; StdVideoH265SequenceParameterSet sps[NVG_HEVC_MAX_SPS]; StdVideoH265PictureParameterSet *pps = malloc(NVG_HEVC_MAX_PPS * sizeof *pps);
        if (!pps) return NVG_VIDEO_E_NOMEM;
        uint32_t nv = 0, ns = 0, npp = 0;
        for (int i = 0; i < NVG_HEVC_MAX_VPS; i++) if (d->ps265.vps[i].valid) vps[nv++] = d->ps265.vps[i].std;
        for (int i = 0; i < NVG_HEVC_MAX_SPS; i++) if (d->ps265.sps[i].valid && !d->ps265.sps[i].unsupported) sps[ns++] = d->ps265.sps[i].std;
        for (int i = 0; i < NVG_HEVC_MAX_PPS; i++) if (d->ps265.pps[i].valid && !d->ps265.pps[i].unsupported) pps[npp++] = d->ps265.pps[i].std;
        VkVideoDecodeH265SessionParametersAddInfoKHR add = { VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, nv, vps, ns, sps, npp, pps };
        VkVideoDecodeH265SessionParametersCreateInfoKHR ci = { VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, nv ? nv : 1, ns ? ns : 1, npp ? npp : 1, &add };
        VkVideoSessionParametersCreateInfoKHR pc = { VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, &ci, 0, VK_NULL_HANDLE, d->session };
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &np);
        free(pps);
    }
    if (r) { say(why, wl, "vkCreateVideoSessionParametersKHR: %d", r); return NVG_VIDEO_E_DEVICE; }
    /* PA7: the old parameters are only in this decoder's command buffers, all waited already (submit_wait): no queue-wide wait */
    if (d->params && !v->lost) v->vk.DestroyVideoSessionParametersKHR(v->dev, d->params, NULL);
    d->params = np; d->params_dirty = 0;
    return 0;
}

/* ------------------------------------------------------------------ one picture */

typedef struct pic_in {
    const uint8_t *nal[MAXSLICES]; size_t size[MAXSLICES]; int n;
    uint64_t user;
    int intra;                          /* every slice I/SI */
} pic_in;

static void img_barrier(const nvg_vdec *d, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, uint32_t layer, uint32_t nlayers,
                        VkPipelineStageFlags2 s0, VkAccessFlags2 a0, VkPipelineStageFlags2 s1, VkAccessFlags2 a1)
{
    VkImageMemoryBarrier2 b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, s0, a0, s1, a1, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img,
        { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, nlayers } };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 0, NULL, 0, NULL, 1, &b };
    d->v->vk.CmdPipelineBarrier2(cb, &di);
}

static int submit_wait(nvg_vdec *d, VkCommandBuffer cb, char *why, size_t wl)
{
    nvg_video *v = d->v;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cb, 0, NULL };
    pthread_mutex_lock(&v->qmu);
    if (v->lost) { pthread_mutex_unlock(&v->qmu); say(why, wl, "the device is lost (an earlier decode never finished)"); return NVG_VIDEO_E_DEVICE; }
    VkResult r = v->vk.QueueSubmit(v->queue, 1, &si, d->fence);
    pthread_mutex_unlock(&v->qmu);
    if (r) { say(why, wl, "vkQueueSubmit: %d", r); return NVG_VIDEO_E_DEVICE; }
    r = v->vk.WaitForFences(v->dev, 1, &d->fence, VK_TRUE, 5ull * 1000000000ull);
    if (r) {        /* still pending (or lost): the fence and everything the GPU may touch stay as they are */
        v->lost = 1;
        say(why, wl, "the decode did not finish in 5 s (%d): device lost or hung", r); return NVG_VIDEO_E_DEVICE;
    }
    v->vk.ResetFences(v->dev, 1, &d->fence);
    return 0;
}

static int ensure_bitstream(nvg_vdec *d, size_t need, char *why, size_t wl)
{
    if (d->bs.size >= need) return 0;
    size_t sz = need * 2 < (1u << 20) ? (1u << 20) : need * 2;
    sz = (sz + d->bs_size_align - 1) / d->bs_size_align * d->bs_size_align;
    buf_destroy(d, &d->bs);
    return buf_create(d, &d->bs, sz, VK_BUFFER_USAGE_VIDEO_DECODE_SRC_BIT_KHR, 1, 0, why, wl);
}

/* records, submits and waits for one decode: the begin scope with the reference slots (and the setup slot as -1), the first-use layout transitions, the status query */
static int submit_decode(nvg_vdec *d, const VkVideoDecodeInfoKHR *di, const VkVideoReferenceSlotInfoKHR *begin_slot, uint32_t nbegin, char *why, size_t wl)
{
    nvg_video *v = d->v;
    VkCommandBuffer cb = d->cmd;
    d->v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    v->vk.BeginCommandBuffer(cb, &cbi);
    if (d->need_reset) {
        img_barrier(d, cb, d->dpb_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR, 0, d->nslots, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
        if (d->distinct)
            img_barrier(d, cb, d->out_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR, 0, d->nslots, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
    }
    VkVideoBeginCodingInfoKHR bci = { VK_STRUCTURE_TYPE_VIDEO_BEGIN_CODING_INFO_KHR, NULL, 0, d->session, d->params, nbegin, begin_slot };
    v->vk.CmdBeginVideoCodingKHR(cb, &bci);
    if (d->need_reset) {
        VkVideoCodingControlInfoKHR ctl = { VK_STRUCTURE_TYPE_VIDEO_CODING_CONTROL_INFO_KHR, NULL, VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR };
        v->vk.CmdControlVideoCodingKHR(cb, &ctl);
    }
    int use_q = d->qp != VK_NULL_HANDLE;
    if (use_q) { v->vk.ResetQueryPool(v->dev, d->qp, 0, 1); v->vk.CmdBeginQuery(cb, d->qp, 0, 0); }
    v->vk.CmdDecodeVideoKHR(cb, di);
    if (use_q) v->vk.CmdEndQuery(cb, d->qp, 0);
    VkVideoEndCodingInfoKHR eci = { VK_STRUCTURE_TYPE_VIDEO_END_CODING_INFO_KHR };
    v->vk.CmdEndVideoCodingKHR(cb, &eci);
    v->vk.EndCommandBuffer(cb);
    int rc = submit_wait(d, cb, why, wl);
    if (rc) return rc;
    d->need_reset = 0;
    if (use_q) {
        uint32_t qr[2] = { 0, 0 };
        VkResult r = v->vk.GetQueryPoolResults(v->dev, d->qp, 0, 1, sizeof qr, qr, sizeof qr, VK_QUERY_RESULT_WITH_STATUS_BIT_KHR | VK_QUERY_RESULT_WAIT_BIT);
        int32_t st = (int32_t)(qr[1] ? qr[1] : qr[0]);
        if (r == VK_SUCCESS && st < 0) { say(why, wl, "the hardware reported a decode error (status %d)", st); return NVG_VIDEO_E_BAD_STREAM; }
    }
    return 0;
}

static int decode_picture(nvg_vdec *d, const pic_in *pi, const nvg_cur *cur, const nvg_h264_slice *s264, const nvg_hevc_slice *s265, char *why, size_t wl)
{
    nvg_video *v = d->v;
    /* bitstream: each slice behind a 3-byte start code, offsets point at the start codes */
    size_t total = 0;
    for (int i = 0; i < pi->n; i++) total += 3 + pi->size[i];
    size_t range = (total + d->bs_size_align - 1) / d->bs_size_align * d->bs_size_align;
    int rc = ensure_bitstream(d, range, why, wl);
    if (rc) return rc;
    uint32_t *offs = malloc((size_t)pi->n * sizeof *offs);
    if (!offs) return NVG_VIDEO_E_NOMEM;
    uint8_t *p = d->bs.p; size_t o = 0;
    for (int i = 0; i < pi->n; i++) { offs[i] = (uint32_t)o; p[o++] = 0; p[o++] = 0; p[o++] = 1; memcpy(p + o, pi->nal[i], pi->size[i]); o += pi->size[i]; }
    memset(p + o, 0, range - o);
    if (!d->bs.coherent) { VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, d->bs.m, 0, VK_WHOLE_SIZE }; v->vk.FlushMappedMemoryRanges(v->dev, 1, &mr); }

    VkVideoPictureResourceInfoKHR dst_res = { VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, { d->cw, d->ch }, (uint32_t)cur->slot,
                                              d->distinct ? d->out_view : d->dpb_view };
    VkVideoPictureResourceInfoKHR ref_res[NVG_DPB_MAX_REFS + 1];
    VkVideoReferenceSlotInfoKHR ref_slot[NVG_DPB_MAX_REFS + 1], begin_slot[NVG_DPB_MAX_REFS + 1], setup_slot;
    VkVideoDecodeH264DpbSlotInfoKHR h264_dpb[NVG_DPB_MAX_REFS + 1], h264_setup;
    VkVideoDecodeH265DpbSlotInfoKHR h265_dpb[NVG_DPB_MAX_REFS + 1], h265_setup;
    StdVideoDecodeH264ReferenceInfo h264_ri[NVG_DPB_MAX_REFS + 1], h264_si;
    StdVideoDecodeH265ReferenceInfo h265_ri[NVG_DPB_MAX_REFS + 1], h265_si;
    memset(&h264_si, 0, sizeof h264_si); memset(&h265_si, 0, sizeof h265_si);
    int nref = cur->nrefs;
    for (int i = 0; i < nref; i++) {
        const nvg_ref *rf = &cur->refs[i];
        ref_res[i] = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, { d->cw, d->ch }, (uint32_t)rf->slot, d->dpb_view };
        void *pn = NULL;
        if (d->codec == NVG_VCODEC_H264) {
            memset(&h264_ri[i], 0, sizeof h264_ri[i]);
            /* top/bottom_field_flag stay 0: that is a frame reference, both set are two field references */
            h264_ri[i].flags.used_for_long_term_reference = rf->long_term; h264_ri[i].flags.is_non_existing = rf->non_existing;
            h264_ri[i].FrameNum = (uint16_t)(rf->long_term ? (uint32_t)rf->lt_idx : rf->frame_num);
            h264_ri[i].PicOrderCnt[0] = rf->poc[0]; h264_ri[i].PicOrderCnt[1] = rf->poc[1];
            h264_dpb[i] = (VkVideoDecodeH264DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_DPB_SLOT_INFO_KHR, NULL, &h264_ri[i] };
            pn = &h264_dpb[i];
        } else {
            memset(&h265_ri[i], 0, sizeof h265_ri[i]);
            h265_ri[i].flags.used_for_long_term_reference = rf->long_term;
            h265_ri[i].PicOrderCntVal = rf->poc[0];
            h265_dpb[i] = (VkVideoDecodeH265DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_DPB_SLOT_INFO_KHR, NULL, &h265_ri[i] };
            pn = &h265_dpb[i];
        }
        ref_slot[i] = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, pn, rf->slot, &ref_res[i] };
        begin_slot[i] = ref_slot[i];
    }
    /* the picture being reconstructed: bound with slot index -1 in the begin, set up with its slot in the decode */
    VkVideoPictureResourceInfoKHR setup_res = { VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, { d->cw, d->ch }, (uint32_t)cur->slot, d->dpb_view };
    void *spn = NULL;
    if (d->codec == NVG_VCODEC_H264) {
        h264_si.FrameNum = (uint16_t)(s264->long_term_reference && s264->idr ? 0 : cur->frame_num);
        h264_si.flags.used_for_long_term_reference = s264->idr && s264->long_term_reference;
        h264_si.PicOrderCnt[0] = cur->poc[0]; h264_si.PicOrderCnt[1] = cur->poc[1];
        h264_setup = (VkVideoDecodeH264DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_DPB_SLOT_INFO_KHR, NULL, &h264_si };
        spn = &h264_setup;
    } else {
        h265_si.PicOrderCntVal = cur->poc[0];
        h265_setup = (VkVideoDecodeH265DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_DPB_SLOT_INFO_KHR, NULL, &h265_si };
        spn = &h265_setup;
    }
    setup_slot = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, spn, cur->slot, &setup_res };
    begin_slot[nref] = setup_slot; begin_slot[nref].slotIndex = -1;

    /* codec picture info */
    StdVideoDecodeH264PictureInfo h264_pi; VkVideoDecodeH264PictureInfoKHR h264_vi;
    StdVideoDecodeH265PictureInfo h265_pi; VkVideoDecodeH265PictureInfoKHR h265_vi;
    const void *codec_pn;
    if (d->codec == NVG_VCODEC_H264) {
        const nvg_h264_pps *pp = &d->pps264[s264->pps_id];
        memset(&h264_pi, 0, sizeof h264_pi);
        h264_pi.flags.is_intra = pi->intra; h264_pi.flags.IdrPicFlag = s264->idr; h264_pi.flags.is_reference = s264->nal_ref_idc != 0;
        h264_pi.seq_parameter_set_id = pp->std.seq_parameter_set_id; h264_pi.pic_parameter_set_id = pp->std.pic_parameter_set_id;
        h264_pi.frame_num = (uint16_t)s264->frame_num; h264_pi.idr_pic_id = (uint16_t)s264->idr_pic_id;
        h264_pi.PicOrderCnt[0] = cur->poc[0]; h264_pi.PicOrderCnt[1] = cur->poc[1];
        h264_vi = (VkVideoDecodeH264PictureInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H264_PICTURE_INFO_KHR, NULL, &h264_pi, (uint32_t)pi->n, offs };
        codec_pn = &h264_vi;
    } else {
        const nvg_hevc_pps *pp = &d->ps265.pps[s265->pps_id];
        const nvg_hevc_sps *sp = &d->ps265.sps[pp->std.pps_seq_parameter_set_id];
        memset(&h265_pi, 0, sizeof h265_pi);
        h265_pi.flags.IrapPicFlag = s265->irap; h265_pi.flags.IdrPicFlag = s265->idr; h265_pi.flags.IsReference = 1;
        h265_pi.flags.short_term_ref_pic_set_sps_flag = s265->short_term_ref_pic_set_sps_flag;
        h265_pi.sps_video_parameter_set_id = sp->std.sps_video_parameter_set_id; h265_pi.pps_seq_parameter_set_id = pp->std.pps_seq_parameter_set_id;
        h265_pi.pps_pic_parameter_set_id = pp->std.pps_pic_parameter_set_id;
        h265_pi.NumDeltaPocsOfRefRpsIdx = (uint8_t)s265->num_delta_pocs_of_ref_rps_idx;
        h265_pi.PicOrderCntVal = cur->poc[0]; h265_pi.NumBitsForSTRefPicSetInSlice = (uint16_t)s265->rps_bits;
        memcpy(h265_pi.RefPicSetStCurrBefore, cur->st_before, 8); memcpy(h265_pi.RefPicSetStCurrAfter, cur->st_after, 8); memcpy(h265_pi.RefPicSetLtCurr, cur->lt_curr, 8);
        h265_vi = (VkVideoDecodeH265PictureInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_H265_PICTURE_INFO_KHR, NULL, &h265_pi, (uint32_t)pi->n, offs };
        codec_pn = &h265_vi;
    }
    VkVideoDecodeInfoKHR di = { VK_STRUCTURE_TYPE_VIDEO_DECODE_INFO_KHR, codec_pn, 0, d->bs.b, 0, range, dst_res, &setup_slot, (uint32_t)nref, ref_slot };

    rc = submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
    free(offs);
    return rc;
}

/* ------------------------------------------------------------------ stream driver */

static int vk_depth_of(int bit_depth_minus8) { return bit_depth_minus8 == 0 ? 8 : bit_depth_minus8 == 2 ? 10 : 12; }

/* (re)builds the Vulkan session when the stream's shape changed */
static int ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int max_dpb, int reorder, char *why, size_t wl)
{
    if (d->have_stream && d->cw == cw && d->ch == ch && d->depth == depth && d->chroma == chroma && d->profile_std == std_profile && d->max_dpb_frames == max_dpb) {
        d->num_reorder = reorder;
        return 0;
    }
    if (d->have_stream) {
        for (uint32_t i = 0; i < d->nslots; i++)
            if (d->dpb.pic[i].in_use) { say(why, wl, "the stream's format changed: flush and drain every frame first"); return NVG_VIDEO_E_RECONFIG; }
        session_teardown(d);
    }
    d->cw = cw; d->ch = ch; d->depth = depth; d->chroma = chroma; d->profile_std = std_profile; d->max_dpb_frames = max_dpb; d->num_reorder = reorder;
    int rc = build_session(d, why, wl);
    if (rc) { session_teardown(d); return rc; }
    d->params_dirty = 1;
    return 0;
}

static void hold_out(nvg_vdec *d, const nvg_out *o, int n, nvg_frame *frames, int *nf, int max)
{
    for (int i = 0; i < n && *nf < max; i++) {
        nvg_frame *f = &frames[(*nf)++];
        f->user = o[i].user; f->slot = o[i].slot; f->poc = o[i].poc;
        f->width = d->crop_w; f->height = d->crop_h; f->bit_depth = d->depth; f->chroma = d->chroma;
        nvg_dpb_hold(&d->dpb, o[i].slot, 1);
    }
}

static int finish_picture264(nvg_vdec *d, pic_in *pi, const nvg_h264_slice *first, nvg_frame *out, int *nout, char *why, size_t wl)
{
    const nvg_h264_pps *pp = &d->pps264[first->pps_id];
    const nvg_h264_sps *sp = &d->sps264[pp->std.seq_parameter_set_id];
    if (first->field_pic) { say(why, wl, "interlaced field pictures (PAFF) are not decoded yet"); return NVG_VIDEO_E_UNSUPPORTED; }
    if (sp->unsupported) { say(why, wl, "lossless or separate-plane H.264 is not a hardware profile"); return NVG_VIDEO_E_UNSUPPORTED; }
    d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
    int il = !sp->std.flags.frame_mbs_only_flag;
    if (d->have_stream && d->interlaced != il) d->profile_std = -1;     /* a different picture layout: a new session */
    d->interlaced = il;
    int rc = ensure_session(d, sp->width, sp->height, vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                            h264_std_profile((int)sp->std.profile_idc), sp->max_dpb_frames, sp->num_reorder_frames, why, wl);
    if (rc) return rc;
    if (d->params_dirty && (rc = rebuild_params(d, why, wl))) return rc;
    nvg_cur cur; nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    rc = nvg_h264_dpb_begin(&d->dpb, sp, pp, first, pi->user, &cur, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    if (rc) { say(why, wl, "the DPB has no free slot"); return NVG_VIDEO_E_STATE; }
    /* slices whose initial list the decoder would order wrongly are sent rewritten */
    uint8_t **own = NULL; int nown = 0;
    for (int i = 0; i < pi->n && !rc; i++) {
        nvg_h264_slice sl; uint8_t *nn; size_t nl;
        if (nvg_h264_parse_slice(pi->nal[i], pi->size[i], d->sps264, d->pps264, &sl, NULL, NULL)) continue;
        int fx = nvg_h264_fix_list0(sp, d->pps264[sl.pps_id].std.flags.entropy_coding_mode_flag, &sl, &cur, pi->nal[i], pi->size[i], &nn, &nl);
        if (fx == 1 && !own && !(own = malloc((size_t)pi->n * sizeof *own))) { free(nn); fx = -1; }
        if (fx < 0) { say(why, wl, "cannot rewrite the slice's reference list"); rc = NVG_VIDEO_E_NOMEM; }
        if (fx == 1) { own[nown++] = nn; pi->nal[i] = nn; pi->size[i] = nl; }
    }
    if (!rc) rc = decode_picture(d, pi, &cur, first, NULL, why, wl);
    while (nown) free(own[--nown]);
    free(own);
    if (rc) { d->dpb.pic[cur.slot].in_use = 0; return rc; }
    rc = nvg_h264_dpb_end(&d->dpb, sp, first, &cur, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return rc ? NVG_VIDEO_E_STATE : 0;
}

static int finish_picture265(nvg_vdec *d, pic_in *pi, const nvg_hevc_slice *first, nvg_frame *out, int *nout, char *why, size_t wl)
{
    const nvg_hevc_pps *pp = &d->ps265.pps[first->pps_id];
    const nvg_hevc_sps *sp = &d->ps265.sps[pp->std.pps_seq_parameter_set_id];
    if (sp->unsupported || pp->unsupported) { say(why, wl, "HEVC multilayer, 3D or screen-content extensions are not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
    d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
    int hi = sp->std.sps_max_sub_layers_minus1;
    int maxdpb = sp->dpb.max_dec_pic_buffering_minus1[hi] + 1;
    int rc = ensure_session(d, sp->width, sp->height, vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                            h265_std_profile((int)sp->ptl.general_profile_idc), maxdpb, sp->dpb.max_num_reorder_pics[hi], why, wl);
    if (rc) return rc;
    if (d->params_dirty && (rc = rebuild_params(d, why, wl))) return rc;
    nvg_cur cur; nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    rc = nvg_hevc_dpb_begin(&d->dpb, sp, first, pi->user, &cur, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    if (rc) { say(why, wl, "the DPB has no free slot"); return NVG_VIDEO_E_STATE; }
    if (cur.skip) return 0;                     /* RASL picture after a random access point: not decodable, not shown */
    rc = decode_picture(d, pi, &cur, NULL, first, why, wl);
    if (rc) { d->dpb.pic[cur.slot].in_use = 0; return rc; }
    rc = nvg_hevc_dpb_end(&d->dpb, sp, first, &cur, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return rc ? NVG_VIDEO_E_STATE : 0;
}


/* ------------------------------------------------------------------ AV1 and VP9 */

static int chroma_of(int subx, int suby) { return subx && suby ? 1 : subx && !suby ? 2 : !subx && !suby ? 3 : 0; }

/* (re)builds the session when the stream's shape changed. A new shape starts at a key frame: its references are dropped, but pictures the
 * application still holds are not ours to take away. */
static int fc_ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int film_grain, char *why, size_t wl)
{
    if (d->have_stream && d->cw == cw && d->ch == ch && d->depth == depth && d->chroma == chroma && d->profile_std == std_profile && d->film_grain == film_grain) return 0;
    if (d->have_stream) {
        for (int i = 0; i < d->fdpb.nslots; i++)
            if (d->fdpb.held[i]) { say(why, wl, "the stream's format changed: flush and drain every frame first"); return NVG_VIDEO_E_RECONFIG; }
        session_teardown(d);
    }
    d->cw = cw; d->ch = ch; d->depth = depth; d->chroma = chroma; d->profile_std = std_profile; d->film_grain = film_grain;
    d->crop_x = d->crop_y = 0; d->crop_w = cw; d->crop_h = ch;
    int rc = build_session(d, why, wl);
    if (rc) { session_teardown(d); return rc; }
    d->params_dirty = 1;
    memset(d->slot_w, 0, sizeof d->slot_w); memset(d->slot_h, 0, sizeof d->slot_h);
    return 0;
}

static int fc_emit(nvg_vdec *d, int slot, uint32_t w, uint32_t h, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    if (*nout >= NVG_DPB_MAX_OUT) { say(why, wl, "more than %d frames in one sample", NVG_DPB_MAX_OUT); return NVG_VIDEO_E_UNSUPPORTED; }
    nvg_frame *f = &out[(*nout)++];
    f->user = user; f->slot = slot; f->width = w; f->height = h; f->bit_depth = d->depth; f->chroma = d->chroma; f->poc = d->out_count++;
    nvg_fdpb_hold(&d->fdpb, slot, 1);
    return 0;
}

static int fc_copy_bitstream(nvg_vdec *d, const uint8_t *src, size_t n, size_t *range, char *why, size_t wl)
{
    nvg_video *v = d->v;
    *range = (n + d->bs_size_align - 1) / d->bs_size_align * d->bs_size_align;
    int rc = ensure_bitstream(d, *range, why, wl);
    if (rc) return rc;
    memcpy(d->bs.p, src, n); memset((uint8_t *)d->bs.p + n, 0, *range - n);
    if (!d->bs.coherent) { VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, d->bs.m, 0, VK_WHOLE_SIZE }; v->vk.FlushMappedMemoryRanges(v->dev, 1, &mr); }
    return 0;
}

static int fc_decode_av1(nvg_vdec *d, const uint8_t *sample, nvg_av1_pic *pic, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    nvg_av1_pic_fix(pic);
    if (pic->show_existing) {
        int slot = d->fdpb.map[pic->frame_to_show];
        if (slot < 0) { say(why, wl, "show_existing_frame of a reference that was never decoded"); return NVG_VIDEO_E_STATE; }
        if (pic->refresh_flags) nvg_fdpb_refresh(&d->fdpb, (unsigned)pic->refresh_flags, slot);     /* a key frame shown again refreshes every reference name */
        return fc_emit(d, slot, d->slot_w[slot], d->slot_h[slot], user, out, nout, why, wl);
    }
    if (pic->ntiles == 0 || !pic->complete) { say(why, wl, "the frame's tile groups are incomplete"); return NVG_VIDEO_E_BAD_STREAM; }
    size_t range;
    int rc = fc_copy_bitstream(d, sample + pic->range_off, pic->range_len, &range, why, wl);
    if (rc) return rc;
    int cur = nvg_fdpb_alloc(&d->fdpb);
    if (cur < 0) { say(why, wl, "the DPB has no free slot: release the frames you hold"); return NVG_VIDEO_E_STATE; }
    VkVideoPictureResourceInfoKHR ref_res[8], setup_res, dst_res;
    VkVideoReferenceSlotInfoKHR ref_slot[8], begin_slot[9], setup_slot;
    VkVideoDecodeAV1DpbSlotInfoKHR dpbi[8], setup_dpb;
    int name_slot[7], nref = 0, slots_seen[8];
    for (int i = 0; i < 7; i++) {
        name_slot[i] = -1;
        if (!pic->ref_valid[1 + i]) continue;
        int slot = d->fdpb.map[pic->ref_idx[i]];
        if (slot < 0) { nvg_fdpb_done(&d->fdpb, cur); say(why, wl, "reference name %d points at a picture that was never decoded", pic->ref_idx[i]); return NVG_VIDEO_E_STATE; }
        name_slot[i] = slot;
        int seen = 0;
        for (int k = 0; k < nref; k++) if (slots_seen[k] == slot) seen = 1;
        if (seen) continue;
        slots_seen[nref] = slot;
        ref_res[nref] = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, { d->slot_w[slot], d->slot_h[slot] }, 0, d->dpb_view };
        dpbi[nref] = (VkVideoDecodeAV1DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_DPB_SLOT_INFO_KHR, NULL, &pic->ref_info[1 + i] };
        ref_slot[nref] = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, &dpbi[nref], slot, &ref_res[nref] };
        begin_slot[nref] = ref_slot[nref];
        nref++;
    }
    for (int k = 0; k < nref; k++) ref_res[k].baseArrayLayer = (uint32_t)ref_slot[k].slotIndex;
    int sep = d->distinct && (!d->coincide || pic->apply_grain);          /* without grain the output must be the DPB picture where they coincide */
    VkExtent2D ext = { pic->up_w, pic->h };
    setup_res = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, ext, (uint32_t)cur, d->dpb_view };
    dst_res = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, ext, (uint32_t)cur, sep ? d->out_view : d->dpb_view };
    setup_dpb = (VkVideoDecodeAV1DpbSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_DPB_SLOT_INFO_KHR, NULL, &pic->setup_info };
    setup_slot = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, &setup_dpb, cur, &setup_res };
    begin_slot[nref] = setup_slot; begin_slot[nref].slotIndex = -1;
    VkVideoDecodeAV1PictureInfoKHR av1i = { VK_STRUCTURE_TYPE_VIDEO_DECODE_AV1_PICTURE_INFO_KHR, NULL, &pic->std, { 0 }, 0, pic->ntiles, pic->tile_off, pic->tile_size };
    for (int i = 0; i < 7; i++) av1i.referenceNameSlotIndices[i] = name_slot[i];
    VkVideoDecodeInfoKHR di = { VK_STRUCTURE_TYPE_VIDEO_DECODE_INFO_KHR, &av1i, 0, d->bs.b, 0, range, dst_res, &setup_slot, (uint32_t)nref, ref_slot };
    rc = submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
    nvg_fdpb_done(&d->fdpb, cur);
    if (rc) return rc;
    d->slot_w[cur] = pic->up_w; d->slot_h[cur] = pic->h; d->slot_out[cur] = (uint8_t)sep;
    nvg_fdpb_refresh(&d->fdpb, (unsigned)pic->refresh_flags, cur);
    if (pic->show_frame) return fc_emit(d, cur, pic->up_w, pic->h, user, out, nout, why, wl);
    return 0;
}

static int map_av1_err(int rc, char *why, size_t wl)
{
    switch (rc) {
    case NVG_AV1_UNSUPPORTED: say(why, wl, "an AV1 feature this build does not decode (large-scale tiles, more than %d tiles or %d frames in a sample, or an unsupported profile)", NVG_AV1_MAX_TILES, NVG_AV1_MAX_PICS); return NVG_VIDEO_E_UNSUPPORTED;
    case NVG_AV1_NO_REF: say(why, wl, "a frame refers to a reference that was never decoded or to a missing sequence header"); return NVG_VIDEO_E_STATE;
    default: say(why, wl, "malformed AV1 sample"); return NVG_VIDEO_E_BAD_STREAM;
    }
}

static int fc_sample_av1(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    if (!d->tu) { d->tu = malloc(sizeof *d->tu); if (!d->tu) return NVG_VIDEO_E_NOMEM; }
    int rc = nvg_av1_parse_tu(&d->av1, sample, n, d->tu, NULL, NULL);
    if (rc) return map_av1_err(rc, why, wl);
    const nvg_av1_seq *sq = &d->av1.seq;
    if (!sq->valid) { say(why, wl, "no AV1 sequence header yet"); return NVG_VIDEO_E_STATE; }
    if (d->tu->npics == 0) return 0;
    if (sq->mono) { say(why, wl, "monochrome AV1 is not decoded yet"); return NVG_VIDEO_E_UNSUPPORTED; }
    if (chroma_of(sq->subx, sq->suby) != 1 || sq->bit_depth > 10) { say(why, wl, "AV1 %d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", sq->bit_depth, sq->subx ? "4:2:2" : "4:4:4"); return NVG_VIDEO_E_UNSUPPORTED; }
    if ((sq->op_idc >> 8) & 0xe) { say(why, wl, "AV1 with several spatial layers is not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
    rc = fc_ensure_session(d, sq->max_w, sq->max_h, sq->bit_depth, 1, sq->profile, sq->film_grain_present, why, wl);
    if (rc) return rc;
    if (d->tu->seq_new) d->params_dirty = 1;
    if (d->params_dirty && (rc = rebuild_params(d, why, wl))) return rc;
    for (int i = 0; i < d->tu->npics && !rc; i++) rc = fc_decode_av1(d, sample, &d->tu->pic[i], user, out, nout, why, wl);
    return rc;
}

static int fc_decode_vp9(nvg_vdec *d, const uint8_t *fr, size_t n, nvg_vp9_hdr *h, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    if (h->show_existing) {
        int slot = d->fdpb.map[h->frame_to_show];
        if (slot < 0) { say(why, wl, "show_existing_frame of a reference that was never decoded"); return NVG_VIDEO_E_STATE; }
        return fc_emit(d, slot, d->slot_w[slot], d->slot_h[slot], user, out, nout, why, wl);
    }
    int chroma = chroma_of(h->subx, h->suby);
    if (chroma != 1 || h->bit_depth > 10) { say(why, wl, "VP9 %d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", h->bit_depth, chroma == 3 ? "4:4:4" : chroma == 2 ? "4:2:2" : "4:4:0"); return NVG_VIDEO_E_UNSUPPORTED; }
    int intra = h->key || h->intra_only, rc;
    if (intra || !d->have_stream) rc = fc_ensure_session(d, h->width, h->height, h->bit_depth, 1, h->pic.profile, 0, why, wl);
    else if (h->width > d->cw || h->height > d->ch || h->bit_depth != d->depth) { say(why, wl, "an inter frame larger than the session or with another bit depth"); return NVG_VIDEO_E_UNSUPPORTED; }
    else rc = 0;
    if (rc) return rc;
    size_t range;
    if ((rc = fc_copy_bitstream(d, fr, n, &range, why, wl))) return rc;
    int cur = nvg_fdpb_alloc(&d->fdpb);
    if (cur < 0) { say(why, wl, "the DPB has no free slot: release the frames you hold"); return NVG_VIDEO_E_STATE; }
    VkVideoPictureResourceInfoKHR ref_res[3], setup_res, dst_res;
    VkVideoReferenceSlotInfoKHR ref_slot[3], begin_slot[4], setup_slot;
    int name_slot[3] = { -1, -1, -1 }, nref = 0, seen_slots[3];
    for (int i = 0; i < 3 && !intra; i++) {
        int slot = d->fdpb.map[h->ref_idx[i]];
        if (slot < 0) { nvg_fdpb_done(&d->fdpb, cur); say(why, wl, "reference name %d points at a picture that was never decoded", h->ref_idx[i]); return NVG_VIDEO_E_STATE; }
        name_slot[i] = slot;
        int seen = 0;
        for (int k = 0; k < nref; k++) if (seen_slots[k] == slot) seen = 1;
        if (seen) continue;
        seen_slots[nref] = slot;
        ref_res[nref] = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, { d->slot_w[slot], d->slot_h[slot] }, (uint32_t)slot, d->dpb_view };
        ref_slot[nref] = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, slot, &ref_res[nref] };
        begin_slot[nref] = ref_slot[nref];
        nref++;
    }
    VkExtent2D ext = { h->width, h->height };
    setup_res = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, ext, (uint32_t)cur, d->dpb_view };
    dst_res = (VkVideoPictureResourceInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, { 0, 0 }, ext, (uint32_t)cur, d->distinct ? d->out_view : d->dpb_view };
    setup_slot = (VkVideoReferenceSlotInfoKHR){ VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, cur, &setup_res };
    begin_slot[nref] = setup_slot; begin_slot[nref].slotIndex = -1;
    VkVideoDecodeVP9PictureInfoKHR vi = { VK_STRUCTURE_TYPE_VIDEO_DECODE_VP9_PICTURE_INFO_KHR, NULL, &h->pic, { name_slot[0], name_slot[1], name_slot[2] },
                                          0, h->uncompressed_size, h->tiles_offset };
    VkVideoDecodeInfoKHR di = { VK_STRUCTURE_TYPE_VIDEO_DECODE_INFO_KHR, &vi, 0, d->bs.b, 0, range, dst_res, &setup_slot, (uint32_t)nref, ref_slot };
    rc = submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
    nvg_fdpb_done(&d->fdpb, cur);
    if (rc) return rc;
    d->slot_w[cur] = h->width; d->slot_h[cur] = h->height; d->slot_out[cur] = (uint8_t)d->distinct;
    nvg_fdpb_refresh(&d->fdpb, (unsigned)h->refresh_flags, cur);
    if (h->show_frame) return fc_emit(d, cur, h->width, h->height, user, out, nout, why, wl);
    return 0;
}

static int fc_sample_vp9(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    size_t off[8], len[8];
    int nf = nvg_vp9_superframe(sample, n, off, len);
    if (nf < 0) { say(why, wl, "malformed VP9 superframe index"); return NVG_VIDEO_E_BAD_STREAM; }
    for (int i = 0; i < nf; i++) {
        if (len[i] == 0) continue;
        nvg_vp9_hdr h;
        int rc = nvg_vp9_parse(&d->vp9, sample + off[i], len[i], &h, NULL, NULL);
        if (rc == NVG_VP9_NO_REF) { say(why, wl, "a VP9 frame refers to a reference that was never decoded"); return NVG_VIDEO_E_STATE; }
        if (rc == NVG_VP9_UNSUPPORTED) { say(why, wl, "an unsupported VP9 profile"); return NVG_VIDEO_E_UNSUPPORTED; }
        if (rc) { say(why, wl, "malformed VP9 frame header"); return NVG_VIDEO_E_BAD_STREAM; }
        rc = fc_decode_vp9(d, sample + off[i], len[i], &h, user, out, nout, why, wl);
        if (rc) return rc;
    }
    return 0;
}

int nvg_vdec_decode(nvg_vdec *d, const uint8_t *sample, size_t n, int annexb, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    say(why, wl, "ok");
    *nout = 0;
    if (d->codec == NVG_VCODEC_AV1) { if (annexb) { say(why, wl, "AV1 Annex B (length-delimited) streams are not decoded; give low-overhead OBUs"); return NVG_VIDEO_E_UNSUPPORTED; } return fc_sample_av1(d, sample, n, user, out, nout, why, wl); }
    if (d->codec == NVG_VCODEC_VP9) return fc_sample_vp9(d, sample, n, user, out, nout, why, wl);
    size_t maxn = 4096;
    nvg_nal *nals = malloc(maxn * sizeof *nals);
    if (!nals) { say(why, wl, "out of memory"); return NVG_VIDEO_E_NOMEM; }
    long cnt;
    if (annexb || d->nal_len_size == 0) { cnt = (long)nvg_annexb_split(sample, n, nals, maxn); if ((size_t)cnt > maxn) cnt = (long)maxn; }
    else cnt = nvg_lenpfx_split(sample, n, d->nal_len_size, nals, maxn);
    if (cnt < 0) { free(nals); say(why, wl, "malformed length-prefixed sample"); return NVG_VIDEO_E_BAD_STREAM; }
    pic_in *pi = calloc(1, sizeof *pi);
    if (!pi) { free(nals); return NVG_VIDEO_E_NOMEM; }
    int rc = 0, have = 0, total_out = 0;
    nvg_h264_slice s264, first264; nvg_hevc_slice s265, first265;
    memset(&first264, 0, sizeof first264); memset(&first265, 0, sizeof first265);
    for (long i = 0; i <= cnt && !rc; i++) {
        int boundary = 0, vcl = 0;
        if (i < cnt) {
            const uint8_t *nal = nals[i].data; size_t sz = nals[i].size;
            if (d->codec == NVG_VCODEC_H264) {
                int t = nal[0] & 31;
                if (t == 7 || t == 8) {
                    if (have) boundary = 1; else { rc = h264_param_nal(d, nal, sz, why, wl); continue; }
                } else if (t == 1 || t == 5) {
                    vcl = 1;
                    if (nvg_h264_parse_slice(nal, sz, d->sps264, d->pps264, &s264, NULL, NULL)) {
                        say(why, wl, "slice header refers to a missing or malformed parameter set"); rc = NVG_VIDEO_E_STATE; break;
                    }
                    if (have && s264.first_mb == 0) boundary = 1;
                } else if (have && (t == 9 || t == 6)) boundary = 1;
            } else {
                int t = (nal[0] >> 1) & 63;
                if (t >= 32 && t <= 34) {
                    if (have) boundary = 1; else { rc = h265_param_nal(d, nal, sz, why, wl); continue; }
                } else if (t < 22) {
                    vcl = 1;
                    if (nvg_hevc_parse_slice(&d->ps265, nal, sz, &s265, NULL, NULL)) {
                        say(why, wl, "slice header refers to a missing or malformed parameter set"); rc = NVG_VIDEO_E_STATE; break;
                    }
                    if (have && s265.first_slice_segment_in_pic) boundary = 1;
                } else if (have && (t == 35 || t == 39)) boundary = 1;
            }
        } else boundary = have;
        if (boundary && have) {
            nvg_frame fr[NVG_DPB_MAX_OUT]; int nf = 0;
            rc = d->codec == NVG_VCODEC_H264 ? finish_picture264(d, pi, &first264, fr, &nf, why, wl) : finish_picture265(d, pi, &first265, fr, &nf, why, wl);
            for (int k = 0; k < nf && total_out < NVG_DPB_MAX_OUT; k++) out[total_out++] = fr[k];
            have = 0; pi->n = 0; pi->intra = 0;
            /* parameter sets that came after the slices apply to the next picture */
            if (!rc && i < cnt && !vcl) { rc = d->codec == NVG_VCODEC_H264 ? h264_param_nal(d, nals[i].data, nals[i].size, why, wl) : h265_param_nal(d, nals[i].data, nals[i].size, why, wl); continue; }
        }
        if (i < cnt && vcl && !rc) {
            if (!have) {
                pi->user = user; pi->intra = 1; have = 1;
                if (d->codec == NVG_VCODEC_H264) first264 = s264; else first265 = s265;
            }
            if (pi->n >= MAXSLICES) { say(why, wl, "more than %d slices in a picture", MAXSLICES); rc = NVG_VIDEO_E_UNSUPPORTED; break; }
            int is_i = d->codec == NVG_VCODEC_H264 ? (s264.slice_type == 2 || s264.slice_type == 4) : s265.slice_type == 2;
            if (!is_i) pi->intra = 0;
            pi->nal[pi->n] = nals[i].data; pi->size[pi->n] = nals[i].size; pi->n++;
        }
    }
    *nout = total_out;
    free(pi); free(nals);
    return rc;
}

int nvg_vdec_drain(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t wl)
{
    nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    say(why, wl, "ok");
    if (!d->have_stream || d->frame_codec) { *nout = 0; return 0; }
    nvg_dpb_drain(&d->dpb, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return 0;
}

int nvg_vdec_flush(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t wl)
{
    nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    say(why, wl, "ok");
    if (!d->have_stream || d->frame_codec) { *nout = 0; return 0; }       /* AV1 and VP9 output in decode order: nothing is held back */
    nvg_dpb_flush(&d->dpb, o, &no);
    hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return 0;
}

int nvg_vdec_read(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2], char *why, size_t wl)
{
    say(why, wl, "ok");
    if (!d || !f || !dst || !stride || !dst[0] || !dst[1]) {
        say(why, wl, "read requires a decoder, frame, two destination planes and two strides");
        return NVG_VIDEO_E_ARGUMENT;
    }
    nvg_video *v = d->v;
    if (!d->have_stream || f->slot < 0 || f->slot >= (int)d->nslots) {
        say(why, wl, "stale frame");
        return NVG_VIDEO_E_STATE;
    }
    if (!f->width || !f->height || f->width > d->img_w || f->height > d->img_h ||
        (d->chroma != 1 && d->chroma != 2)) {
        say(why, wl, "invalid frame dimensions or chroma format");
        return NVG_VIDEO_E_STATE;
    }

    const size_t bps = d->depth > 8 ? 2u : 1u;
    const uint32_t vdiv = d->chroma == 1 ? 2u : 1u;
    const size_t y_bytes = (size_t)f->width * bps;
    const size_t uv_samples = ((size_t)f->width + 1u) & ~(size_t)1u;
    const size_t uv_bytes = uv_samples * bps;
    if (stride[0] < y_bytes || stride[1] < uv_bytes) {
        say(why, wl, "destination stride is shorter than a visible row");
        return NVG_VIDEO_E_ARGUMENT;
    }

    /* The visible rectangle must fit the decoded image. Chroma is interleaved, so its
     * horizontal origin must address a complete UV pair; 4:2:0 also subsamples rows. */
    if (d->crop_x > d->img_w || d->crop_y > d->img_h ||
        f->width > d->img_w - d->crop_x || f->height > d->img_h - d->crop_y ||
        (d->crop_x & 1u) || (vdiv == 2u && (d->crop_y & 1u)) ||
        uv_samples > d->img_w - d->crop_x) {
        say(why, wl, "frame crop exceeds the decoded image or is not chroma-aligned");
        return NVG_VIDEO_E_STATE;
    }

    const uint32_t ch_rows = (f->height - 1u) / vdiv + 1u;
    const uint32_t ch_start_y = d->crop_y / vdiv;
    const uint32_t img_ch_rows = d->img_h / vdiv;
    if (ch_start_y > img_ch_rows || ch_rows > img_ch_rows - ch_start_y) {
        say(why, wl, "chroma crop exceeds the decoded image");
        return NVG_VIDEO_E_STATE;
    }

    if ((size_t)d->img_w > SIZE_MAX / bps) {
        say(why, wl, "decoded row size overflows size_t");
        return NVG_VIDEO_E_STATE;
    }
    const size_t row0 = (size_t)d->img_w * bps;
    if (d->img_h && row0 > SIZE_MAX / d->img_h) {
        say(why, wl, "decoded luma size overflows size_t");
        return NVG_VIDEO_E_STATE;
    }
    const size_t p0 = row0 * d->img_h;
    if (p0 > SIZE_MAX - 255u) {
        say(why, wl, "decoded plane offset overflows size_t");
        return NVG_VIDEO_E_STATE;
    }
    if (d->img_h / vdiv && row0 > SIZE_MAX / (d->img_h / vdiv)) {
        say(why, wl, "decoded chroma size overflows size_t");
        return NVG_VIDEO_E_STATE;
    }
    const size_t p1 = row0 * (d->img_h / vdiv);
    const size_t p1_off = (p0 + 255u) & ~(size_t)255u;
    if (p1 > SIZE_MAX - p1_off) {
        say(why, wl, "decoded staging-buffer size overflows size_t");
        return NVG_VIDEO_E_STATE;
    }
    const size_t need = p1_off + p1;
    if (d->stage.size < need) {
        buf_destroy(d, &d->stage);
        int rc = buf_create(d, &d->stage, need, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0, 1, why, wl);
        if (rc) return rc;
    }
    int sep = d->distinct && (!d->frame_codec || d->slot_out[f->slot]);
    VkImage img = sep ? d->out_img : d->dpb_img;
    VkImageLayout rest = sep ? VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR : VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR;
    VkCommandBuffer cb = d->cmd;
    v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    v->vk.BeginCommandBuffer(cb, &cbi);
    img_barrier(d, cb, img, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR,
                VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy reg[2] = {
        { 0, 0, 0, { VK_IMAGE_ASPECT_PLANE_0_BIT, 0, (uint32_t)f->slot, 1 }, { 0, 0, 0 }, { d->img_w, d->img_h, 1 } },
        { p1_off, 0, 0, { VK_IMAGE_ASPECT_PLANE_1_BIT, 0, (uint32_t)f->slot, 1 }, { 0, 0, 0 }, { d->img_w / 2, d->img_h / vdiv, 1 } } };
    v->vk.CmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->stage.b, 2, reg);
    img_barrier(d, cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
    v->vk.EndCommandBuffer(cb);
    int rc = submit_wait(d, cb, why, wl);
    if (rc) return rc;
    if (!d->stage.coherent) { VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, d->stage.m, 0, VK_WHOLE_SIZE }; v->vk.InvalidateMappedMemoryRanges(v->dev, 1, &mr); }
    const uint8_t *s = d->stage.p;
    if (!d->crop_x && !d->crop_y && f->width == d->img_w && stride[0] == row0 && stride[1] == row0) {   /* PA7: one copy per plane */
        memcpy(dst[0], s, (size_t)f->height * row0);
        memcpy(dst[1], s + p1_off, (size_t)ch_rows * row0);
        return 0;
    }
    for (uint32_t y = 0; y < f->height; y++)
        memcpy(dst[0] + y * stride[0], s + (size_t)(d->crop_y + y) * row0 + (size_t)d->crop_x * bps, y_bytes);
    for (uint32_t y = 0; y < ch_rows; y++)
        memcpy(dst[1] + y * stride[1], s + p1_off + (size_t)(ch_start_y + y) * row0 + (size_t)d->crop_x * bps, uv_bytes);
    return 0;
}

/* ------------------------------------------------------------------ PA7: frames into the destination's own pages */

static void host_drop(nvg_vdec *d, struct hostimp *h)
{
    nvg_video *v = d->v;
    if (!v->lost) {                      /* lost: leaked on purpose with everything else the GPU may still use */
        if (h->b) v->vk.DestroyBuffer(v->dev, h->b, NULL);
        if (h->m) v->vk.FreeMemory(v->dev, h->m, NULL);
        if (h->key && h->keep.drop) h->keep.drop(h->keep.ctx, h->key);
    }
    memset(h, 0, sizeof *h);
}

/* The host pages [base, base + size) as a buffer the copy may write: an import kept under key, or a new one. */
static int host_import(nvg_vdec *d, uint64_t key, uint64_t base, uint64_t size, const nvg_host_keep *keep, struct hostimp **out,
                       char *why, size_t wl)
{
    nvg_video *v = d->v;
    const size_t nh = sizeof d->host / sizeof *d->host;
    struct hostimp *h = NULL, *lru = NULL;
    for (size_t i = 0; i < nh; i++) {
        struct hostimp *x = &d->host[i];
        if (x->b && key && x->key == key && x->base == base && x->size == size) { x->used = ++d->host_clock; *out = x; return 0; }
        if (!x->b) { if (!h) h = x; }
        else if (!lru || x->used < lru->used) lru = x;
    }
    if (key && !h) { host_drop(d, lru); h = lru; }   /* the least recently used buffer lets go of its pages */
    struct hostimp tmp; if (!key) { memset(&tmp, 0, sizeof tmp); h = &tmp; }
    VkMemoryHostPointerPropertiesEXT mp = { VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
    VkResult r = v->vk.GetMemoryHostPointerPropertiesEXT(v->dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT,
                                                         (void *)(uintptr_t)base, &mp);
    if (r || !mp.memoryTypeBits) { say(why, wl, "host pages not importable (%d, types 0x%x)", r, mp.memoryTypeBits); return NVG_VIDEO_E_UNSUPPORTED; }
    VkExternalMemoryBufferCreateInfo eb = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &eb, 0, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if ((r = v->vk.CreateBuffer(v->dev, &bi, NULL, &h->b))) { h->b = VK_NULL_HANDLE; say(why, wl, "vkCreateBuffer (host): %d", r); return NVG_VIDEO_E_UNSUPPORTED; }
    VkMemoryRequirements mr; v->vk.GetBufferMemoryRequirements(v->dev, h->b, &mr);
    int mt = find_mem(v, mr.memoryTypeBits & mp.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    if (mt < 0 || mr.size > size) {
        v->vk.DestroyBuffer(v->dev, h->b, NULL); memset(h, 0, sizeof *h);
        say(why, wl, "no coherent memory type for the host pages (bits 0x%x, size %llu > %llu)", mr.memoryTypeBits & mp.memoryTypeBits,
            (unsigned long long)mr.size, (unsigned long long)size);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    VkImportMemoryHostPointerInfoEXT imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, NULL,
                                             VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, (void *)(uintptr_t)base };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp, size, (uint32_t)mt };
    if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &h->m)) || (r = v->vk.BindBufferMemory(v->dev, h->b, h->m, 0))) {
        if (h->m) v->vk.FreeMemory(v->dev, h->m, NULL);
        v->vk.DestroyBuffer(v->dev, h->b, NULL); memset(h, 0, sizeof *h);
        say(why, wl, "host pages import: %d", r);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    h->base = base; h->size = size; h->used = ++d->host_clock;
    if (key) { h->key = key; h->keep = *keep; if (keep->keep) keep->keep(keep->ctx, key); *out = h; return 0; }
    *out = NULL;
    d->host_tmp = tmp;                   /* one frame only: the caller drops it after the copy */
    return 0;
}

int nvg_vdec_read_host(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2], uint64_t key,
                       const nvg_host_keep *keep, char *why, size_t wl)
{
    say(why, wl, "ok");
    if (!d || !f || !dst || !stride || !dst[0] || !dst[1]) {
        say(why, wl, "host read requires a decoder, frame, two destination planes and two strides");
        return NVG_VIDEO_E_ARGUMENT;
    }
    nvg_video *v = d->v;
    if (!d->have_stream || f->slot < 0 || f->slot >= (int)d->nslots) { say(why, wl, "stale frame"); return NVG_VIDEO_E_STATE; }
    if (!f->width || !f->height || f->width > d->img_w || f->height > d->img_h ||
        (d->chroma != 1 && d->chroma != 2)) {
        say(why, wl, "invalid frame dimensions or chroma format");
        return NVG_VIDEO_E_STATE;
    }
    if (key && (!keep || !keep->keep || !keep->drop)) key = 0;
    const size_t bps = d->depth > 8 ? 2u : 1u;
    const uint32_t vdiv = d->chroma == 1 ? 2u : 1u;
    const uint32_t cw = f->width / 2u + f->width % 2u, chh = (f->height - 1u) / vdiv + 1u;
    const size_t y_bytes = (size_t)f->width * bps;
    const size_t uv_bytes = (size_t)cw * 2u * bps;
    if (stride[0] < y_bytes || stride[1] < uv_bytes) {
        say(why, wl, "destination stride is shorter than a visible row");
        return NVG_VIDEO_E_ARGUMENT;
    }
    if (d->crop_x > d->img_w || d->crop_y > d->img_h ||
        f->width > d->img_w - d->crop_x || f->height > d->img_h - d->crop_y ||
        (d->crop_x & 1u) || (d->crop_y % vdiv) ||
        cw > ((d->img_w - d->crop_x) / 2u + (d->img_w - d->crop_x) % 2u) ||
        d->crop_y / vdiv > ((d->img_h - 1u) / vdiv + 1u) ||
        chh > ((d->img_h - 1u) / vdiv + 1u) - d->crop_y / vdiv ||
        d->crop_x > INT32_MAX || d->crop_y > INT32_MAX) {
        say(why, wl, "frame crop exceeds the decoded image or is not chroma-aligned");
        return NVG_VIDEO_E_STATE;
    }
    if (stride[0] / bps > UINT32_MAX || stride[1] / (2u * bps) > UINT32_MAX) {
        say(why, wl, "destination row length exceeds Vulkan's 32-bit field");
        return NVG_VIDEO_E_ARGUMENT;
    }
    /* The host path writes whole texels; unsuitable alignment falls back to the CPU path. */
    if (stride[0] % bps || stride[1] % (2u * bps) ||
        ((uintptr_t)dst[0] & 3u) || ((uintptr_t)dst[1] & 3u)) {
        say(why, wl, "the destination's layout does not suit a copy into its pages");
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (!v->host_align || !v->vk.GetMemoryHostPointerPropertiesEXT) {
        say(why, wl, "no host-memory import on this device");
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    const uint64_t a = v->host_align;
    const uint64_t s0 = (uintptr_t)dst[0], s1 = (uintptr_t)dst[1];
    const uint64_t rows0 = (uint64_t)f->height - 1u, rows1 = (uint64_t)chh - 1u;
    if ((rows0 && stride[0] > (UINT64_MAX - y_bytes) / rows0) ||
        (rows1 && stride[1] > (UINT64_MAX - uv_bytes) / rows1)) {
        say(why, wl, "destination plane span overflows");
        return NVG_VIDEO_E_ARGUMENT;
    }
    const uint64_t span0 = rows0 * stride[0] + y_bytes;
    const uint64_t span1 = rows1 * stride[1] + uv_bytes;
    if (span0 > UINT64_MAX - s0 || span1 > UINT64_MAX - s1) {
        say(why, wl, "destination address range overflows");
        return NVG_VIDEO_E_ARGUMENT;
    }
    const uint64_t e0 = s0 + span0, e1 = s1 + span1;
    const uint64_t top = e0 > e1 ? e0 : e1;
    if (top > UINT64_MAX - (a - 1u)) {
        say(why, wl, "aligned destination address range overflows");
        return NVG_VIDEO_E_ARGUMENT;
    }
    const uint64_t lo = (s0 < s1 ? s0 : s1) & ~(a - 1u);
    const uint64_t hi = (top + a - 1u) & ~(a - 1u);
    if (hi - lo > (256ull << 20)) { say(why, wl, "the planes are too far apart to import together"); return NVG_VIDEO_E_UNSUPPORTED; }
    struct hostimp *h = NULL;
    int rc = host_import(d, key, lo, hi - lo, keep, &h, why, wl);
    if (rc) return rc;
    VkBuffer target = h ? h->b : d->host_tmp.b;
    int sep = d->distinct && (!d->frame_codec || d->slot_out[f->slot]);
    VkImage img = sep ? d->out_img : d->dpb_img;
    VkImageLayout rest = sep ? VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR : VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR;
    VkCommandBuffer cb = d->cmd;
    v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    v->vk.BeginCommandBuffer(cb, &cbi);
    img_barrier(d, cb, img, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR,
                VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy reg[2] = {
        { s0 - lo, (uint32_t)(stride[0] / bps), 0, { VK_IMAGE_ASPECT_PLANE_0_BIT, 0, (uint32_t)f->slot, 1 },
          { (int32_t)d->crop_x, (int32_t)d->crop_y, 0 }, { f->width, f->height, 1 } },
        { s1 - lo, (uint32_t)(stride[1] / (2 * bps)), 0, { VK_IMAGE_ASPECT_PLANE_1_BIT, 0, (uint32_t)f->slot, 1 },
          { (int32_t)(d->crop_x / 2), (int32_t)(d->crop_y / vdiv), 0 }, { cw, chh, 1 } } };
    v->vk.CmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, 2, reg);
    img_barrier(d, cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
    v->vk.EndCommandBuffer(cb);
    /* A kept import pins the physical pages it was made on. If the surface got other pages at the same address since
     * (Angry Birds' video flickered with kept imports, reinicio14), the GPU writes the old ones and the picture keeps its
     * previous content. So the first 16 bytes of each plane are set to the complement of what they hold; a GPU write
     * that lands changes them (a frame equal to the complement of the last one in 16 bytes is not a real case). Unchanged:
     * the import is dropped and the frame read the CPU way; the next one imports the new pages. */
    uint8_t canary[2][16]; size_t cn = (size_t)f->width * bps < 16 ? 0 : 16;
    if (h && cn)
        for (int p = 0; p < 2; p++) for (size_t k = 0; k < cn; k++) { canary[p][k] = (uint8_t)~dst[p][k]; dst[p][k] = canary[p][k]; }
    rc = submit_wait(d, cb, why, wl);    /* the writes are in the pages when the fence signals (coherent memory) */
    if (!h) host_drop(d, &d->host_tmp);
    else if (!rc && cn && (!memcmp(dst[0], canary[0], cn) || !memcmp(dst[1], canary[1], cn))) {
        host_drop(d, h);
        d->host_moved++;
        say(why, wl, "the surface's pages moved under its import (%llu times): re-imported at the next frame", (unsigned long long)d->host_moved);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    return rc;
}

void nvg_vdec_release(nvg_vdec *d, const nvg_frame *f)
{
    if (!d->have_stream) return;
    if (d->frame_codec) nvg_fdpb_hold(&d->fdpb, f->slot, -1); else nvg_dpb_hold(&d->dpb, f->slot, -1);
}

/* ------------------------------------------------------------------ probing a stream before registering a session */

static int probe_frame_codec(nvg_video *v, int codec, const uint8_t *x, size_t n, char *why, size_t wl)
{
    const nvg_video_codec_info *ci = &v->info.dec[codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    int depth = 8, chroma = 1, std = 0, fg = 0; uint32_t w = 0, h = 0;
    if (codec == NVG_VCODEC_AV1 && n > 4) {
        nvg_av1_dec *a = malloc(sizeof *a);
        if (!a) return NVG_VIDEO_E_NOMEM;
        nvg_av1_init(a);
        int rc = nvg_av1_parse_seq_obus(a, x + 4, n - 4, NULL, NULL);
        const nvg_av1_seq *sq = &a->seq;
        if (rc) { free(a); say(why, wl, "no sequence header in av1C"); return NVG_VIDEO_E_BAD_STREAM; }
        depth = sq->bit_depth; chroma = sq->mono ? 0 : chroma_of(sq->subx, sq->suby); std = sq->profile; fg = sq->film_grain_present; w = sq->max_w; h = sq->max_h;
        free(a);
    } else if (codec == NVG_VCODEC_VP9 && n >= 8) {
        const uint8_t *c = x[0] == 1 && n >= 12 ? x + 4 : x;      /* vpcC is a full box: version and flags first */
        std = c[0]; depth = c[2] >> 4; int cs = (c[2] >> 1) & 7; chroma = cs <= 1 ? 1 : cs == 2 ? 2 : 3;
    }
    if (chroma != 1 || depth > 10) { say(why, wl, "%d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", depth, chroma == 0 ? "monochrome" : chroma == 2 ? "4:2:2" : "4:4:4"); return NVG_VIDEO_E_UNSUPPORTED; }
    vprofile vp; vcaps c;
    fill_profile(&vp, codec, std, depth, chroma, fg);
    VkResult r = query_caps(v, codec, &vp, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%s, %d-bit): %d", codec_name(codec), depth, r); return NVG_VIDEO_E_UNSUPPORTED; }
    if (w > c.c.maxCodedExtent.width || h > c.c.maxCodedExtent.height) { say(why, wl, "%ux%u is larger than the hardware's %ux%u", w, h, c.c.maxCodedExtent.width, c.c.maxCodedExtent.height); return NVG_VIDEO_E_UNSUPPORTED; }
    if (c.c.maxDpbSlots < 9) { say(why, wl, "the hardware offers %u DPB slots, %s needs 9", c.c.maxDpbSlots, codec_name(codec)); return NVG_VIDEO_E_UNSUPPORTED; }
    return NVG_VIDEO_OK;
}

static pthread_mutex_t g_probe = PTHREAD_MUTEX_INITIALIZER;     /* the parameter-set structs below are too big for a stack: static, one probe at a time */

static int probe(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, nvg_vdec_traits *t, char *why, size_t wl)
{
    say(why, wl, "ok");
    if (codec == NVG_VCODEC_AV1 || codec == NVG_VCODEC_VP9) return probe_frame_codec(v, codec, x, n, why, wl);
    if (codec != NVG_VCODEC_H264 && codec != NVG_VCODEC_H265) { say(why, wl, "codec %d is not implemented in this build", codec); return NVG_VIDEO_E_UNSUPPORTED; }
    const nvg_video_codec_info *ci = &v->info.dec[codec_index(codec)];
    if (!ci->in_queue || !ci->probed) { say(why, wl, "the driver's decode queue does not offer this codec"); return NVG_VIDEO_E_UNSUPPORTED; }
    nvg_ps_list pl; nvg_nal list[64]; size_t cnt = 0; const nvg_nal *nl = NULL;
    if (annexb) { cnt = nvg_annexb_split(x, n, list, 64); if (cnt > 64) cnt = 64; nl = list; }
    else {
        int rc = codec == NVG_VCODEC_H264 ? nvg_avcc_parse(x, n, &pl) : nvg_hvcc_parse(x, n, &pl);
        if (rc) { say(why, wl, "malformed extradata"); return NVG_VIDEO_E_BAD_STREAM; }
        nl = pl.nals; cnt = pl.count;
    }
    int depth = 0, chroma = 0, std = 0, interlaced = 0; uint32_t w = 0, h = 0, dpb = 0;
    if (codec == NVG_VCODEC_H264) {
        static nvg_h264_sps s; int ok = 0;
        for (size_t i = 0; i < cnt; i++) if ((nl[i].data[0] & 31) == 7 && !nvg_h264_parse_sps(nl[i].data, nl[i].size, &s, NULL, NULL)) { ok = 1; break; }
        if (!ok) { say(why, wl, "no SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        if (s.unsupported) { say(why, wl, "lossless or separate-plane H.264 is not a hardware profile"); return NVG_VIDEO_E_UNSUPPORTED; }
        depth = vk_depth_of(s.std.bit_depth_luma_minus8); chroma = s.chroma_array_type == 0 ? 1 : s.chroma_array_type; std = h264_std_profile((int)s.std.profile_idc);
        w = s.width; h = s.height; dpb = (uint32_t)s.max_dpb_frames + 2; interlaced = !s.std.flags.frame_mbs_only_flag;
        t->monochrome = s.chroma_array_type == 0;
    } else {
        static nvg_hevc_ps ps; int ok = 0;
        memset(&ps, 0, sizeof ps);
        for (size_t i = 0; i < cnt; i++) if (((nl[i].data[0] >> 1) & 63) == 33 && nvg_hevc_parse_param_nal(&ps, nl[i].data, nl[i].size, NULL, NULL) >= -2) { ok = 1; }
        const nvg_hevc_sps *s = NULL;
        for (int i = 0; i < NVG_HEVC_MAX_SPS; i++) if (ps.sps[i].valid) { s = &ps.sps[i]; break; }
        if (!ok || !s) { say(why, wl, "no SPS"); return NVG_VIDEO_E_BAD_STREAM; }
        if (s->unsupported) { say(why, wl, "HEVC multilayer, 3D or screen-content extensions are not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
        depth = vk_depth_of(s->std.bit_depth_luma_minus8); chroma = s->chroma_array_type == 0 ? 1 : s->chroma_array_type; std = h265_std_profile((int)s->ptl.general_profile_idc);
        w = s->width; h = s->height; dpb = (uint32_t)s->dpb.max_dec_pic_buffering_minus1[s->std.sps_max_sub_layers_minus1] + 3;
        t->monochrome = s->chroma_array_type == 0;
    }
    t->bit_depth = depth; t->chroma = chroma; t->interlaced = interlaced;
    if (depth > 10) { say(why, wl, "%d-bit video is not decoded", depth); return NVG_VIDEO_E_UNSUPPORTED; }
    vprofile vp; vcaps c;
    fill_profile(&vp, codec, std, depth, chroma, interlaced);
    VkResult r = query_caps(v, codec, &vp, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%d-bit, chroma %d): %d", depth, chroma, r); return NVG_VIDEO_E_UNSUPPORTED; }
    if (w > c.c.maxCodedExtent.width || h > c.c.maxCodedExtent.height) { say(why, wl, "%ux%u is larger than the hardware's %ux%u", w, h, c.c.maxCodedExtent.width, c.c.maxCodedExtent.height); return NVG_VIDEO_E_UNSUPPORTED; }
    if (dpb > c.c.maxDpbSlots) { say(why, wl, "needs %u DPB slots, the hardware offers %u", dpb, c.c.maxDpbSlots); return NVG_VIDEO_E_UNSUPPORTED; }
    return NVG_VIDEO_OK;
}

int nvg_vdec_probe_traits(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, nvg_vdec_traits *t, char *why, size_t wl)
{
    nvg_vdec_traits none;
    if (!t) t = &none;
    memset(t, 0, sizeof *t);
    pthread_mutex_lock(&g_probe);
    int rc = probe(v, codec, x, n, annexb, t, why, wl);
    pthread_mutex_unlock(&g_probe);
    return rc;
}

int nvg_vdec_probe(nvg_video *v, int codec, const uint8_t *x, size_t n, int annexb, char *why, size_t wl)
{
    return nvg_vdec_probe_traits(v, codec, x, n, annexb, NULL, why, wl);
}

/* Builds the session now, from the extradata's parameter sets, instead of at the first picture. A device that cannot open one (no
 * free decoder, no memory, a size it refuses) then fails here, where the caller can still give the stream to another decoder
 * (K1 13-dic: VideoToolbox kept feeding pictures to a session that failed at each of them). Nothing to do for VP9, or without a
 * usable sequence header. */
int nvg_vdec_open_session(nvg_vdec *d, char *why, size_t wl)
{
    if (d->have_stream) return 0;
    if (d->codec == NVG_VCODEC_H264) {
        const nvg_h264_sps *sp = NULL;
        for (int i = 0; i < NVG_H264_MAX_PPS && !sp; i++)
            if (d->pps264[i].valid && d->sps264[d->pps264[i].std.seq_parameter_set_id].valid) sp = &d->sps264[d->pps264[i].std.seq_parameter_set_id];
        if (!sp || sp->unsupported) return 0;
        d->interlaced = !sp->std.flags.frame_mbs_only_flag;
        d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
        return ensure_session(d, sp->width, sp->height, vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                              h264_std_profile((int)sp->std.profile_idc), sp->max_dpb_frames, sp->num_reorder_frames, why, wl);
    }
    if (d->codec == NVG_VCODEC_H265) {
        const nvg_hevc_sps *sp = NULL;
        for (int i = 0; i < NVG_HEVC_MAX_PPS && !sp; i++)
            if (d->ps265.pps[i].valid && d->ps265.sps[d->ps265.pps[i].std.pps_seq_parameter_set_id].valid) sp = &d->ps265.sps[d->ps265.pps[i].std.pps_seq_parameter_set_id];
        if (!sp || sp->unsupported) return 0;
        d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
        int hi = sp->std.sps_max_sub_layers_minus1;
        return ensure_session(d, sp->width, sp->height, vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                              h265_std_profile((int)sp->ptl.general_profile_idc), sp->dpb.max_dec_pic_buffering_minus1[hi] + 1, sp->dpb.max_num_reorder_pics[hi], why, wl);
    }
    if (d->codec == NVG_VCODEC_AV1) {
        const nvg_av1_seq *sq = &d->av1.seq;
        if (!sq->valid || sq->mono || chroma_of(sq->subx, sq->suby) != 1 || sq->bit_depth > 10 || ((sq->op_idc >> 8) & 0xe)) return 0;
        return fc_ensure_session(d, sq->max_w, sq->max_h, sq->bit_depth, 1, sq->profile, sq->film_grain_present, why, wl);
    }
    return 0;
}
