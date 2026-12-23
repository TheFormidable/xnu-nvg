/* NVGVideo: Vulkan Video encode backend (H.264, HEVC, AV1). See nvg_video.h. Apache-2.0.
 * Written from the Vulkan Video and codec specifications. Nothing here has run on the RTX: the host tests check the call
 * sequence and the structures against a double of the driver (test_venc.c), not the bitstream the hardware produces. */
#define _GNU_SOURCE
#include "nvg_video_priv.h"
#include <stdlib.h>
#include <string.h>

#define NSLOT_MAX 9 /* up to 8 references and the picture being coded */
#define NO_REF 0xFF
#define GOP_MAX 30000u /* POC and frame_num stay inside 16 bits */

static int eidx(int codec)
{
    return codec == NVG_VCODEC_H264 ? 0 : codec == NVG_VCODEC_H265 ? 1 : 2;
}
static const char *ename(int codec)
{
    return codec == NVG_VCODEC_H264 ? "H.264" : codec == NVG_VCODEC_H265 ? "HEVC" : "AV1";
}
static uint32_t eop(int codec)
{
    return codec == NVG_VCODEC_H264   ? VK_VIDEO_CODEC_OPERATION_ENCODE_H264_BIT_KHR
           : codec == NVG_VCODEC_H265 ? VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR
                                      : VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR;
}
static uint32_t align_up(uint32_t x, uint32_t a)
{
    return a > 1 ? (x + a - 1) / a * a : x;
}

/* ------------------------------------------------------------------ profiles and capabilities */

typedef struct eprof {
    VkVideoProfileInfoKHR p;
    VkVideoEncodeUsageInfoKHR usage;
    union {
        VkVideoEncodeH264ProfileInfoKHR h264;
        VkVideoEncodeH265ProfileInfoKHR h265;
        VkVideoEncodeAV1ProfileInfoKHR av1;
    } c;
    VkVideoProfileListInfoKHR list;
} eprof;

typedef struct ecaps {
    VkVideoCapabilitiesKHR c;
    VkVideoEncodeCapabilitiesKHR ec;
    union {
        VkVideoEncodeH264CapabilitiesKHR h264;
        VkVideoEncodeH265CapabilitiesKHR h265;
        VkVideoEncodeAV1CapabilitiesKHR av1;
    } x;
} ecaps;

static void fill_eprofile(eprof *ep, int codec, int depth)
{
    memset(ep, 0, sizeof *ep);
    ep->p.sType = VK_STRUCTURE_TYPE_VIDEO_PROFILE_INFO_KHR;
    ep->p.chromaSubsampling = VK_VIDEO_CHROMA_SUBSAMPLING_420_BIT_KHR;
    ep->p.lumaBitDepth = ep->p.chromaBitDepth =
        depth == 8 ? VK_VIDEO_COMPONENT_BIT_DEPTH_8_BIT_KHR : VK_VIDEO_COMPONENT_BIT_DEPTH_10_BIT_KHR;
    ep->p.videoCodecOperation = (VkVideoCodecOperationFlagBitsKHR)eop(codec);
    ep->usage.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_USAGE_INFO_KHR; /* hints left at DEFAULT */
    switch (codec) {
    case NVG_VCODEC_H264:
        ep->c.h264.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_PROFILE_INFO_KHR;
        ep->c.h264.stdProfileIdc = STD_VIDEO_H264_PROFILE_IDC_HIGH;
        ep->usage.pNext = &ep->c.h264;
        break;
    case NVG_VCODEC_H265:
        ep->c.h265.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_PROFILE_INFO_KHR;
        ep->c.h265.stdProfileIdc = depth == 8 ? STD_VIDEO_H265_PROFILE_IDC_MAIN : STD_VIDEO_H265_PROFILE_IDC_MAIN_10;
        ep->usage.pNext = &ep->c.h265;
        break;
    default:
        ep->c.av1.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_PROFILE_INFO_KHR;
        ep->c.av1.stdProfile = STD_VIDEO_AV1_PROFILE_MAIN;
        ep->usage.pNext = &ep->c.av1;
        break;
    }
    ep->p.pNext = &ep->usage;
    ep->list.sType = VK_STRUCTURE_TYPE_VIDEO_PROFILE_LIST_INFO_KHR;
    ep->list.profileCount = 1;
    ep->list.pProfiles = &ep->p;
}

static VkResult query_ecaps(nvg_video *v, int codec, eprof *ep, ecaps *c)
{
    memset(c, 0, sizeof *c);
    c->c.sType = VK_STRUCTURE_TYPE_VIDEO_CAPABILITIES_KHR;
    c->ec.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_CAPABILITIES_KHR;
    c->c.pNext = &c->ec;
    switch (codec) {
    case NVG_VCODEC_H264:
        c->x.h264.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_CAPABILITIES_KHR;
        c->ec.pNext = &c->x.h264;
        break;
    case NVG_VCODEC_H265:
        c->x.h265.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_CAPABILITIES_KHR;
        c->ec.pNext = &c->x.h265;
        break;
    default:
        c->x.av1.sType = VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_CAPABILITIES_KHR;
        c->ec.pNext = &c->x.av1;
        break;
    }
    return v->vk.GetPhysicalDeviceVideoCapabilitiesKHR(v->phys, &ep->p, &c->c);
}

static void caps_to_info(int codec, const ecaps *c, nvg_video_enc_info *ci)
{
    ci->min_width = c->c.minCodedExtent.width;
    ci->min_height = c->c.minCodedExtent.height;
    ci->max_width = c->c.maxCodedExtent.width;
    ci->max_height = c->c.maxCodedExtent.height;
    ci->max_dpb_slots = c->c.maxDpbSlots;
    ci->max_active_refs = c->c.maxActiveReferencePictures;
    ci->bitstream_offset_align = (uint32_t)c->c.minBitstreamBufferOffsetAlignment;
    ci->bitstream_size_align = (uint32_t)c->c.minBitstreamBufferSizeAlignment;
    ci->rate_control_modes = c->ec.rateControlModes;
    ci->feedback_flags = c->ec.supportedEncodeFeedbackFlags;
    ci->std_header_version = c->c.stdHeaderVersion.specVersion;
    switch (codec) {
    case NVG_VCODEC_H264:
        ci->max_p_refs = c->x.h264.maxPPictureL0ReferenceCount;
        ci->min_qp = c->x.h264.minQp;
        ci->max_qp = c->x.h264.maxQp;
        break;
    case NVG_VCODEC_H265:
        ci->max_p_refs = c->x.h265.maxPPictureL0ReferenceCount;
        ci->min_qp = c->x.h265.minQp;
        ci->max_qp = c->x.h265.maxQp;
        break;
    default:
        ci->max_p_refs = c->x.av1.maxSingleReferenceCount;
        ci->min_qp = (int32_t)c->x.av1.minQIndex;
        ci->max_qp = (int32_t)c->x.av1.maxQIndex;
        break;
    }
}

void nvg_venc_probe(nvg_video *v)
{
    static const int codecs[3] = {NVG_VCODEC_H264, NVG_VCODEC_H265, NVG_VCODEC_AV1};
    for (int k = 0; k < 3; k++) {
        nvg_video_enc_info *ci = &v->info.enc[k];
        ci->codec = codecs[k];
        ci->in_queue = (v->info.encode_ops & eop(codecs[k])) != 0;
        ci->implemented = 1;
        if (!ci->in_queue)
            continue;
        for (int depth = 8; depth <= 10; depth += 2) {
            if (codecs[k] == NVG_VCODEC_H264 && depth == 10)
                continue; /* NVENC's H.264 is 8-bit; the profile enum has no High 10 */
            eprof ep;
            ecaps c;
            fill_eprofile(&ep, codecs[k], depth);
            if (query_ecaps(v, codecs[k], &ep, &c) != VK_SUCCESS)
                continue;
            ci->formats |= 1u << (depth == 10);
            if (!ci->probed) {
                ci->probed = 1;
                caps_to_info(codecs[k], &c, ci);
            }
        }
    }
}

/* ------------------------------------------------------------------ buffers */

typedef struct ebuf {
    VkBuffer b;
    VkDeviceMemory m;
    void *p;
    size_t size;
    int coherent;
} ebuf;

static void ebuf_free(nvg_video *v, ebuf *b)
{
    if (b->p)
        v->vk.UnmapMemory(v->dev, b->m);
    if (b->b)
        v->vk.DestroyBuffer(v->dev, b->b, NULL);
    if (b->m)
        v->vk.FreeMemory(v->dev, b->m, NULL);
    memset(b, 0, sizeof *b);
}

static int ebuf_new(
    nvg_video *v, ebuf *b, size_t size, VkBufferUsageFlags usage, const void *pnext, int cached, char *why, size_t wl)
{
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, pnext, 0, size, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL};
    VkResult r = v->vk.CreateBuffer(v->dev, &bi, NULL, &b->b);
    if (r) {
        say(why, wl, "vkCreateBuffer: %d", r);
        b->b = VK_NULL_HANDLE;
        return NVG_VIDEO_E_DEVICE;
    }
    VkMemoryRequirements mr;
    v->vk.GetBufferMemoryRequirements(v->dev, b->b, &mr);
    int mt =
        cached ? find_mem(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 0) : -1;
    b->coherent = 0;
    if (mt >= 0)
        b->coherent = (v->mem.memoryTypes[mt].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    if (mt < 0) {
        mt = find_mem(v, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
        b->coherent = 1;
    }
    if (mt < 0) {
        say(why, wl, "no host-visible memory type for a %zu byte buffer", size);
        ebuf_free(v, b);
        return NVG_VIDEO_E_DEVICE;
    }
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)mt};
    if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &b->m))) {
        say(why, wl, "vkAllocateMemory: %d", r);
        b->m = VK_NULL_HANDLE;
        ebuf_free(v, b);
        return NVG_VIDEO_E_NOMEM;
    }
    if ((r = v->vk.BindBufferMemory(v->dev, b->b, b->m, 0)) || (r = v->vk.MapMemory(v->dev, b->m, 0, VK_WHOLE_SIZE, 0, &b->p))) {
        say(why, wl, "bind/map buffer: %d", r);
        b->p = NULL;
        ebuf_free(v, b);
        return NVG_VIDEO_E_DEVICE;
    }
    b->size = size;
    return 0;
}

/* ------------------------------------------------------------------ encoder */

