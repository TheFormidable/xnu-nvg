/* NVGVideo: the Vulkan video session: buffers, images, session parameters. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

void vdec_buf_destroy(nvg_vdec *d, buf *b)
{
    nvg_video *v = d->v;
    if (b->p) v->vk.UnmapMemory(v->dev, b->m);
    if (b->b) v->vk.DestroyBuffer(v->dev, b->b, NULL);
    if (b->m) v->vk.FreeMemory(v->dev, b->m, NULL);
    memset(b, 0, sizeof *b);
}

int vdec_buf_create(nvg_vdec *d, buf *b, size_t size, VkBufferUsageFlags usage, int video_src, int cached, char *why, size_t wl)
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
    if (mt < 0) { say(why, wl, "no host-visible memory type for a %zu byte buffer", size); vdec_buf_destroy(d, b); return NVG_VIDEO_E_DEVICE; }
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, (uint32_t)mt };
    if ((r = v->vk.AllocateMemory(v->dev, &ai, NULL, &b->m))) { say(why, wl, "vkAllocateMemory: %d", r); b->m = VK_NULL_HANDLE; vdec_buf_destroy(d, b); return NVG_VIDEO_E_NOMEM; }
    if ((r = v->vk.BindBufferMemory(v->dev, b->b, b->m, 0)) || (r = v->vk.MapMemory(v->dev, b->m, 0, VK_WHOLE_SIZE, 0, &b->p))) {
        say(why, wl, "bind/map buffer: %d", r); b->p = NULL; vdec_buf_destroy(d, b); return NVG_VIDEO_E_DEVICE;
    }
    b->size = size;
    return 0;
}

void vdec_session_teardown(nvg_vdec *d)
{
    nvg_video *v = d->v;
    if (!v->dev || v->lost) return;     /* lost: leaked on purpose, the GPU may still use them */
    /* PA7: every submit of this decoder was waited on its own fence (vdec_submit_wait), so nothing of it is pending. A queue-wide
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
    vdec_buf_destroy(d, &d->bs); vdec_buf_destroy(d, &d->stage);
    d->params = VK_NULL_HANDLE; d->session = VK_NULL_HANDLE; d->sess_mem = NULL; d->nsess_mem = 0;
    d->dpb_view = d->out_view = VK_NULL_HANDLE; d->dpb_img = d->out_img = VK_NULL_HANDLE; d->dpb_mem = d->out_mem = VK_NULL_HANDLE;
    d->qp = VK_NULL_HANDLE; d->fence = VK_NULL_HANDLE; d->pool = VK_NULL_HANDLE; d->cmd = VK_NULL_HANDLE;
    d->have_stream = 0;
}

/* ------------------------------------------------------------------ session building */

const char *vdec_codec_name(int c) { return c == NVG_VCODEC_H264 ? "H.264" : c == NVG_VCODEC_H265 ? "HEVC" : c == NVG_VCODEC_AV1 ? "AV1" : "VP9"; }

int vdec_build_session(nvg_vdec *d, char *why, size_t wl)
{
    nvg_video *v = d->v;
    const nvg_video_codec_info *ci = &v->info.dec[vdec_codec_index(d->codec)];
    VkResult r;
    if (vdec_fill_profile(&d->prof, d->codec, d->profile_std, d->depth, d->chroma, d->codec == NVG_VCODEC_H264 ? d->interlaced : d->film_grain)) { say(why, wl, "bad profile"); return NVG_VIDEO_E_UNSUPPORTED; }
    vcaps c;
    r = vdec_query_caps(v, d->codec, &d->prof, &c);
    if (r) { say(why, wl, "the hardware does not decode this profile (%s, %d-bit, %s): vkGetPhysicalDeviceVideoCapabilitiesKHR %d",
                 vdec_codec_name(d->codec), d->depth, d->chroma == 1 ? "4:2:0" : d->chroma == 2 ? "4:2:2" : "4:4:4", r);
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
        if (maxdpb < 9) { say(why, wl, "the hardware offers %u DPB slots, %s needs 9 (eight reference names and the current picture)", maxdpb, vdec_codec_name(d->codec)); return NVG_VIDEO_E_UNSUPPORTED; }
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

int vdec_rebuild_params(nvg_vdec *d, char *why, size_t wl)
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
    /* PA7: the old parameters are only in this decoder's command buffers, all waited already (vdec_submit_wait): no queue-wide wait */
    if (d->params && !v->lost) v->vk.DestroyVideoSessionParametersKHR(v->dev, d->params, NULL);
    d->params = np; d->params_dirty = 0;
    return 0;
}

/* ------------------------------------------------------------------ stream driver */

int vdec_vk_depth_of(int bit_depth_minus8) { return bit_depth_minus8 == 0 ? 8 : bit_depth_minus8 == 2 ? 10 : 12; }

/* (re)builds the Vulkan session when the stream's shape changed */
int vdec_ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int max_dpb, int reorder, char *why, size_t wl)
{
    if (d->have_stream && d->cw == cw && d->ch == ch && d->depth == depth && d->chroma == chroma && d->profile_std == std_profile && d->max_dpb_frames == max_dpb) {
        d->num_reorder = reorder;
        return 0;
    }
    if (d->have_stream) {
        for (uint32_t i = 0; i < d->nslots; i++)
            if (d->dpb.pic[i].in_use) { say(why, wl, "the stream's format changed: flush and drain every frame first"); return NVG_VIDEO_E_RECONFIG; }
        vdec_session_teardown(d);
    }
    d->cw = cw; d->ch = ch; d->depth = depth; d->chroma = chroma; d->profile_std = std_profile; d->max_dpb_frames = max_dpb; d->num_reorder = reorder;
    int rc = vdec_build_session(d, why, wl);
    if (rc) { vdec_session_teardown(d); return rc; }
    d->params_dirty = 1;
    return 0;
}
