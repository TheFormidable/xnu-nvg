/* NVGVideo: reading a decoded frame back (copy, or into imported host pages). GPL-3.0-only. */
#define _GNU_SOURCE
#include "nvg_vdec_priv.h"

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
        vdec_buf_destroy(d, &d->stage);
        int rc = vdec_buf_create(d, &d->stage, need, VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0, 1, why, wl);
        if (rc) return rc;
    }
    int sep = d->distinct && (!d->frame_codec || d->slot_out[f->slot]);
    VkImage img = sep ? d->out_img : d->dpb_img;
    VkImageLayout rest = sep ? VK_IMAGE_LAYOUT_VIDEO_DECODE_DST_KHR : VK_IMAGE_LAYOUT_VIDEO_DECODE_DPB_KHR;
    VkCommandBuffer cb = d->cmd;
    v->vk.ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    v->vk.BeginCommandBuffer(cb, &cbi);
    vdec_img_barrier(d, cb, img, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR,
                VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy reg[2] = {
        { 0, 0, 0, { VK_IMAGE_ASPECT_PLANE_0_BIT, 0, (uint32_t)f->slot, 1 }, { 0, 0, 0 }, { d->img_w, d->img_h, 1 } },
        { p1_off, 0, 0, { VK_IMAGE_ASPECT_PLANE_1_BIT, 0, (uint32_t)f->slot, 1 }, { 0, 0, 0 }, { d->img_w / 2, d->img_h / vdiv, 1 } } };
    v->vk.CmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->stage.b, 2, reg);
    vdec_img_barrier(d, cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR, VK_ACCESS_2_VIDEO_DECODE_READ_BIT_KHR | VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR);
    v->vk.EndCommandBuffer(cb);
    int rc = vdec_submit_wait(d, cb, why, wl);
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

void vdec_host_drop(nvg_vdec *d, struct hostimp *h)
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
    if (key && !h) { vdec_host_drop(d, lru); h = lru; }   /* the least recently used buffer lets go of its pages */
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
    vdec_img_barrier(d, cb, img, rest, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_VIDEO_DECODE_BIT_KHR,
                VK_ACCESS_2_VIDEO_DECODE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy reg[2] = {
        { s0 - lo, (uint32_t)(stride[0] / bps), 0, { VK_IMAGE_ASPECT_PLANE_0_BIT, 0, (uint32_t)f->slot, 1 },
          { (int32_t)d->crop_x, (int32_t)d->crop_y, 0 }, { f->width, f->height, 1 } },
        { s1 - lo, (uint32_t)(stride[1] / (2 * bps)), 0, { VK_IMAGE_ASPECT_PLANE_1_BIT, 0, (uint32_t)f->slot, 1 },
          { (int32_t)(d->crop_x / 2), (int32_t)(d->crop_y / vdiv), 0 }, { cw, chh, 1 } } };
    v->vk.CmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, 2, reg);
    vdec_img_barrier(d, cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rest, (uint32_t)f->slot, 1, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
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
    rc = vdec_submit_wait(d, cb, why, wl);    /* the writes are in the pages when the fence signals (coherent memory) */
    if (!h) vdec_host_drop(d, &d->host_tmp);
    else if (!rc && cn && (!memcmp(dst[0], canary[0], cn) || !memcmp(dst[1], canary[1], cn))) {
        vdec_host_drop(d, h);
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