typedef struct eslot {
    int used;
    int32_t poc;        /* H.264/HEVC POC, AV1 order hint (full counter) */
    uint32_t frame_num; /* H.264 */
    int type;           /* 0 IDR/key, 1 P */
} eslot;

struct nvg_venc {
    nvg_video *v;
    nvg_venc_config cfg;
    int ci;
    uint32_t cw, ch, nslots, nrefs_max;
    eprof prof;
    uint32_t off_align, size_align;
    uint32_t level; /* the Std level enum value of the codec */
    uint32_t sb64;  /* AV1: 1 when 64x64 superblocks */
    VkVideoSessionKHR session;
    VkDeviceMemory *sess_mem;
    uint32_t nsess_mem;
    VkVideoSessionParametersKHR params;
    VkImage dpb_img, src_img;
    VkDeviceMemory dpb_mem, src_mem;
    VkImageView dpb_view, src_view;
    VkFormat format;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkQueryPool qp;
    ebuf bs, stage;
    int need_reset;
    uint8_t *hdr;
    size_t hdr_n;
    uint8_t *out;
    size_t out_cap;
    /* GOP */
    uint32_t idr_period, since_idr, idr_pic_id;
    uint64_t frames;
    eslot slot[NSLOT_MAX];
    int refs[NSLOT_MAX];
    int nrefs;             /* active references, newest first */
    int ref_names;         /* AV1: how many reference names are used */
    uint32_t av1_names[7]; /* AV1: the reference names the driver allows for a single reference */
};

static void venc_teardown(nvg_venc *e)
{
    nvg_video *v = e->v;
    if (v->dev && !v->lost) { /* lost: leaked on purpose, the GPU may still use them */
        v->vk.QueueWaitIdle(v->equeue);
        if (e->params)
            v->vk.DestroyVideoSessionParametersKHR(v->dev, e->params, NULL);
        if (e->session)
            v->vk.DestroyVideoSessionKHR(v->dev, e->session, NULL);
        for (uint32_t i = 0; i < e->nsess_mem; i++)
            v->vk.FreeMemory(v->dev, e->sess_mem[i], NULL);
        if (e->dpb_view)
            v->vk.DestroyImageView(v->dev, e->dpb_view, NULL);
        if (e->src_view)
            v->vk.DestroyImageView(v->dev, e->src_view, NULL);
        if (e->dpb_img)
            v->vk.DestroyImage(v->dev, e->dpb_img, NULL);
        if (e->src_img)
            v->vk.DestroyImage(v->dev, e->src_img, NULL);
        if (e->dpb_mem)
            v->vk.FreeMemory(v->dev, e->dpb_mem, NULL);
        if (e->src_mem)
            v->vk.FreeMemory(v->dev, e->src_mem, NULL);
        if (e->qp)
            v->vk.DestroyQueryPool(v->dev, e->qp, NULL);
        if (e->fence)
            v->vk.DestroyFence(v->dev, e->fence, NULL);
        if (e->pool)
            v->vk.DestroyCommandPool(v->dev, e->pool, NULL);
        ebuf_free(v, &e->bs);
        ebuf_free(v, &e->stage);
    }
    free(e->sess_mem);
    free(e->hdr);
    free(e->out);
}

void nvg_venc_destroy(nvg_venc *e)
{
    if (!e)
        return;
    venc_teardown(e);
    free(e);
}

/* H.264 level table: Std enum value, MaxMBPS, MaxFS (macroblocks), MaxDpbMbs */
static const struct {
    uint32_t idc;
    uint32_t mbps, fs, dpb;
} h264_levels[] = {
    {STD_VIDEO_H264_LEVEL_IDC_1_0, 1485, 99, 396},
    {STD_VIDEO_H264_LEVEL_IDC_1_1, 3000, 396, 900},
    {STD_VIDEO_H264_LEVEL_IDC_1_2, 6000, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_1_3, 11880, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_2_0, 11880, 396, 2376},
    {STD_VIDEO_H264_LEVEL_IDC_2_1, 19800, 792, 4752},
    {STD_VIDEO_H264_LEVEL_IDC_2_2, 20250, 1620, 8100},
    {STD_VIDEO_H264_LEVEL_IDC_3_0, 40500, 1620, 8100},
    {STD_VIDEO_H264_LEVEL_IDC_3_1, 108000, 3600, 18000},
    {STD_VIDEO_H264_LEVEL_IDC_3_2, 216000, 5120, 20480},
    {STD_VIDEO_H264_LEVEL_IDC_4_0, 245760, 8192, 32768},
    {STD_VIDEO_H264_LEVEL_IDC_4_1, 245760, 8192, 32768},
    {STD_VIDEO_H264_LEVEL_IDC_4_2, 522240, 8704, 34816},
    {STD_VIDEO_H264_LEVEL_IDC_5_0, 589824, 22080, 110400},
    {STD_VIDEO_H264_LEVEL_IDC_5_1, 983040, 36864, 184320},
    {STD_VIDEO_H264_LEVEL_IDC_5_2, 2073600, 36864, 184320},
    {STD_VIDEO_H264_LEVEL_IDC_6_0, 4177920, 139264, 696320},
    {STD_VIDEO_H264_LEVEL_IDC_6_1, 8355840, 139264, 696320},
    {STD_VIDEO_H264_LEVEL_IDC_6_2, 16711680, 139264, 696320},
};
/* HEVC (Main tier): Std enum value, MaxLumaPs, MaxLumaSr */
static const struct {
    uint32_t idc;
    uint64_t ps, sr;
} h265_levels[] = {
    {STD_VIDEO_H265_LEVEL_IDC_1_0, 36864, 552960},
    {STD_VIDEO_H265_LEVEL_IDC_2_0, 122880, 3686400},
    {STD_VIDEO_H265_LEVEL_IDC_2_1, 245760, 7372800},
    {STD_VIDEO_H265_LEVEL_IDC_3_0, 552960, 16588800},
    {STD_VIDEO_H265_LEVEL_IDC_3_1, 983040, 33177600},
    {STD_VIDEO_H265_LEVEL_IDC_4_0, 2228224, 66846720},
    {STD_VIDEO_H265_LEVEL_IDC_4_1, 2228224, 133693440},
    {STD_VIDEO_H265_LEVEL_IDC_5_0, 8912896, 267386880},
    {STD_VIDEO_H265_LEVEL_IDC_5_1, 8912896, 534773760},
    {STD_VIDEO_H265_LEVEL_IDC_5_2, 8912896, 1069547520},
    {STD_VIDEO_H265_LEVEL_IDC_6_0, 35651584, 1069547520},
    {STD_VIDEO_H265_LEVEL_IDC_6_1, 35651584, 2139095040},
    {STD_VIDEO_H265_LEVEL_IDC_6_2, 35651584, 4278190080ull},
};
/* AV1: Std enum value, MaxPicSize, MaxDisplayRate (the levels with a 2-in-4 pattern: 2.0, 2.1, 3.0, 3.1, 4.0, 4.1, 5.0 ... 6.3)
 */
static const struct {
    uint32_t idc;
    uint64_t ps, sr;
} av1_levels[] = {
    {STD_VIDEO_AV1_LEVEL_2_0, 147456, 4379648},
    {STD_VIDEO_AV1_LEVEL_2_1, 278784, 8359936},
    {STD_VIDEO_AV1_LEVEL_3_0, 665856, 19975680},
    {STD_VIDEO_AV1_LEVEL_3_1, 1065024, 31950720},
    {STD_VIDEO_AV1_LEVEL_4_0, 2359296, 70778880},
    {STD_VIDEO_AV1_LEVEL_4_1, 2359296, 141557760},
    {STD_VIDEO_AV1_LEVEL_5_0, 8912896, 267386880},
    {STD_VIDEO_AV1_LEVEL_5_1, 8912896, 534773760},
    {STD_VIDEO_AV1_LEVEL_5_2, 8912896, 1069547520},
    {STD_VIDEO_AV1_LEVEL_5_3, 8912896, 1069547520},
    {STD_VIDEO_AV1_LEVEL_6_0, 35651584, 1069547520},
    {STD_VIDEO_AV1_LEVEL_6_1, 35651584, 2139095040},
    {STD_VIDEO_AV1_LEVEL_6_2, 35651584, 4278190080ull},
    {STD_VIDEO_AV1_LEVEL_6_3, 35651584, 4278190080ull},
};

static int pick_level(nvg_venc *e, uint32_t max_idc, int has_max, char *why, size_t wl)
{
    uint64_t px = (uint64_t)e->cw * e->ch;
    double fps = (double)e->cfg.fps_num / (double)e->cfg.fps_den;
    if (e->cfg.codec == NVG_VCODEC_H264) {
        uint32_t mbs = (e->cw / 16) * (e->ch / 16);
        for (size_t i = 0; i < sizeof h264_levels / sizeof *h264_levels; i++)
            if (mbs <= h264_levels[i].fs && mbs * fps <= h264_levels[i].mbps &&
                h264_levels[i].dpb / mbs >= (uint32_t)e->cfg.num_refs) {
                if (has_max && h264_levels[i].idc > max_idc)
                    break;
                e->level = h264_levels[i].idc;
                return 0;
            }
    } else if (e->cfg.codec == NVG_VCODEC_H265) {
        for (size_t i = 0; i < sizeof h265_levels / sizeof *h265_levels; i++)
            if (px <= h265_levels[i].ps && (double)px * fps <= (double)h265_levels[i].sr) {
                if (has_max && h265_levels[i].idc > max_idc)
                    break;
                e->level = h265_levels[i].idc;
                return 0;
            }
    } else {
        for (size_t i = 0; i < sizeof av1_levels / sizeof *av1_levels; i++)
            if (px <= av1_levels[i].ps && (double)px * fps <= (double)av1_levels[i].sr) {
                if (has_max && av1_levels[i].idc > max_idc)
                    break;
                e->level = av1_levels[i].idc;
                return 0;
            }
    }
    say(why, wl, "no %s level covers %ux%u at %.2f fps within the hardware's maximum level", ename(e->cfg.codec), e->cw, e->ch,
        fps);
    return NVG_VIDEO_E_UNSUPPORTED;
}

/* ------------------------------------------------------------------ parameter sets */

