/* NVGVideo: H.264 and HEVC pictures: DPB, submission, output. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

void vdec_img_barrier(const nvg_vdec *d, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, uint32_t layer, uint32_t nlayers,
                        VkPipelineStageFlags2 s0, VkAccessFlags2 a0, VkPipelineStageFlags2 s1, VkAccessFlags2 a1)
{
    VkImageMemoryBarrier2 b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, s0, a0, s1, a1, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img,
        { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, nlayers } };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 0, NULL, 0, NULL, 1, &b };
    d->v->vk.CmdPipelineBarrier2(cb, &di);
}

int vdec_submit_wait(nvg_vdec *d, VkCommandBuffer cb, char *why, size_t wl)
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

int vdec_ensure_bitstream(nvg_vdec *d, size_t need, char *why, size_t wl)
{
    if (d->bs.size >= need) return 0;
    size_t sz = need * 2 < (1u << 20) ? (1u << 20) : need * 2;
    sz = (sz + d->bs_size_align - 1) / d->bs_size_align * d->bs_size_align;
    vdec_buf_destroy(d, &d->bs);
    return vdec_buf_create(d, &d->bs, sz, VK_BUFFER_USAGE_VIDEO_DECODE_SRC_BIT_KHR, 1, 0, why, wl);
}

/* records, submits and waits for one decode: the begin scope with the reference slots (and the setup slot as -1), the first-use layout transitions, the status query */
int vdec_submit_decode(nvg_vdec *d, const VkVideoDecodeInfoKHR *di, const VkVideoReferenceSlotInfoKHR *begin_slot, uint32_t nbegin, char *why, size_t wl)
{
    nvg_video *v = d->v;
    VkCommandBuffer cb = d->cmd;
    d->v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    v->vk.BeginCommandBuffer(cb, &cbi);
    if (d->need_reset) {
        vdec_img_barrier(d, cb, d->dpb_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR, 0, d->nslots, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
        if (d->distinct)
            vdec_img_barrier(d, cb, d->out_img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR, 0, d->nslots, VK_PIPELINE_STAGE_2_NONE, 0,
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
    int rc = vdec_submit_wait(d, cb, why, wl);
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
    int rc = vdec_ensure_bitstream(d, range, why, wl);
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

    rc = vdec_submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
    free(offs);
    return rc;
}

void vdec_hold_out(nvg_vdec *d, const nvg_out *o, int n, nvg_frame *frames, int *nf, int max)
{
    for (int i = 0; i < n && *nf < max; i++) {
        nvg_frame *f = &frames[(*nf)++];
        f->user = o[i].user; f->slot = o[i].slot; f->poc = o[i].poc;
        f->width = d->crop_w; f->height = d->crop_h; f->bit_depth = d->depth; f->chroma = d->chroma;
        nvg_dpb_hold(&d->dpb, o[i].slot, 1);
    }
}

int vdec_finish_picture264(nvg_vdec *d, pic_in *pi, const nvg_h264_slice *first, nvg_frame *out, int *nout, char *why, size_t wl)
{
    const nvg_h264_pps *pp = &d->pps264[first->pps_id];
    const nvg_h264_sps *sp = &d->sps264[pp->std.seq_parameter_set_id];
    if (first->field_pic) { say(why, wl, "interlaced field pictures (PAFF) are not decoded yet"); return NVG_VIDEO_E_UNSUPPORTED; }
    if (sp->unsupported) { say(why, wl, "lossless or separate-plane H.264 is not a hardware profile"); return NVG_VIDEO_E_UNSUPPORTED; }
    d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
    int il = !sp->std.flags.frame_mbs_only_flag;
    if (d->have_stream && d->interlaced != il) d->profile_std = -1;     /* a different picture layout: a new session */
    d->interlaced = il;
    int rc = vdec_ensure_session(d, sp->width, sp->height, vdec_vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                            vdec_h264_std_profile((int)sp->std.profile_idc), sp->max_dpb_frames, sp->num_reorder_frames, why, wl);
    if (rc) return rc;
    if (d->params_dirty && (rc = vdec_rebuild_params(d, why, wl))) return rc;
    nvg_cur cur; nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    rc = nvg_h264_dpb_begin(&d->dpb, sp, pp, first, pi->user, &cur, o, &no);
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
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
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return rc ? NVG_VIDEO_E_STATE : 0;
}

int vdec_finish_picture265(nvg_vdec *d, pic_in *pi, const nvg_hevc_slice *first, nvg_frame *out, int *nout, char *why, size_t wl)
{
    const nvg_hevc_pps *pp = &d->ps265.pps[first->pps_id];
    const nvg_hevc_sps *sp = &d->ps265.sps[pp->std.pps_seq_parameter_set_id];
    if (sp->unsupported || pp->unsupported) { say(why, wl, "HEVC multilayer, 3D or screen-content extensions are not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
    d->crop_x = sp->crop_x; d->crop_y = sp->crop_y; d->crop_w = sp->crop_w; d->crop_h = sp->crop_h;
    int hi = sp->std.sps_max_sub_layers_minus1;
    int maxdpb = sp->dpb.max_dec_pic_buffering_minus1[hi] + 1;
    int rc = vdec_ensure_session(d, sp->width, sp->height, vdec_vk_depth_of(sp->std.bit_depth_luma_minus8), sp->chroma_array_type == 0 ? 1 : sp->chroma_array_type,
                            vdec_h265_std_profile((int)sp->ptl.general_profile_idc), maxdpb, sp->dpb.max_num_reorder_pics[hi], why, wl);
    if (rc) return rc;
    if (d->params_dirty && (rc = vdec_rebuild_params(d, why, wl))) return rc;
    nvg_cur cur; nvg_out o[NVG_DPB_MAX_OUT]; int no = 0, nf = 0;
    rc = nvg_hevc_dpb_begin(&d->dpb, sp, first, pi->user, &cur, o, &no);
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    if (rc) { say(why, wl, "the DPB has no free slot"); return NVG_VIDEO_E_STATE; }
    if (cur.skip) return 0;                     /* RASL picture after a random access point: not decodable, not shown */
    rc = decode_picture(d, pi, &cur, NULL, first, why, wl);
    if (rc) { d->dpb.pic[cur.slot].in_use = 0; return rc; }
    rc = nvg_hevc_dpb_end(&d->dpb, sp, first, &cur, o, &no);
    vdec_hold_out(d, o, no, out, &nf, NVG_DPB_MAX_OUT);
    *nout = nf;
    return rc ? NVG_VIDEO_E_STATE : 0;
}
