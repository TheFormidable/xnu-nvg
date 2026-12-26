/* NVGVideo: one frame: references, per-codec picture info, rate control, submission. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_venc_priv.h"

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