static int make_params(nvg_venc *e, char *why, size_t wl)
{
    nvg_video *v = e->v;
    const nvg_venc_config *c = &e->cfg;
    VkVideoSessionParametersCreateInfoKHR pc = {
        VK_STRUCTURE_TYPE_VIDEO_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 0, VK_NULL_HANDLE, e->session};
    VkResult r;
    uint32_t cropr = (e->cw - c->width) / 2, cropb = (e->ch - c->height) / 2;
    if (c->codec == NVG_VCODEC_H264) {
        StdVideoH264SpsVuiFlags vf;
        memset(&vf, 0, sizeof vf);
        StdVideoH264SequenceParameterSetVui vui;
        memset(&vui, 0, sizeof vui);
        vui.flags.timing_info_present_flag = 1;
        vui.flags.fixed_frame_rate_flag = 1;
        vui.num_units_in_tick = c->fps_den;
        vui.time_scale = c->fps_num * 2; /* H.264 counts field periods */
        StdVideoH264SequenceParameterSet sps;
        memset(&sps, 0, sizeof sps);
        sps.flags.direct_8x8_inference_flag = 1;
        sps.flags.frame_mbs_only_flag = 1;
        sps.flags.frame_cropping_flag = (cropr || cropb);
        sps.flags.vui_parameters_present_flag = 1;
        sps.profile_idc = c->h264_main ? STD_VIDEO_H264_PROFILE_IDC_MAIN : STD_VIDEO_H264_PROFILE_IDC_HIGH;
        sps.level_idc = (StdVideoH264LevelIdc)e->level;
        sps.chroma_format_idc = STD_VIDEO_H264_CHROMA_FORMAT_IDC_420;
        sps.log2_max_frame_num_minus4 = 12;
        sps.pic_order_cnt_type = STD_VIDEO_H264_POC_TYPE_0;
        sps.log2_max_pic_order_cnt_lsb_minus4 = 12;
        sps.max_num_ref_frames = (uint8_t)c->num_refs;
        sps.pic_width_in_mbs_minus1 = e->cw / 16 - 1;
        sps.pic_height_in_map_units_minus1 = e->ch / 16 - 1;
        sps.frame_crop_right_offset = cropr;
        sps.frame_crop_bottom_offset = cropb;
        sps.pSequenceParameterSetVui = &vui;
        StdVideoH264PictureParameterSet pps;
        memset(&pps, 0, sizeof pps);
        pps.flags.transform_8x8_mode_flag = !c->h264_main; /* Main has no 8x8 transform */
        pps.flags.deblocking_filter_control_present_flag = 1;
        pps.flags.entropy_coding_mode_flag = 1;
        pps.pic_init_qp_minus26 = (int8_t)(c->qp - 26);
        VkVideoEncodeH264SessionParametersAddInfoKHR add = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, 1, &sps, 1, &pps};
        VkVideoEncodeH264SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 1, 1, &add};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    } else if (c->codec == NVG_VCODEC_H265) {
        StdVideoH265ProfileTierLevel ptl;
        memset(&ptl, 0, sizeof ptl);
        ptl.flags.general_progressive_source_flag = 1;
        ptl.flags.general_frame_only_constraint_flag = 1;
        ptl.flags.general_non_packed_constraint_flag = 1;
        ptl.general_profile_idc = c->bit_depth == 8 ? STD_VIDEO_H265_PROFILE_IDC_MAIN : STD_VIDEO_H265_PROFILE_IDC_MAIN_10;
        ptl.general_level_idc = (StdVideoH265LevelIdc)e->level;
        StdVideoH265DecPicBufMgr dpbm;
        memset(&dpbm, 0, sizeof dpbm);
        dpbm.max_dec_pic_buffering_minus1[0] = (uint8_t)c->num_refs;
        StdVideoH265VideoParameterSet vps;
        memset(&vps, 0, sizeof vps);
        vps.flags.vps_temporal_id_nesting_flag = 1;
        vps.flags.vps_sub_layer_ordering_info_present_flag = 1;
        vps.flags.vps_timing_info_present_flag = 1;
        vps.vps_num_units_in_tick = c->fps_den;
        vps.vps_time_scale = c->fps_num;
        vps.pDecPicBufMgr = &dpbm;
        vps.pProfileTierLevel = &ptl;
        uint32_t ctb_log2 = 4; /* chosen below from the driver's sizes */
        {
            ecaps cc;
            if (query_ecaps(v, c->codec, &e->prof, &cc) == VK_SUCCESS) {
                uint32_t m = cc.x.h265.ctbSizes;
                ctb_log2 = (m & VK_VIDEO_ENCODE_H265_CTB_SIZE_64_BIT_KHR)   ? 6
                           : (m & VK_VIDEO_ENCODE_H265_CTB_SIZE_32_BIT_KHR) ? 5
                                                                            : 4;
            }
        }
        StdVideoH265SequenceParameterSetVui vui;
        memset(&vui, 0, sizeof vui);
        vui.flags.vui_timing_info_present_flag = 1;
        vui.vui_num_units_in_tick = c->fps_den;
        vui.vui_time_scale = c->fps_num;
        StdVideoH265SequenceParameterSet sps;
        memset(&sps, 0, sizeof sps);
        sps.flags.sps_temporal_id_nesting_flag = 1;
        sps.flags.sps_sub_layer_ordering_info_present_flag = 1;
        sps.flags.conformance_window_flag = (cropr || cropb);
        sps.flags.sample_adaptive_offset_enabled_flag = 1;
        sps.flags.strong_intra_smoothing_enabled_flag = 1;
        sps.flags.vui_parameters_present_flag = 1;
        sps.chroma_format_idc = STD_VIDEO_H265_CHROMA_FORMAT_IDC_420;
        sps.pic_width_in_luma_samples = e->cw;
        sps.pic_height_in_luma_samples = e->ch;
        sps.bit_depth_luma_minus8 = sps.bit_depth_chroma_minus8 = (uint8_t)(c->bit_depth - 8);
        sps.log2_max_pic_order_cnt_lsb_minus4 = 12;
        sps.log2_min_luma_coding_block_size_minus3 = 0;
        sps.log2_diff_max_min_luma_coding_block_size = (uint8_t)(ctb_log2 - 3);
        sps.log2_min_luma_transform_block_size_minus2 = 0;
        sps.log2_diff_max_min_luma_transform_block_size = (uint8_t)((ctb_log2 > 5 ? 5 : ctb_log2) - 2);
        /* the whole range, log2(CTB) - log2(smallest transform): NVENC codes the transform tree as if it were that, whatever the
         * SPS says, so with 2 every P picture of a 32x32 CTB stream decoded wrong (RTX 5050, 620.70.06) */
        sps.max_transform_hierarchy_depth_inter = sps.max_transform_hierarchy_depth_intra = (uint8_t)(ctb_log2 - 2);
        sps.conf_win_right_offset = cropr;
        sps.conf_win_bottom_offset = cropb;
        sps.pProfileTierLevel = &ptl;
        sps.pDecPicBufMgr = &dpbm;
        sps.pSequenceParameterSetVui = &vui;
        StdVideoH265PictureParameterSet pps;
        memset(&pps, 0, sizeof pps);
        pps.flags.transform_skip_enabled_flag = 1;
        pps.flags.cu_qp_delta_enabled_flag = c->rate_control != 0;
        pps.flags.pps_loop_filter_across_slices_enabled_flag = 1;
        pps.init_qp_minus26 = (int8_t)(c->qp - 26);
        VkVideoEncodeH265SessionParametersAddInfoKHR add = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_ADD_INFO_KHR, NULL, 1, &vps, 1, &sps, 1, &pps};
        VkVideoEncodeH265SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, 1, 1, 1, &add};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    } else {
        StdVideoAV1ColorConfig cc;
        memset(&cc, 0, sizeof cc);
        cc.BitDepth = (uint8_t)c->bit_depth;
        cc.subsampling_x = cc.subsampling_y = 1;
        cc.color_primaries = STD_VIDEO_AV1_COLOR_PRIMARIES_UNSPECIFIED;
        cc.transfer_characteristics = STD_VIDEO_AV1_TRANSFER_CHARACTERISTICS_UNSPECIFIED;
        cc.matrix_coefficients = STD_VIDEO_AV1_MATRIX_COEFFICIENTS_UNSPECIFIED;
        StdVideoAV1TimingInfo ti;
        memset(&ti, 0, sizeof ti);
        ti.flags.equal_picture_interval = 1;
        ti.num_units_in_display_tick = c->fps_den;
        ti.time_scale = c->fps_num;
        StdVideoAV1SequenceHeader sh;
        memset(&sh, 0, sizeof sh);
        sh.flags.use_128x128_superblock = !e->sb64;
        sh.flags.enable_intra_edge_filter = 1;
        sh.flags.enable_order_hint = 1;
        sh.flags.enable_cdef = 1;
        sh.flags.timing_info_present_flag = 1;
        sh.seq_profile = STD_VIDEO_AV1_PROFILE_MAIN;
        sh.frame_width_bits_minus_1 = 15;
        sh.frame_height_bits_minus_1 = 15;
        sh.max_frame_width_minus_1 = (uint16_t)(e->cw - 1);
        sh.max_frame_height_minus_1 = (uint16_t)(e->ch - 1);
        sh.order_hint_bits_minus_1 = 7;
        sh.seq_force_integer_mv = STD_VIDEO_AV1_SELECT_INTEGER_MV;
        sh.seq_force_screen_content_tools = STD_VIDEO_AV1_SELECT_SCREEN_CONTENT_TOOLS;
        sh.pColorConfig = &cc;
        sh.pTimingInfo = &ti;
        StdVideoEncodeAV1OperatingPointInfo op;
        memset(&op, 0, sizeof op);
        op.seq_level_idx = (uint8_t)e->level;
        VkVideoEncodeAV1SessionParametersCreateInfoKHR ci = {
            VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_SESSION_PARAMETERS_CREATE_INFO_KHR, NULL, &sh, NULL, 1, &op};
        pc.pNext = &ci;
        r = v->vk.CreateVideoSessionParametersKHR(v->dev, &pc, NULL, &e->params);
    }
    if (r) {
        say(why, wl, "vkCreateVideoSessionParametersKHR: %d", r);
        e->params = VK_NULL_HANDLE;
        return NVG_VIDEO_E_DEVICE;
    }
    return 0;
}

