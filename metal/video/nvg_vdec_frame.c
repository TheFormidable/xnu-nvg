/* NVGVideo: AV1 and VP9 frames. GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

/* ------------------------------------------------------------------ AV1 and VP9 */

int vdec_chroma_of(int subx, int suby) { return subx && suby ? 1 : subx && !suby ? 2 : !subx && !suby ? 3 : 0; }

/* (re)builds the session when the stream's shape changed. A new shape starts at a key frame: its references are dropped, but pictures the
 * application still holds are not ours to take away. */
int vdec_fc_ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int film_grain, char *why, size_t wl)
{
    if (d->have_stream && d->cw == cw && d->ch == ch && d->depth == depth && d->chroma == chroma && d->profile_std == std_profile && d->film_grain == film_grain) return 0;
    if (d->have_stream) {
        for (int i = 0; i < d->fdpb.nslots; i++)
            if (d->fdpb.held[i]) { say(why, wl, "the stream's format changed: flush and drain every frame first"); return NVG_VIDEO_E_RECONFIG; }
        vdec_session_teardown(d);
    }
    d->cw = cw; d->ch = ch; d->depth = depth; d->chroma = chroma; d->profile_std = std_profile; d->film_grain = film_grain;
    d->crop_x = d->crop_y = 0; d->crop_w = cw; d->crop_h = ch;
    int rc = vdec_build_session(d, why, wl);
    if (rc) { vdec_session_teardown(d); return rc; }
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
    int rc = vdec_ensure_bitstream(d, *range, why, wl);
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
    rc = vdec_submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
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

int vdec_fc_sample_av1(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
{
    if (!d->tu) { d->tu = malloc(sizeof *d->tu); if (!d->tu) return NVG_VIDEO_E_NOMEM; }
    int rc = nvg_av1_parse_tu(&d->av1, sample, n, d->tu, NULL, NULL);
    if (rc) return map_av1_err(rc, why, wl);
    const nvg_av1_seq *sq = &d->av1.seq;
    if (!sq->valid) { say(why, wl, "no AV1 sequence header yet"); return NVG_VIDEO_E_STATE; }
    if (d->tu->npics == 0) return 0;
    if (sq->mono) { say(why, wl, "monochrome AV1 is not decoded yet"); return NVG_VIDEO_E_UNSUPPORTED; }
    if (vdec_chroma_of(sq->subx, sq->suby) != 1 || sq->bit_depth > 10) { say(why, wl, "AV1 %d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", sq->bit_depth, sq->subx ? "4:2:2" : "4:4:4"); return NVG_VIDEO_E_UNSUPPORTED; }
    if ((sq->op_idc >> 8) & 0xe) { say(why, wl, "AV1 with several spatial layers is not decoded"); return NVG_VIDEO_E_UNSUPPORTED; }
    rc = vdec_fc_ensure_session(d, sq->max_w, sq->max_h, sq->bit_depth, 1, sq->profile, sq->film_grain_present, why, wl);
    if (rc) return rc;
    if (d->tu->seq_new) d->params_dirty = 1;
    if (d->params_dirty && (rc = vdec_rebuild_params(d, why, wl))) return rc;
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
    int chroma = vdec_chroma_of(h->subx, h->suby);
    if (chroma != 1 || h->bit_depth > 10) { say(why, wl, "VP9 %d-bit %s is not decoded: only 8 and 10-bit 4:2:0 can be read back", h->bit_depth, chroma == 3 ? "4:4:4" : chroma == 2 ? "4:2:2" : "4:4:0"); return NVG_VIDEO_E_UNSUPPORTED; }
    int intra = h->key || h->intra_only, rc;
    if (intra || !d->have_stream) rc = vdec_fc_ensure_session(d, h->width, h->height, h->bit_depth, 1, h->pic.profile, 0, why, wl);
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
    rc = vdec_submit_decode(d, &di, begin_slot, (uint32_t)nref + 1, why, wl);
    nvg_fdpb_done(&d->fdpb, cur);
    if (rc) return rc;
    d->slot_w[cur] = h->width; d->slot_h[cur] = h->height; d->slot_out[cur] = (uint8_t)d->distinct;
    nvg_fdpb_refresh(&d->fdpb, (unsigned)h->refresh_flags, cur);
    if (h->show_frame) return fc_emit(d, cur, h->width, h->height, user, out, nout, why, wl);
    return 0;
}

int vdec_fc_sample_vp9(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl)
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
