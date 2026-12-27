/* NVGVideo: the encoder: capabilities, create and destroy. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_venc_priv.h"

static int eidx(int codec)
{
    return codec == NVG_VCODEC_H264 ? 0 : codec == NVG_VCODEC_H265 ? 1 : 2;
}
const char *venc_ename(int codec)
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

VkResult venc_query_ecaps(nvg_video *v, int codec, eprof *ep, ecaps *c)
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
            if (venc_query_ecaps(v, codecs[k], &ep, &c) != VK_SUCCESS)
                continue;
            ci->formats |= 1u << (depth == 10);
            if (!ci->probed) {
                ci->probed = 1;
                caps_to_info(codecs[k], &c, ci);
            }
        }
    }
}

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
        say(why, wl, "the driver's encode queue does not offer %s", venc_ename(codec));
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (cfg->bit_depth != 8 && cfg->bit_depth != 10) {
        say(why, wl, "bit depth %d: only 8 and 10 are encoded", cfg->bit_depth);
        return NVG_VIDEO_E_UNSUPPORTED;
    }
    if (!(ci->formats & (1u << (cfg->bit_depth == 10)))) {
        say(why, wl, "the hardware does not encode %s at %d bits", venc_ename(codec), cfg->bit_depth);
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
            venc_ename(codec), ci->rate_control_modes);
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
    VkResult r = venc_query_ecaps(v, codec, &e->prof, &cp);
    if (r) {
        say(why, wl, "the hardware does not encode this profile (%s, %d-bit): %d", venc_ename(codec), c->bit_depth, r);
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
    if ((rc = venc_pick_level(e,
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
    if ((rc = venc_make_params(e, why, wl)))
        goto fail;
    if ((rc = venc_get_headers(e, why, wl)))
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