/* The parameter sets as the driver encoded them. */
static int get_headers(nvg_venc *e, char *why, size_t wl)
{
    nvg_video *v = e->v;
    if (!v->vk.GetEncodedVideoSessionParametersKHR) {
        say(why, wl, "the driver lacks vkGetEncodedVideoSessionParametersKHR");
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    VkVideoEncodeH264SessionParametersGetInfoKHR g264 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_PARAMETERS_GET_INFO_KHR, NULL, VK_TRUE, VK_TRUE, 0, 0};
    VkVideoEncodeH265SessionParametersGetInfoKHR g265 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_PARAMETERS_GET_INFO_KHR, NULL, VK_TRUE, VK_TRUE, VK_TRUE, 0, 0, 0};
    const void *pn = e->cfg.codec == NVG_VCODEC_H264   ? (const void *)&g264
                     : e->cfg.codec == NVG_VCODEC_H265 ? (const void *)&g265
                                                       : NULL;
    VkVideoEncodeSessionParametersGetInfoKHR gi = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_GET_INFO_KHR, pn, e->params};
    VkVideoEncodeSessionParametersFeedbackInfoKHR fb = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_SESSION_PARAMETERS_FEEDBACK_INFO_KHR};
    size_t n = 0;
    VkResult r = v->vk.GetEncodedVideoSessionParametersKHR(v->dev, &gi, &fb, &n, NULL);
    if (r || n == 0) {
        say(why, wl, "vkGetEncodedVideoSessionParametersKHR (size): %d, %zu bytes", r, n);
        return NVG_VIDEO_E_DEVICE;
    }
    e->hdr = malloc(n);
    if (!e->hdr)
        return NVG_VIDEO_E_NOMEM;
    if ((r = v->vk.GetEncodedVideoSessionParametersKHR(v->dev, &gi, &fb, &n, e->hdr))) {
        say(why, wl, "vkGetEncodedVideoSessionParametersKHR: %d", r);
        return NVG_VIDEO_E_DEVICE;
    }
    e->hdr_n = n;
    return 0;
}

/* ------------------------------------------------------------------ create */

int nvg_venc_create(nvg_video *v, const nvg_venc_config *cfg, nvg_venc **out, char *why, size_t wl)
{
    say(why, wl, "ok");
    *out = NULL;
    if (!v->enc_ok) {
        say(why, wl, "the driver exposes no video encode queue");
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    int codec = cfg->codec;
    if (codec != NVG_VCODEC_H264 && codec != NVG_VCODEC_H265 && codec != NVG_VCODEC_AV1) {
        say(why, wl, "encoding codec %d is not implemented", codec);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    const nvg_video_enc_info *ci = &v->info.enc[eidx(codec)];
    if (!ci->in_queue || !ci->probed) {
        say(why, wl, "the driver's encode queue does not offer %s", ename(codec));
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (cfg->bit_depth != 8 && cfg->bit_depth != 10) {
        say(why, wl, "bit depth %d: only 8 and 10 are encoded", cfg->bit_depth);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (!(ci->formats & (1u << (cfg->bit_depth == 10)))) {
        say(why, wl, "the hardware does not encode %s at %d bits", ename(codec), cfg->bit_depth);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (cfg->width < 16 || cfg->height < 16 || (cfg->width & 1) || (cfg->height & 1)) {
        say(why, wl, "size %ux%u: even sizes of 16 or more are needed", cfg->width, cfg->height);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (cfg->rate_control < 0 || cfg->rate_control > 2) {
        say(why, wl, "bad rate control mode %d", cfg->rate_control);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    nvg_venc *e = calloc(1, sizeof *e);
    if (!e) {
        say(why, wl, "out of memory");
        return NVG_VIDEO_E_NOMEM;
    }
    e->v = v;
    e->cfg = *cfg;
    e->ci = eidx(codec);
    nvg_venc_config *c = &e->cfg;
    if (!c->fps_num || !c->fps_den) {
        c->fps_num = 30;
        c->fps_den = 1;
    }
    if (c->num_refs < 1)
        c->num_refs = 1;
    int rc = NVG_VIDEO_E_UNSUPPORTED;
    uint32_t want_mode = c->rate_control == 0   ? VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR
                         : c->rate_control == 1 ? VK_VIDEO_ENCODE_RATE_CONTROL_MODE_CBR_BIT_KHR
                                                : VK_VIDEO_ENCODE_RATE_CONTROL_MODE_VBR_BIT_KHR;
    if (!(ci->rate_control_modes & want_mode)) {
        say(why, wl, "the driver does not list rate control mode %s for %s (modes 0x%x)",
            c->rate_control == 0   ? "constant QP"
            : c->rate_control == 1 ? "CBR"
                                   : "VBR",
            ename(codec), ci->rate_control_modes);
        goto fail;
    }
    if (c->rate_control && !c->bitrate) {
        say(why, wl, "CBR/VBR needs a bitrate");
        goto fail;
    }
    if (c->rate_control == 1)
        c->max_bitrate = c->bitrate;
    else if (c->rate_control == 2 && c->max_bitrate < c->bitrate)
        c->max_bitrate = c->bitrate * 2;
    if (c->qp == 0)
        c->qp = codec == NVG_VCODEC_AV1 ? 128 : 26;
    if (c->qp < ci->min_qp || c->qp > ci->max_qp) {
        say(why, wl, "QP %d outside the hardware's %d..%d", c->qp, ci->min_qp, ci->max_qp);
        goto fail;
    }
    uint32_t maxrefs = codec == NVG_VCODEC_AV1 ? 7 : 8;
    if (c->num_refs > (int)maxrefs || (uint32_t)c->num_refs > ci->max_p_refs || (uint32_t)c->num_refs > ci->max_active_refs ||
        (uint32_t)c->num_refs + 1 > ci->max_dpb_slots) {
        say(why, wl, "%d references: the hardware allows %u per predicted picture, %u active, %u DPB slots", c->num_refs,
            ci->max_p_refs, ci->max_active_refs, ci->max_dpb_slots);
        goto fail;
    }
    e->nslots = (uint32_t)c->num_refs + 1;
    e->idr_period = c->idr_period && c->idr_period < GOP_MAX ? c->idr_period : GOP_MAX;
    /* capabilities again for sizes, granularities and the codec-specific details */
    e->prof = (eprof){0};
    fill_eprofile(&e->prof, codec, c->bit_depth);
    if (codec == NVG_VCODEC_H264 && c->h264_main)
        e->prof.c.h264.stdProfileIdc = STD_VIDEO_H264_PROFILE_IDC_MAIN;
    ecaps cp;
    VkResult r = query_ecaps(v, codec, &e->prof, &cp);
    if (r) {
        say(why, wl, "the hardware does not encode this profile (%s, %d-bit): %d", ename(codec), c->bit_depth, r);
        goto fail;
    }
    uint32_t calign =
        codec == NVG_VCODEC_AV1 ? (cp.x.av1.codedPictureAlignment.width ? cp.x.av1.codedPictureAlignment.width : 8) : 16;
    uint32_t calignh =
        codec == NVG_VCODEC_AV1 ? (cp.x.av1.codedPictureAlignment.height ? cp.x.av1.codedPictureAlignment.height : 8) : 16;
    e->cw = align_up(align_up(c->width, calign), cp.c.pictureAccessGranularity.width ? cp.c.pictureAccessGranularity.width : 1);
    e->ch =
        align_up(align_up(c->height, calignh), cp.c.pictureAccessGranularity.height ? cp.c.pictureAccessGranularity.height : 1);
    e->cw = align_up(e->cw, cp.ec.encodeInputPictureGranularity.width ? cp.ec.encodeInputPictureGranularity.width : 1);
    e->ch = align_up(e->ch, cp.ec.encodeInputPictureGranularity.height ? cp.ec.encodeInputPictureGranularity.height : 1);
    if (e->cw > cp.c.maxCodedExtent.width || e->ch > cp.c.maxCodedExtent.height || e->cw < cp.c.minCodedExtent.width ||
        e->ch < cp.c.minCodedExtent.height) {
        say(why, wl, "coded size %ux%u outside the hardware's %ux%u..%ux%u", e->cw, e->ch, cp.c.minCodedExtent.width,
            cp.c.minCodedExtent.height, cp.c.maxCodedExtent.width, cp.c.maxCodedExtent.height);
        goto fail;
    }
    e->off_align = cp.c.minBitstreamBufferOffsetAlignment ? (uint32_t)cp.c.minBitstreamBufferOffsetAlignment : 1;
    e->size_align = cp.c.minBitstreamBufferSizeAlignment ? (uint32_t)cp.c.minBitstreamBufferSizeAlignment : 1;
    if (codec == NVG_VCODEC_AV1) {
        e->sb64 = (cp.x.av1.superblockSizes & VK_VIDEO_ENCODE_AV1_SUPERBLOCK_SIZE_64_BIT_KHR) != 0;
        if (!e->sb64 && !(cp.x.av1.superblockSizes & VK_VIDEO_ENCODE_AV1_SUPERBLOCK_SIZE_128_BIT_KHR)) {
            say(why, wl, "the hardware lists no AV1 superblock size");
            goto fail;
        }
        /* the reference names the driver allows for a single reference, in order: the first num_refs of them are used */
        int n = 0;
        for (uint32_t i = 0; i < 7 && n < c->num_refs; i++)
            if (cp.x.av1.singleReferenceNameMask & (1u << i))
                e->av1_names[n++] = i;
        if (n < c->num_refs) {
            say(why, wl, "the hardware allows %d AV1 single-reference names (mask 0x%x), %d were asked", n,
                cp.x.av1.singleReferenceNameMask, c->num_refs);
            goto fail;
        }
        e->ref_names = n;
    }
    if ((rc = pick_level(e,
             codec == NVG_VCODEC_H264   ? (uint32_t)cp.x.h264.maxLevelIdc
             : codec == NVG_VCODEC_H265 ? (uint32_t)cp.x.h265.maxLevelIdc
                                        : (uint32_t)cp.x.av1.maxLevel,
             1, why, wl)))
        goto fail;
    /* picture formats */
    VkFormat want_fmt =
        c->bit_depth == 8 ? VK_FORMAT_G8_B8R8_2PLANE_420_UNORM : VK_FORMAT_G10X6_B10X6R10X6_2PLANE_420_UNORM_3PACK16;
    VkVideoFormatPropertiesKHR fmts[2];
    for (int k = 0; k < 2; k++) {
        VkImageUsageFlags usage = k ? (VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR)
                                    : (VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        VkPhysicalDeviceVideoFormatInfoKHR fi = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_FORMAT_INFO_KHR, &e->prof.list, usage};
        uint32_t nf = 0;
        if ((r = v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fi, &nf, NULL)) || nf == 0) {
            say(why, wl, "no video format for the encode %s (%d, %u)", k ? "DPB" : "input", r, nf);
            goto fail;
        }
        VkVideoFormatPropertiesKHR *fp = calloc(nf, sizeof *fp);
        if (!fp) {
            rc = NVG_VIDEO_E_NOMEM;
            goto fail;
        }
        for (uint32_t i = 0; i < nf; i++)
            fp[i].sType = VK_STRUCTURE_TYPE_VIDEO_FORMAT_PROPERTIES_KHR;
        v->vk.GetPhysicalDeviceVideoFormatPropertiesKHR(v->phys, &fi, &nf, fp);
        int pick = -1;
        for (uint32_t i = 0; i < nf; i++)
            if (fp[i].format == want_fmt) {
                pick = (int)i;
                break;
            }
        if (pick < 0) {
            say(why, wl, "the driver lists no %s plane layout for the encode %s", c->bit_depth == 8 ? "NV12" : "P010",
                k ? "DPB" : "input");
            free(fp);
            goto fail;
        }
        fmts[k] = fp[pick];
        free(fp);
    }
    e->format = want_fmt;
    /* session */
    VkVideoEncodeH264SessionCreateInfoKHR s264 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_SESSION_CREATE_INFO_KHR, NULL, VK_TRUE, (StdVideoH264LevelIdc)e->level};
    VkVideoEncodeH265SessionCreateInfoKHR s265 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_SESSION_CREATE_INFO_KHR, NULL, VK_TRUE, (StdVideoH265LevelIdc)e->level};
    VkVideoEncodeAV1SessionCreateInfoKHR s1 = {
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_SESSION_CREATE_INFO_KHR, NULL, VK_TRUE, (StdVideoAV1Level)e->level};
    VkExtensionProperties hv = cp.c.stdHeaderVersion;
    VkVideoSessionCreateInfoKHR sci = {VK_STRUCTURE_TYPE_VIDEO_SESSION_CREATE_INFO_KHR,
        codec == NVG_VCODEC_H264   ? (const void *)&s264
        : codec == NVG_VCODEC_H265 ? (const void *)&s265
                                   : (const void *)&s1,
        v->info.encode_family, 0, &e->prof.p, e->format, {e->cw, e->ch}, e->format, e->nslots, (uint32_t)c->num_refs, &hv};
    if ((r = v->vk.CreateVideoSessionKHR(v->dev, &sci, NULL, &e->session))) {
        say(why, wl, "vkCreateVideoSessionKHR: %d", r);
        e->session = VK_NULL_HANDLE;
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    uint32_t nm = 0;
    v->vk.GetVideoSessionMemoryRequirementsKHR(v->dev, e->session, &nm, NULL);
    VkVideoSessionMemoryRequirementsKHR *mr = calloc(nm ? nm : 1, sizeof *mr);
    VkBindVideoSessionMemoryInfoKHR *bi = calloc(nm ? nm : 1, sizeof *bi);
    e->sess_mem = calloc(nm ? nm : 1, sizeof *e->sess_mem);
    if (!mr || !bi || !e->sess_mem) {
        free(mr);
        free(bi);
        rc = NVG_VIDEO_E_NOMEM;
        goto fail;
    }
    for (uint32_t i = 0; i < nm; i++)
        mr[i].sType = VK_STRUCTURE_TYPE_VIDEO_SESSION_MEMORY_REQUIREMENTS_KHR;
    v->vk.GetVideoSessionMemoryRequirementsKHR(v->dev, e->session, &nm, mr);
    for (uint32_t i = 0; i < nm; i++) {
        int mt = find_mem(v, mr[i].memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        if (mt < 0)
            mt = find_mem(v, mr[i].memoryRequirements.memoryTypeBits, 0, 0);
        VkMemoryAllocateInfo ai = {
            VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr[i].memoryRequirements.size, (uint32_t)(mt < 0 ? 0 : mt)};
        if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &e->sess_mem[i]))) {
            say(why, wl, "session memory %u: %d", i, r);
            e->sess_mem[i] = VK_NULL_HANDLE;
            free(mr);
            free(bi);
            rc = NVG_VIDEO_E_NOMEM;
            goto fail;
        }
        e->nsess_mem = i + 1;
        bi[i] = (VkBindVideoSessionMemoryInfoKHR){VK_STRUCTURE_TYPE_BIND_VIDEO_SESSION_MEMORY_INFO_KHR, NULL,
            mr[i].memoryBindIndex, e->sess_mem[i], 0, mr[i].memoryRequirements.size};
    }
    r = v->vk.BindVideoSessionMemoryKHR(v->dev, e->session, nm, bi);
    free(mr);
    free(bi);
    if (r) {
        say(why, wl, "vkBindVideoSessionMemoryKHR: %d", r);
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    /* images: the DPB is one array image, the input one picture */
    for (int k = 0; k < 2; k++) {
        VkImageUsageFlags usage = k ? VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR
                                    : (VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        uint32_t layers = k ? e->nslots : 1;
        VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &e->prof.list, fmts[k].imageCreateFlags, VK_IMAGE_TYPE_2D,
            e->format, {e->cw, e->ch, 1}, 1, layers, VK_SAMPLE_COUNT_1_BIT, fmts[k].imageTiling, usage, VK_SHARING_MODE_EXCLUSIVE,
            0, NULL, VK_IMAGE_LAYOUT_UNDEFINED};
        VkImage *img = k ? &e->dpb_img : &e->src_img;
        VkDeviceMemory *mem = k ? &e->dpb_mem : &e->src_mem;
        VkImageView *view = k ? &e->dpb_view : &e->src_view;
        if ((r = v->vk.CreateImage(v->dev, &ii, NULL, img))) {
            say(why, wl, "vkCreateImage: %d", r);
            *img = VK_NULL_HANDLE;
            rc = NVG_VIDEO_E_DEVICE;
            goto fail;
        }
        VkMemoryRequirements imr;
        v->vk.GetImageMemoryRequirements(v->dev, *img, &imr);
        int mt = find_mem(v, imr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, imr.size, (uint32_t)(mt < 0 ? 0 : mt)};
        if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, mem))) {
            say(why, wl, "image memory: %d", r);
            *mem = VK_NULL_HANDLE;
            rc = NVG_VIDEO_E_NOMEM;
            goto fail;
        }
        if ((r = v->vk.BindImageMemory(v->dev, *img, *mem, 0))) {
            say(why, wl, "vkBindImageMemory: %d", r);
            rc = NVG_VIDEO_E_DEVICE;
            goto fail;
        }
        VkImageViewUsageCreateInfo vu = {VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, NULL,
            k ? VK_IMAGE_USAGE_VIDEO_ENCODE_DPB_BIT_KHR : VK_IMAGE_USAGE_VIDEO_ENCODE_SRC_BIT_KHR};
        VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &vu, 0, *img, VK_IMAGE_VIEW_TYPE_2D_ARRAY,
            e->format, fmts[k].componentMapping, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers}};
        if ((r = v->vk.CreateImageView(v->dev, &vi, NULL, view))) {
            say(why, wl, "vkCreateImageView: %d", r);
            *view = VK_NULL_HANDLE;
            rc = NVG_VIDEO_E_DEVICE;
            goto fail;
        }
    }
    /* buffers: the bitstream the driver writes, the staging copy of the input */
    size_t bps = c->bit_depth == 8 ? 1 : 2;
    size_t bsz = (size_t)e->cw * e->ch * 3;
    if (bsz < (1u << 20))
        bsz = 1u << 20;
    bsz = (bsz + e->size_align - 1) / e->size_align * e->size_align;
    if ((rc = ebuf_new(v, &e->bs, bsz, VK_BUFFER_USAGE_VIDEO_ENCODE_DST_BIT_KHR, &e->prof.list, 1, why, wl)))
        goto fail;
    if ((rc = ebuf_new(v, &e->stage, (size_t)e->cw * e->ch * 3 / 2 * bps, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, NULL, 0, why, wl)))
        goto fail;
    /* commands, fence, feedback query */
    VkCommandPoolCreateInfo pi = {
        VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, v->info.encode_family};
    if ((r = v->vk.CreateCommandPool(v->dev, &pi, NULL, &e->pool))) {
        say(why, wl, "vkCreateCommandPool: %d", r);
        e->pool = VK_NULL_HANDLE;
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    VkCommandBufferAllocateInfo cai = {
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, e->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    if ((r = v->vk.AllocateCommandBuffers(v->dev, &cai, &e->cmd))) {
        say(why, wl, "vkAllocateCommandBuffers: %d", r);
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if ((r = v->vk.CreateFence(v->dev, &fci, NULL, &e->fence))) {
        say(why, wl, "vkCreateFence: %d", r);
        e->fence = VK_NULL_HANDLE;
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    if (!(ci->feedback_flags & VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BUFFER_OFFSET_BIT_KHR) ||
        !(ci->feedback_flags & VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BYTES_WRITTEN_BIT_KHR)) {
        say(why, wl, "the driver does not report the encoded size (feedback flags 0x%x)", ci->feedback_flags);
        rc = NVG_VIDEO_E_UNSUPPORTED;
        goto fail;
    }
    VkQueryPoolVideoEncodeFeedbackCreateInfoKHR qf = {VK_STRUCTURE_TYPE_QUERY_POOL_VIDEO_ENCODE_FEEDBACK_CREATE_INFO_KHR,
        &e->prof.p,
        VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BUFFER_OFFSET_BIT_KHR | VK_VIDEO_ENCODE_FEEDBACK_BITSTREAM_BYTES_WRITTEN_BIT_KHR};
    VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, &qf, 0, VK_QUERY_TYPE_VIDEO_ENCODE_FEEDBACK_KHR, 1, 0};
    if ((r = v->vk.CreateQueryPool(v->dev, &qi, NULL, &e->qp))) {
        say(why, wl, "vkCreateQueryPool (encode feedback): %d", r);
        e->qp = VK_NULL_HANDLE;
        rc = NVG_VIDEO_E_DEVICE;
        goto fail;
    }
    if ((rc = make_params(e, why, wl)))
        goto fail;
    if ((rc = get_headers(e, why, wl)))
        goto fail;
    e->need_reset = 1;
    *out = e;
    return 0;
fail:
    nvg_venc_destroy(e);
    return rc;
}

int nvg_venc_headers(nvg_venc *e, const uint8_t **data, size_t *size)
{
    *data = e->hdr;
    *size = e->hdr_n;
    return e->hdr ? 0 : NVG_VIDEO_E_STATE;
}

/* ------------------------------------------------------------------ one picture */

/* per-picture structures: everything the driver reads from the command stays alive until the submit returns */
typedef struct fctl {
    VkVideoReferenceSlotInfoKHR begin_slot[NSLOT_MAX + 1];
    VkVideoPictureResourceInfoKHR begin_res[NSLOT_MAX + 1];
    VkVideoReferenceSlotInfoKHR ref_slot[NSLOT_MAX];
    VkVideoPictureResourceInfoKHR ref_res[NSLOT_MAX];
    VkVideoReferenceSlotInfoKHR setup;
    VkVideoPictureResourceInfoKHR setup_res;
    VkVideoPictureResourceInfoKHR src_res;
    union {
        struct {
            StdVideoEncodeH264PictureInfo pic;
            StdVideoEncodeH264ReferenceListsInfo lists;
            StdVideoEncodeH264SliceHeader sh;
            VkVideoEncodeH264NaluSliceInfoKHR nalu;
            VkVideoEncodeH264PictureInfoKHR pi;
            StdVideoEncodeH264ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeH264DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } h264;
        struct {
            StdVideoEncodeH265PictureInfo pic;
            StdVideoEncodeH265ReferenceListsInfo lists;
            StdVideoH265ShortTermRefPicSet rps;
            StdVideoEncodeH265SliceSegmentHeader sh;
            VkVideoEncodeH265NaluSliceSegmentInfoKHR nalu;
            VkVideoEncodeH265PictureInfoKHR pi;
            StdVideoEncodeH265ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeH265DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } h265;
        struct {
            StdVideoEncodeAV1PictureInfo pic;
            StdVideoAV1TileInfo tile;
            uint16_t mi_col[2], mi_row[2], sbw[1], sbh[1];
            StdVideoAV1Quantization quant;
            StdVideoAV1Segmentation seg;
            StdVideoAV1LoopFilter lf;
            StdVideoAV1CDEF cdef;
            StdVideoAV1LoopRestoration lr;
            StdVideoAV1GlobalMotion gm;
            VkVideoEncodeAV1PictureInfoKHR pi;
            StdVideoEncodeAV1ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeAV1DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } av1;
    } u;
    VkVideoEncodeInfoKHR ei;
} fctl;

static void ebarrier(const nvg_venc *e, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, uint32_t nlayers,
    VkPipelineStageFlags2 s0, VkAccessFlags2 a0, VkPipelineStageFlags2 s1, VkAccessFlags2 a1)
{
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, s0, a0, s1, a1, from, to, VK_QUEUE_FAMILY_IGNORED,
        VK_QUEUE_FAMILY_IGNORED, img, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, nlayers}};
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 0, NULL, 0, NULL, 1, &b};
    e->v->vk.CmdPipelineBarrier2(cb, &di);
}

/* Copies the input into the staging buffer: whole coded picture, the visible edge replicated into the padding */
static void stage_input(nvg_venc *e, const uint8_t *plane[2], const size_t stride[2])
{
    const nvg_venc_config *c = &e->cfg;
    size_t bps = c->bit_depth == 8 ? 1 : 2;
    uint8_t *dst = e->stage.p;
    for (int pl = 0; pl < 2; pl++) {
        uint32_t vw = pl ? c->width / 2 : c->width, vh = pl ? c->height / 2 : c->height;
        uint32_t cw = pl ? e->cw / 2 : e->cw, ch = pl ? e->ch / 2 : e->ch;
        size_t px = pl ? bps * 2 : bps; /* bytes per texel: the chroma plane interleaves Cb and Cr */
        for (uint32_t y = 0; y < ch; y++) {
            const uint8_t *s = plane[pl] + (size_t)(y < vh ? y : vh - 1) * stride[pl];
            uint8_t *d = dst + (size_t)y * cw * px;
            memcpy(d, s, (size_t)vw * px);
            for (uint32_t x = vw; x < cw; x++)
                memcpy(d + (size_t)x * px, s + (size_t)(vw - 1) * px, px);
        }
        dst += (size_t)cw * ch * px;
    }
}

static int pick_slot(const nvg_venc *e)
{
    for (int s = 0; s < (int)e->nslots; s++) {
        int in = 0;
        for (int k = 0; k < e->nrefs; k++)
            if (e->refs[k] == s)
                in = 1;
        if (!in)
            return s;
    }
    return -1;
}

static void fill_h264(nvg_venc *e, fctl *f, int idr, int setup, uint32_t frame_num, int32_t poc)
{
    typeof(f->u.h264) *h = &f->u.h264;
    memset(h, 0, sizeof *h);
    h->lists.num_ref_idx_l0_active_minus1 = (uint8_t)(idr ? 0 : e->nrefs - 1);
    memset(h->lists.RefPicList0, NO_REF, sizeof h->lists.RefPicList0);
    memset(h->lists.RefPicList1, NO_REF, sizeof h->lists.RefPicList1);
    if (!idr)
        for (int k = 0; k < e->nrefs; k++)
            h->lists.RefPicList0[k] = (uint8_t)e->refs[k];
    h->pic.flags.IdrPicFlag = idr;
    h->pic.flags.is_reference = 1;
    h->pic.idr_pic_id = (uint16_t)e->idr_pic_id;
    h->pic.primary_pic_type = idr ? STD_VIDEO_H264_PICTURE_TYPE_IDR : STD_VIDEO_H264_PICTURE_TYPE_P;
    h->pic.frame_num = frame_num;
    h->pic.PicOrderCnt = poc;
    h->pic.pRefLists = &h->lists;
    h->sh.slice_type = idr ? STD_VIDEO_H264_SLICE_TYPE_I : STD_VIDEO_H264_SLICE_TYPE_P;
    h->sh.flags.num_ref_idx_active_override_flag = !idr && e->nrefs != 1;
    h->sh.disable_deblocking_filter_idc = STD_VIDEO_H264_DISABLE_DEBLOCKING_FILTER_IDC_ENABLED;
    h->nalu = (VkVideoEncodeH264NaluSliceInfoKHR){
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_NALU_SLICE_INFO_KHR, NULL, e->cfg.rate_control ? 0 : e->cfg.qp, &h->sh};
    h->pi = (VkVideoEncodeH264PictureInfoKHR){
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_PICTURE_INFO_KHR, NULL, 1, &h->nalu, &h->pic, VK_FALSE};
    /* reference infos: [k] for the active references, [nrefs] for the new picture */
    for (int k = 0; k <= e->nrefs; k++) {
        int s = k < e->nrefs ? e->refs[k] : setup;
        const eslot *sl = &e->slot[s];
        h->ref[k].primary_pic_type =
            k < e->nrefs ? (sl->type ? STD_VIDEO_H264_PICTURE_TYPE_P : STD_VIDEO_H264_PICTURE_TYPE_IDR) : h->pic.primary_pic_type;
        h->ref[k].FrameNum = k < e->nrefs ? sl->frame_num : frame_num;
        h->ref[k].PicOrderCnt = k < e->nrefs ? sl->poc : poc;
        h->dpb[k] = (VkVideoEncodeH264DpbSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_DPB_SLOT_INFO_KHR, NULL, &h->ref[k]};
    }
    f->ei.pNext = &h->pi;
    for (int k = 0; k <= e->nrefs; k++) {
        if (k < e->nrefs) {
            f->ref_slot[k].pNext = &h->dpb[k];
            f->begin_slot[k].pNext = &h->dpb[k];
        } else
            f->setup.pNext = &h->dpb[k];
    }
}

static void fill_h265(nvg_venc *e, fctl *f, int idr, int setup, int32_t poc)
{
    typeof(f->u.h265) *h = &f->u.h265;
    memset(h, 0, sizeof *h);
    h->lists.num_ref_idx_l0_active_minus1 = (uint8_t)(idr ? 0 : e->nrefs - 1);
    memset(h->lists.RefPicList0, NO_REF, sizeof h->lists.RefPicList0);
    memset(h->lists.RefPicList1, NO_REF, sizeof h->lists.RefPicList1);
    if (!idr)
        for (int k = 0; k < e->nrefs; k++)
            h->lists.RefPicList0[k] = (uint8_t)e->refs[k];
    h->pic.flags.is_reference = 1;
    h->pic.flags.IrapPicFlag = idr;
    h->pic.flags.pic_output_flag = 1;
    h->pic.pic_type = idr ? STD_VIDEO_H265_PICTURE_TYPE_IDR : STD_VIDEO_H265_PICTURE_TYPE_P;
    h->pic.PicOrderCntVal = poc;
    h->pic.pRefLists = &h->lists;
    if (!idr) {
        /* the whole reference set goes in the slice header: every kept picture, closest first, all used by the current one */
        h->rps.num_negative_pics = (uint8_t)e->nrefs;
        int32_t prev = poc;
        for (int k = 0; k < e->nrefs; k++) {
            h->rps.delta_poc_s0_minus1[k] = (uint16_t)(prev - e->slot[e->refs[k]].poc - 1);
            prev = e->slot[e->refs[k]].poc;
        }
        h->rps.used_by_curr_pic_s0_flag = (uint16_t)((1u << e->nrefs) - 1);
        h->pic.pShortTermRefPicSet = &h->rps;
    }
    h->sh.slice_type = idr ? STD_VIDEO_H265_SLICE_TYPE_I : STD_VIDEO_H265_SLICE_TYPE_P;
    h->sh.flags.first_slice_segment_in_pic_flag = 1;
    h->sh.flags.slice_sao_luma_flag = 1;
    h->sh.flags.slice_sao_chroma_flag = 1;
    h->sh.flags.num_ref_idx_active_override_flag = !idr && e->nrefs != 1;
    h->sh.flags.slice_loop_filter_across_slices_enabled_flag = 1;
    h->sh.MaxNumMergeCand = 5;
    h->nalu = (VkVideoEncodeH265NaluSliceSegmentInfoKHR){
        VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_NALU_SLICE_SEGMENT_INFO_KHR, NULL, e->cfg.rate_control ? 0 : e->cfg.qp, &h->sh};
    h->pi = (VkVideoEncodeH265PictureInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_PICTURE_INFO_KHR, NULL, 1, &h->nalu, &h->pic};
    for (int k = 0; k <= e->nrefs; k++) {
        int s = k < e->nrefs ? e->refs[k] : setup;
        h->ref[k].pic_type =
            k < e->nrefs ? (e->slot[s].type ? STD_VIDEO_H265_PICTURE_TYPE_P : STD_VIDEO_H265_PICTURE_TYPE_IDR) : h->pic.pic_type;
        h->ref[k].PicOrderCntVal = k < e->nrefs ? e->slot[s].poc : poc;
        h->dpb[k] = (VkVideoEncodeH265DpbSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_DPB_SLOT_INFO_KHR, NULL, &h->ref[k]};
    }
    f->ei.pNext = &h->pi;
    for (int k = 0; k <= e->nrefs; k++) {
        if (k < e->nrefs) {
            f->ref_slot[k].pNext = &h->dpb[k];
            f->begin_slot[k].pNext = &h->dpb[k];
        } else
            f->setup.pNext = &h->dpb[k];
    }
}

static void fill_av1(nvg_venc *e, fctl *f, int idr, int setup, int32_t order)
{
    typeof(f->u.av1) *h = &f->u.av1;
    memset(h, 0, sizeof *h);
    uint32_t mi_cols = 2 * ((e->cw + 7) >> 3), mi_rows = 2 * ((e->ch + 7) >> 3);
    uint32_t sb4 = e->sb64 ? 16 : 32;
    h->mi_col[1] = (uint16_t)mi_cols;
    h->mi_row[1] = (uint16_t)mi_rows;
    h->sbw[0] = (uint16_t)((mi_cols + sb4 - 1) / sb4 - 1);
    h->sbh[0] = (uint16_t)((mi_rows + sb4 - 1) / sb4 - 1);
    h->tile.flags.uniform_tile_spacing_flag = 1;
    h->tile.TileCols = 1;
    h->tile.TileRows = 1;
    h->tile.tile_size_bytes_minus_1 = 3;
    h->tile.pMiColStarts = h->mi_col;
    h->tile.pMiRowStarts = h->mi_row;
    h->tile.pWidthInSbsMinus1 = h->sbw;
    h->tile.pHeightInSbsMinus1 = h->sbh;
    h->quant.base_q_idx = (uint8_t)e->cfg.qp;
    h->lf.flags.loop_filter_delta_enabled = 1;
    h->lf.loop_filter_level[0] = h->lf.loop_filter_level[1] = (uint8_t)(e->cfg.qp / 6 > 63 ? 63 : e->cfg.qp / 6);
    h->lf.loop_filter_level[2] = h->lf.loop_filter_level[3] = h->lf.loop_filter_level[0] / 2;
    {
        static const int8_t d[8] = {1, 0, 0, 0, -1, 0, -1, -1};
        memcpy(h->lf.loop_filter_ref_deltas, d, 8);
    }
    h->cdef.cdef_damping_minus_3 = 3;
    h->cdef.cdef_y_pri_strength[0] = 2;
    h->cdef.cdef_uv_pri_strength[0] = 2;
    h->pic.flags.show_frame = 1;
    h->pic.flags.is_filter_switchable = 1;
    h->pic.flags.render_and_frame_size_different = (e->cw != e->cfg.width || e->ch != e->cfg.height);
    h->pic.render_width_minus_1 = (uint16_t)(e->cfg.width - 1);
    h->pic.render_height_minus_1 = (uint16_t)(e->cfg.height - 1);
    h->pic.frame_type = idr ? STD_VIDEO_AV1_FRAME_TYPE_KEY : STD_VIDEO_AV1_FRAME_TYPE_INTER;
    h->pic.order_hint = (uint8_t)(order & 0xFF);
    h->pic.primary_ref_frame = idr ? STD_VIDEO_AV1_PRIMARY_REF_NONE : 0;
    h->pic.refresh_frame_flags = (uint8_t)(idr ? 0xFF : 1u << setup);
    h->pic.interpolation_filter = STD_VIDEO_AV1_INTERPOLATION_FILTER_SWITCHABLE;
    h->pic.TxMode = STD_VIDEO_AV1_TX_MODE_SELECT;
    for (int s = 0; s < (int)e->nslots; s++)
        h->pic.ref_order_hint[s] = (uint8_t)(e->slot[s].poc & 0xFF);
    VkVideoEncodeAV1PictureInfoKHR *pi = &h->pi;
    *pi = (VkVideoEncodeAV1PictureInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_PICTURE_INFO_KHR};
    pi->predictionMode =
        idr ? VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_INTRA_ONLY_KHR : VK_VIDEO_ENCODE_AV1_PREDICTION_MODE_SINGLE_REFERENCE_KHR;
    pi->rateControlGroup =
        idr ? VK_VIDEO_ENCODE_AV1_RATE_CONTROL_GROUP_INTRA_KHR : VK_VIDEO_ENCODE_AV1_RATE_CONTROL_GROUP_PREDICTIVE_KHR;
    pi->constantQIndex = e->cfg.rate_control ? 0 : (uint32_t)e->cfg.qp;
    pi->pStdPictureInfo = &h->pic;
    for (int i = 0; i < 7; i++)
        pi->referenceNameSlotIndices[i] = -1;
    int newest = e->nrefs ? e->refs[0] : setup;
    for (int i = 0; i < 7; i++)
        h->pic.ref_frame_idx[i] = (int8_t)newest;
    if (!idr)
        for (int k = 0; k < e->nrefs && k < e->ref_names; k++) {
            pi->referenceNameSlotIndices[e->av1_names[k]] = e->refs[k];
            h->pic.ref_frame_idx[e->av1_names[k]] = (int8_t)e->refs[k];
        }
    h->pic.pTileInfo = &h->tile;
    h->pic.pQuantization = &h->quant;
    h->pic.pSegmentation = &h->seg;
    h->pic.pLoopFilter = &h->lf;
    h->pic.pCDEF = &h->cdef;
    h->pic.pLoopRestoration = &h->lr;
    h->pic.pGlobalMotion = &h->gm;
    for (int k = 0; k <= e->nrefs; k++) {
        int s = k < e->nrefs ? e->refs[k] : setup;
        h->ref[k].frame_type =
            k < e->nrefs ? (e->slot[s].type ? STD_VIDEO_AV1_FRAME_TYPE_INTER : STD_VIDEO_AV1_FRAME_TYPE_KEY) : h->pic.frame_type;
        h->ref[k].OrderHint = (uint8_t)((k < e->nrefs ? e->slot[s].poc : order) & 0xFF);
        h->dpb[k] = (VkVideoEncodeAV1DpbSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_DPB_SLOT_INFO_KHR, NULL, &h->ref[k]};
    }
    f->ei.pNext = pi;
    for (int k = 0; k <= e->nrefs; k++) {
        if (k < e->nrefs) {
            f->ref_slot[k].pNext = &h->dpb[k];
            f->begin_slot[k].pNext = &h->dpb[k];
        } else
            f->setup.pNext = &h->dpb[k];
    }
}

/* the rate control block of the first control command */
static void rc_control(nvg_venc *e, VkCommandBuffer cb)
{
    nvg_video *v = e->v;
    const nvg_venc_config *c = &e->cfg;
    VkVideoEncodeH264RateControlInfoKHR r264 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_RATE_CONTROL_INFO_KHR, NULL,
        VK_VIDEO_ENCODE_H264_RATE_CONTROL_REGULAR_GOP_BIT_KHR | VK_VIDEO_ENCODE_H264_RATE_CONTROL_REFERENCE_PATTERN_FLAT_BIT_KHR,
        e->idr_period, e->idr_period, 0, 1};
    VkVideoEncodeH265RateControlInfoKHR r265 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_RATE_CONTROL_INFO_KHR, NULL,
        VK_VIDEO_ENCODE_H265_RATE_CONTROL_REGULAR_GOP_BIT_KHR | VK_VIDEO_ENCODE_H265_RATE_CONTROL_REFERENCE_PATTERN_FLAT_BIT_KHR,
        e->idr_period, e->idr_period, 0, 1};
    VkVideoEncodeAV1RateControlInfoKHR r1 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_RATE_CONTROL_INFO_KHR, NULL,
        VK_VIDEO_ENCODE_AV1_RATE_CONTROL_REGULAR_GOP_BIT_KHR | VK_VIDEO_ENCODE_AV1_RATE_CONTROL_REFERENCE_PATTERN_FLAT_BIT_KHR,
        e->idr_period, e->idr_period, 0, 1};
    VkVideoEncodeH264RateControlLayerInfoKHR l264 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_H264_RATE_CONTROL_LAYER_INFO_KHR};
    VkVideoEncodeH265RateControlLayerInfoKHR l265 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_H265_RATE_CONTROL_LAYER_INFO_KHR};
    VkVideoEncodeAV1RateControlLayerInfoKHR l1 = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_AV1_RATE_CONTROL_LAYER_INFO_KHR};
    VkVideoEncodeRateControlLayerInfoKHR layer = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_RATE_CONTROL_LAYER_INFO_KHR,
        c->codec == NVG_VCODEC_H264   ? (const void *)&l264
        : c->codec == NVG_VCODEC_H265 ? (const void *)&l265
                                      : (const void *)&l1,
        c->bitrate, c->max_bitrate, c->fps_num, c->fps_den};
    VkVideoEncodeRateControlInfoKHR rc = {VK_STRUCTURE_TYPE_VIDEO_ENCODE_RATE_CONTROL_INFO_KHR,
        c->codec == NVG_VCODEC_H264   ? (const void *)&r264
        : c->codec == NVG_VCODEC_H265 ? (const void *)&r265
                                      : (const void *)&r1,
        0,
        c->rate_control == 0   ? VK_VIDEO_ENCODE_RATE_CONTROL_MODE_DISABLED_BIT_KHR
        : c->rate_control == 1 ? VK_VIDEO_ENCODE_RATE_CONTROL_MODE_CBR_BIT_KHR
                               : VK_VIDEO_ENCODE_RATE_CONTROL_MODE_VBR_BIT_KHR,
        c->rate_control ? 1u : 0u, c->rate_control ? &layer : NULL, c->rate_control ? 1000u : 0u, c->rate_control ? 500u : 0u};
    VkVideoCodingControlInfoKHR ctl = {VK_STRUCTURE_TYPE_VIDEO_CODING_CONTROL_INFO_KHR, &rc,
        VK_VIDEO_CODING_CONTROL_RESET_BIT_KHR | VK_VIDEO_CODING_CONTROL_ENCODE_RATE_CONTROL_BIT_KHR};
    v->vk.CmdControlVideoCodingKHR(cb, &ctl);
}

int nvg_venc_encode(nvg_venc *e, const uint8_t *plane[2], const size_t stride[2], int force_key, uint64_t user, nvg_packet *out,
    char *why, size_t wl)
{
    say(why, wl, "ok");
    nvg_video *v = e->v;
    const nvg_venc_config *c = &e->cfg;
    if (!plane || !plane[0] || !plane[1] || !stride) {
        say(why, wl, "no input planes");
        return NVG_VIDEO_E_BAD_STREAM;
    }
    int idr = e->frames == 0 || force_key || e->since_idr >= e->idr_period || e->nrefs == 0;
    if (idr) {
        e->nrefs = 0;
        e->since_idr = 0;
        if (e->frames)
            e->idr_pic_id = (e->idr_pic_id + 1) & 0xFFFF;
        for (uint32_t s = 0; s < e->nslots; s++)
            e->slot[s].used = 0;
    }
    int setup = pick_slot(e);
    if (setup < 0) {
        say(why, wl, "no free DPB slot");
        return NVG_VIDEO_E_STATE;
    }
    uint32_t frame_num = e->since_idr & 0xFFFF;
    int32_t poc = c->codec == NVG_VCODEC_H264 ? (int32_t)(2 * e->since_idr) : (int32_t)e->since_idr;
    stage_input(e, plane, stride);
    if (!e->stage.coherent) {
        VkMappedMemoryRange mr = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, e->stage.m, 0, VK_WHOLE_SIZE};
        v->vk.FlushMappedMemoryRanges(v->dev, 1, &mr);
    }

    fctl *f = calloc(1, sizeof *f);
    if (!f) {
        say(why, wl, "out of memory");
        return NVG_VIDEO_E_NOMEM;
    }
    VkExtent2D ext = {e->cw, e->ch};
    for (int k = 0; k < e->nrefs; k++) {
        f->ref_res[k] = (VkVideoPictureResourceInfoKHR){
            VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, {0, 0}, ext, (uint32_t)e->refs[k], e->dpb_view};
        f->ref_slot[k] =
            (VkVideoReferenceSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, e->refs[k], &f->ref_res[k]};
        f->begin_res[k] = f->ref_res[k];
        f->begin_slot[k] =
            (VkVideoReferenceSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, e->refs[k], &f->begin_res[k]};
    }
    f->setup_res = (VkVideoPictureResourceInfoKHR){
        VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, {0, 0}, ext, (uint32_t)setup, e->dpb_view};
    f->setup = (VkVideoReferenceSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, setup, &f->setup_res};
    f->begin_res[e->nrefs] = f->setup_res;
    f->begin_slot[e->nrefs] =
        (VkVideoReferenceSlotInfoKHR){VK_STRUCTURE_TYPE_VIDEO_REFERENCE_SLOT_INFO_KHR, NULL, -1, &f->begin_res[e->nrefs]};
    f->src_res =
        (VkVideoPictureResourceInfoKHR){VK_STRUCTURE_TYPE_VIDEO_PICTURE_RESOURCE_INFO_KHR, NULL, {0, 0}, ext, 0, e->src_view};
    f->ei = (VkVideoEncodeInfoKHR){VK_STRUCTURE_TYPE_VIDEO_ENCODE_INFO_KHR, NULL, 0, e->bs.b, 0,
        e->bs.size / e->size_align * e->size_align, f->src_res, &f->setup, (uint32_t)e->nrefs, f->ref_slot, 0};
    if (c->codec == NVG_VCODEC_H264)
        fill_h264(e, f, idr, setup, frame_num, poc);
    else if (c->codec == NVG_VCODEC_H265)
        fill_h265(e, f, idr, setup, poc);
    else
        fill_av1(e, f, idr, setup, (int32_t)e->since_idr);

    VkCommandBuffer cb = e->cmd;
    v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = {
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    v->vk.BeginCommandBuffer(cb, &cbi);
    if (e->need_reset)
        ebarrier(e, cb, e->dpb_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_ENCODE_DPB_KHR, e->nslots,
            VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR,
            VK_ACCESS_2_VIDEO_ENCODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_ENCODE_WRITE_BIT_KHR);
    /* upload: staging buffer -> input image, then to the encode source layout */
    ebarrier(e, cb, e->src_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, VK_PIPELINE_STAGE_2_NONE, 0,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    size_t bps = c->bit_depth == 8 ? 1 : 2;
    VkBufferImageCopy cp[2] = {{0, e->cw, e->ch, {VK_IMAGE_ASPECT_PLANE_0_BIT, 0, 0, 1}, {0, 0, 0}, {e->cw, e->ch, 1}},
        {(VkDeviceSize)e->cw * e->ch * bps, e->cw / 2, e->ch / 2, {VK_IMAGE_ASPECT_PLANE_1_BIT, 0, 0, 1}, {0, 0, 0},
            {e->cw / 2, e->ch / 2, 1}}};
    v->vk.CmdCopyBufferToImage(cb, e->stage.b, e->src_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 2, cp);
    ebarrier(e, cb, e->src_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_VIDEO_ENCODE_SRC_KHR, 1,
        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_VIDEO_ENCODE_BIT_KHR,
        VK_ACCESS_2_VIDEO_ENCODE_READ_BIT_KHR);
    v->vk.CmdResetQueryPool(cb, e->qp, 0, 1);
    VkVideoBeginCodingInfoKHR bci = {
        VK_STRUCTURE_TYPE_VIDEO_BEGIN_CODING_INFO_KHR, NULL, 0, e->session, e->params, (uint32_t)e->nrefs + 1, f->begin_slot};
    v->vk.CmdBeginVideoCodingKHR(cb, &bci);
    if (e->need_reset)
        rc_control(e, cb);
    v->vk.CmdBeginQuery(cb, e->qp, 0, 0);
    v->vk.CmdEncodeVideoKHR(cb, &f->ei);
    v->vk.CmdEndQuery(cb, e->qp, 0);
    VkVideoEndCodingInfoKHR eci = {VK_STRUCTURE_TYPE_VIDEO_END_CODING_INFO_KHR};
    v->vk.CmdEndVideoCodingKHR(cb, &eci);
    v->vk.EndCommandBuffer(cb);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cb, 0, NULL};
    pthread_mutex_lock(&v->eqmu);
    VkResult r = v->lost ? VK_ERROR_DEVICE_LOST : v->vk.QueueSubmit(v->equeue, 1, &si, e->fence);
    pthread_mutex_unlock(&v->eqmu);
    free(f);
    if (r) {
        say(why, wl, "vkQueueSubmit: %d", r);
        return NVG_VIDEO_E_DEVICE;
    }
    r = v->vk.WaitForFences(v->dev, 1, &e->fence, VK_TRUE, 5ull * 1000000000ull);
    if (r) {
        v->lost = 1;
        say(why, wl, "the encode did not finish in 5 s (%d): device lost or hung", r);
        return NVG_VIDEO_E_DEVICE;
    }
    v->vk.ResetFences(v->dev, 1, &e->fence);
    e->need_reset = 0;
    uint32_t qr[3] = {0, 0, 0};
    r = v->vk.GetQueryPoolResults(
        v->dev, e->qp, 0, 1, sizeof qr, qr, sizeof qr, VK_QUERY_RESULT_WITH_STATUS_BIT_KHR | VK_QUERY_RESULT_WAIT_BIT);
    if (r || (int32_t)qr[2] <= 0) {
        say(why, wl, "the encode failed: query result %d, status %d", r, (int32_t)qr[2]);
        return NVG_VIDEO_E_DEVICE;
    }
    size_t off = qr[0], n = qr[1];
    if (n == 0 || off + n > e->bs.size) {
        say(why, wl, "the driver reports %zu bytes at offset %zu in a %zu byte buffer", n, off, e->bs.size);
        return NVG_VIDEO_E_DEVICE;
    }
    if (!e->bs.coherent) {
        VkMappedMemoryRange mr = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, e->bs.m, 0, VK_WHOLE_SIZE};
        v->vk.InvalidateMappedMemoryRanges(v->dev, 1, &mr);
    }

    /* the access unit: AV1 starts with the temporal delimiter (and the sequence header on a key frame); H.264/HEVC carry the
     * parameter sets before an IDR */
    static const uint8_t td[2] = {0x12, 0x00};
    size_t total = n + (c->codec == NVG_VCODEC_AV1 ? sizeof td : 0) + (idr ? e->hdr_n : 0);
    if (total > e->out_cap) {
        free(e->out);
        e->out = malloc(total * 2);
        e->out_cap = total * 2;
        if (!e->out) {
            e->out_cap = 0;
            return NVG_VIDEO_E_NOMEM;
        }
    }
    uint8_t *w = e->out;
    if (c->codec == NVG_VCODEC_AV1) {
        memcpy(w, td, sizeof td);
        w += sizeof td;
    }
    if (idr) {
        memcpy(w, e->hdr, e->hdr_n);
        w += e->hdr_n;
    }
    memcpy(w, (const uint8_t *)e->bs.p + off, n);
    w += n;
    out->data = e->out;
    out->size = (size_t)(w - e->out);
    out->key = idr;
    out->user = user;

    /* bookkeeping: the new picture becomes the newest reference, the oldest beyond num_refs is dropped */
    e->slot[setup] = (eslot){1, c->codec == NVG_VCODEC_H264 ? poc : (int32_t)e->since_idr, frame_num, idr ? 0 : 1};
    memmove(e->refs + 1, e->refs, sizeof(int) * (size_t)(e->nrefs < c->num_refs ? e->nrefs : c->num_refs - 1));
    e->refs[0] = setup;
    if (e->nrefs < c->num_refs)
        e->nrefs++;
    e->since_idr++;
    e->frames++;
    return 0;
}
