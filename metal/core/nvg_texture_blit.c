/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core textures package: blits that involve textures, generateMipmaps, and the compute encoder's textures and
 * samplers (nvg_texture.h, nvg_texture_ext.h). Each blit is a barrier point of its own (nvg_hz): copies read in
 * TRANSFER_SRC and write in TRANSFER_DST; shader access is GENERAL. A refused blit records the reason in the command
 * buffer (MTLCommandBufferStatusError at commit), nothing is approximated. */
#include "nvg_texture_pkg.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static struct tdev *tdc(struct nvg_cmd *c)
{
    struct tdev *td = nvg_tex_dev(c->d);
    if (!td) nvg_cmd_fail(c, VK_ERROR_INITIALIZATION_FAILED, "textures: the driver lacks an image entry point, or no memory");
    return td;
}

/* the aspect of a buffer <-> texture copy, and its bytes per texel block in the buffer */
static int copy_aspect(struct nvg_cmd *c, const struct nvg_texture *t, uint32_t options, VkImageAspectFlags *as, uint32_t *bpb)
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    int dep = (f->flags & NVG_TEXFMT_DEPTH) != 0, sten = (f->flags & (NVG_TEXFMT_STENCIL | NVG_TEXFMT_STENCIL_VIEW)) != 0;
    if (dep && sten && !(f->flags & NVG_TEXFMT_STENCIL_VIEW)) {
        if (options == NVG_BLIT_DEPTH_FROM_DEPTH_STENCIL) { *as = VK_IMAGE_ASPECT_DEPTH_BIT; *bpb = 4; return 0; }
        if (options == NVG_BLIT_STENCIL_FROM_DEPTH_STENCIL) { *as = VK_IMAGE_ASPECT_STENCIL_BIT; *bpb = 1; return 0; }
        nvg_cmd_fail(c, -1, "a buffer copy of %s needs MTLBlitOptionDepthFromDepthStencil or StencilFromDepthStencil", f->name);
        return -1;
    }
    if (options) { nvg_cmd_fail(c, -1, "blit option %u on %s, which is not a depth-stencil format", options, f->name); return -1; }
    if (f->flags & NVG_TEXFMT_STENCIL_VIEW) { *as = VK_IMAGE_ASPECT_STENCIL_BIT; *bpb = 1; return 0; }
    *as = dep ? VK_IMAGE_ASPECT_DEPTH_BIT : sten ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    *bpb = f->bytes_per_block;
    return 0;
}

/* Metal sizes a block-compressed region in whole blocks, so a region of a level smaller than a block (BC3 mip 2x2 copied
 * as 4x4) or one that ends in a partial block at the edge is legal and runs past the level by less than a block. Vulkan
 * wants such an extent cut at the level's edge (VkBufferImageCopy/VkImageCopy: offset+extent equal to the subresource
 * size), so v gets the size Vulkan is given: s cut at the edge, the same blocks. */
static int region_in(struct nvg_cmd *c, const struct nvg_texture *t, uint32_t slice, uint32_t mip, const uint32_t o[3], const uint32_t s[3],
                     uint32_t v[3])
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    uint32_t sl = t->desc.type == NVG_TEX_3D ? 1 : t->layers;
    uint32_t w = nvg_tex_dim(t->desc.width, mip), h = nvg_tex_dim(t->desc.height, mip);
    uint32_t d = t->desc.type == NVG_TEX_3D ? nvg_tex_dim(t->desc.depth, mip) : 1;
    v[0] = s[0]; v[1] = s[1]; v[2] = s[2];
    if (f->block_w > 1 && mip < t->mips && o[0] < w && o[1] < h) {
        uint32_t bw = (w + f->block_w - 1) / f->block_w * f->block_w, bh = (h + f->block_h - 1) / f->block_h * f->block_h;
        if (s[0] > w - o[0] && s[0] <= bw - o[0]) v[0] = w - o[0];
        if (s[1] > h - o[1] && s[1] <= bh - o[1]) v[1] = h - o[1];
    }
    if (mip >= t->mips || slice >= sl || o[0] > w || v[0] > w - o[0] || o[1] > h || v[1] > h - o[1] || o[2] > d || s[2] > d - o[2]) {
        nvg_cmd_fail(c, -1, "blit region (%u,%u,%u)+(%u,%u,%u) at level %u slice %u outside %s %ux%ux%u", o[0], o[1], o[2], s[0], s[1],
                     s[2], mip, slice, f->name, w, h, d);
        return -1;
    }
    if (f->block_w > 1 && (o[0] % f->block_w || o[1] % f->block_h || ((o[0] + v[0]) % f->block_w && o[0] + v[0] != w) ||
                           ((o[1] + v[1]) % f->block_h && o[1] + v[1] != h))) {
        nvg_cmd_fail(c, -1, "blit region of %s is not whole blocks", f->name);
        return -1;
    }
    return 0;
}

/* Vulkan copies must name the aspects separately, use legal transfer usages,
 * and have no overlapping regions of the same VkImage (including Metal views): copy_overlapping. */
static int transfer_usage(struct nvg_cmd *c, const struct nvg_texture *t, VkImageUsageFlags usage)
{
    if ((tpkg(t)->usage & usage) == usage) return 0;
    nvg_cmd_fail(c, -1, "texture %s lacks requested Vulkan transfer usage", tpkg(t)->fmt.name);
    return -1;
}
static int image_copy_compatible(struct nvg_cmd *c, const struct nvg_texture *src, const struct nvg_texture *dst)
{
    const VkImageAspectFlags as = nvg_tex_aspect(src);
    if ((as & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) && src->format != dst->format) {
        nvg_cmd_fail(c, -1, "depth/stencil copy requires matching Vulkan formats");
        return -1;
    }
    const uint32_t st = tpkg(src)->root->desc.type, dt = tpkg(dst)->root->desc.type;
    const int sdim = st == NVG_TEX_3D ? 3 : (st == NVG_TEX_1D || st == NVG_TEX_1D_ARRAY) ? 1 : 2;
    const int ddim = dt == NVG_TEX_3D ? 3 : (dt == NVG_TEX_1D || dt == NVG_TEX_1D_ARRAY) ? 1 : 2;
    if (sdim != ddim) {
        nvg_cmd_fail(c, -1, "copy between different Vulkan image dimensions");
        return -1;
    }
    return transfer_usage(c, src, VK_IMAGE_USAGE_TRANSFER_SRC_BIT) ||
           transfer_usage(c, dst, VK_IMAGE_USAGE_TRANSFER_DST_BIT) ? -1 : 0;
}
static int regions_overlap(const uint32_t a[3], const uint32_t b[3], const uint32_t size[3])
{
    for (unsigned i = 0; i < 3; i++)
        if ((uint64_t)a[i] + size[i] <= b[i] || (uint64_t)b[i] + size[i] <= a[i]) return 0;
    return 1;
}

static int nvg_cmd_keep_buffer(struct nvg_cmd *c, struct nvg_buffer *b);
/* ---- texture <-> texture -------------------------------------------------------------------------------------------- */
/* Vulkan has no overlapping copy inside an image; Apple's drivers move the old texels, and an app that shifts its atlas
 * relies on it. The region goes out to a buffer of the command buffer's own and back in. */
static void copy_overlapping(struct nvg_cmd *c, struct tdev *td, struct nvg_texture *t, uint32_t slice, uint32_t mip,
                             const uint32_t so[3], const uint32_t dof[3], const uint32_t ext[3])
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    const VkImageAspectFlags all = nvg_tex_aspect(t);
    const int both = all == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
    const uint64_t texels = (uint64_t)((ext[0] + f->block_w - 1) / f->block_w) * ((ext[1] + f->block_h - 1) / f->block_h) * ext[2];
    const uint64_t first = texels * (both ? 4 : f->bytes_per_block);
    struct nvg_buffer *via = NULL;
    if (nvg_buffer_create(c->d, both ? first + texels : first, NVG_STORAGE_PRIVATE, &via) || !via) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "overlapping copy: no memory for the %llu bytes in between", (unsigned long long)first);
        return;
    }
    if (nvg_cmd_keep_buffer(c, via)) return;
    VkBufferImageCopy r[2];
    const uint32_t count = both ? 2 : 1;
    for (uint32_t i = 0; i < count; i++)
        r[i] = (VkBufferImageCopy){ i ? first : 0, 0, 0,
            { both ? (i ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT) : all, nvg_tex_mip(t, mip), nvg_tex_layer(t, slice), 1 },
            { (int32_t)so[0], (int32_t)so[1], (int32_t)so[2] }, { ext[0], ext[1], ext[2] } };
    struct nvg_hz_use u[2] = {
        nvg_texture_use(t, mip, 1, slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
        { via->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, 2)) return;
    td->vk.CmdCopyImageToBuffer(nvg_cb_vk(c->cb), t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, via->buffer, count, r);
    struct nvg_hz_use w[2] = {
        { via->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 },
        nvg_texture_use(t, mip, 1, slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
    if (nvg_cmd_point(c, w, 2)) return;
    for (uint32_t i = 0; i < count; i++) r[i].imageOffset = (VkOffset3D){ (int32_t)dof[0], (int32_t)dof[1], (int32_t)dof[2] };
    td->vk.CmdCopyBufferToImage(nvg_cb_vk(c->cb), via->buffer, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, r);
}

void nvg_blit_copy_texture(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip,
                           const uint32_t so[3], const uint32_t size[3], struct nvg_texture *dst, uint32_t dst_slice,
                           uint32_t dst_mip, const uint32_t dof[3])
{
    struct tdev *td;
    if (c->error || !(td = tdc(c))) return;
    if (!src || !dst) { nvg_cmd_fail(c, -1, "copy with no texture"); return; }
    nvg_tex_pin(c, src); nvg_tex_pin(c, dst);
    const struct nvg_texfmt *fs = &tpkg(src)->fmt, *fd = &tpkg(dst)->fmt;
    if ((fs->flags | fd->flags) & NVG_TEXFMT_Y422) { nvg_cmd_fail(c, -1, "a copy of a 4:2:2 texture: its packed bytes live beside the image (replaceRegion, getBytes)"); return; }
    if (fs->bytes_per_block != fd->bytes_per_block || fs->block_w != fd->block_w || fs->block_h != fd->block_h) {
        nvg_cmd_fail(c, -1, "copy between %s and %s: texels of different sizes", fs->name, fd->name); return;
    }
    if (src->desc.sample_count != dst->desc.sample_count) { nvg_cmd_fail(c, -1, "copy between different sample counts"); return; }
    uint32_t ve[3], vd[3];
    if (nvg_tex_aspect(src) != nvg_tex_aspect(dst)) { nvg_cmd_fail(c, -1, "copy between %s and %s: different aspects", fs->name, fd->name); return; }
    if (image_copy_compatible(c, src, dst) ||
        region_in(c, src, src_slice, src_mip, so, size, ve) || region_in(c, dst, dst_slice, dst_mip, dof, size, vd)) return;
    if (!size[0] || !size[1] || !size[2]) return;
    /* Vulkan has one extent for both ends: a partial block cut at the edge of one level only (a full block of a large level
     * into a level smaller than a block) has none that is legal at both */
    if (ve[0] != vd[0] || ve[1] != vd[1]) {
        nvg_cmd_fail(c, -1, "copy of %s: a partial block that ends at the edge of only one of the two levels", fs->name);
        return;
    }
    const uint32_t *ext = ve;
    uint32_t sm = nvg_tex_mip(src, src_mip), sl = nvg_tex_layer(src, src_slice);
    uint32_t dm = nvg_tex_mip(dst, dst_mip), dl = nvg_tex_layer(dst, dst_slice);
    int same = src->image == dst->image && sm == dm && sl == dl;
    if (same && regions_overlap(so, dof, size)) { copy_overlapping(c, td, src, src_slice, src_mip, so, dof, ext); return; }
    if (same) {   /* one subresource, apart: both ends in GENERAL */
        struct nvg_hz_use u = nvg_texture_use(src, src_mip, 1, src_slice, 1, NVG_STAGE_TRANSFER,
                                              NVG_ACCESS_TRANSFER_READ | NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_GENERAL);
        if (nvg_cmd_point(c, &u, 1)) return;
    } else {
        struct nvg_hz_use u[2] = {
            nvg_texture_use(src, src_mip, 1, src_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
            nvg_texture_use(dst, dst_mip, 1, dst_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
        if (nvg_cmd_point(c, u, 2)) return;
    }
    VkImageAspectFlags as = nvg_tex_aspect(src);
    VkImageCopy r = { { as, sm, sl, 1 }, { (int32_t)so[0], (int32_t)so[1], (int32_t)so[2] },
                      { as, dm, dl, 1 }, { (int32_t)dof[0], (int32_t)dof[1], (int32_t)dof[2] }, { ext[0], ext[1], ext[2] } };
    VkImageCopy copies[2] = { r, r };
    uint32_t count = 1;
    if (as == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
        copies[0].srcSubresource.aspectMask = copies[0].dstSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        copies[1].srcSubresource.aspectMask = copies[1].dstSubresource.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
        count = 2;
    }
    td->vk.CmdCopyImage(nvg_cb_vk(c->cb), src->image, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        dst->image, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, copies);
}

/* one aspect (depth or stencil) of a level and slice between a texture that has only it and one that has both (the
 * stand-in of a pass whose depth and stencil are different textures, nvg_render_begin). Vulkan copies images only between
 * size-compatible formats, so the aspect goes through `via` (at least width * height * 4 bytes, the caller keeps it until
 * the command buffer completes): image to buffer with that aspect, buffer to image */
void nvg_blit_copy_aspect(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip, struct nvg_texture *dst,
                          uint32_t dst_slice, uint32_t dst_mip, int stencil, uint32_t width, uint32_t height, const struct nvg_buffer *via)
{
    struct tdev *td;
    if (c->error || !(td = tdc(c))) return;
    if (!src || !dst || !via || src->image == dst->image) { nvg_cmd_fail(c, -1, "aspect copy needs two textures and a buffer"); return; }
    nvg_tex_pin(c, src); nvg_tex_pin(c, dst);
    const VkImageAspectFlags as = stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
    if (!(nvg_tex_aspect(src) & as) || !(nvg_tex_aspect(dst) & as)) { nvg_cmd_fail(c, -1, "aspect copy: a texture without that aspect"); return; }
    if (!width || !height) return;
    if (via->length < (uint64_t)width * height * 4) { nvg_cmd_fail(c, -1, "aspect copy: the buffer is too small"); return; }
    struct nvg_hz_use u[2] = {
        nvg_texture_use(src, src_mip, 1, src_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
        { via->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, 2)) return;
    VkBufferImageCopy r = { 0, 0, 0, { as, nvg_tex_mip(src, src_mip), nvg_tex_layer(src, src_slice), 1 }, { 0, 0, 0 }, { width, height, 1 } };
    td->vk.CmdCopyImageToBuffer(nvg_cb_vk(c->cb), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, via->buffer, 1, &r);
    struct nvg_hz_use w[2] = {
        { via->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, 0 },
        nvg_texture_use(dst, dst_mip, 1, dst_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
    if (nvg_cmd_point(c, w, 2)) return;
    r.imageSubresource = (VkImageSubresourceLayers){ as, nvg_tex_mip(dst, dst_mip), nvg_tex_layer(dst, dst_slice), 1 };
    td->vk.CmdCopyBufferToImage(nvg_cb_vk(c->cb), via->buffer, dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
}

void nvg_blit_copy_texture_all(struct nvg_cmd *c, struct nvg_texture *src, struct nvg_texture *dst)
{
    struct tdev *td;
    if (c->error || !(td = tdc(c))) return;
    if (src && dst) { nvg_tex_pin(c, src); nvg_tex_pin(c, dst); }
    if (!src || !dst || src->image == dst->image) { nvg_cmd_fail(c, -1, "copyFromTexture:toTexture: needs two different textures"); return; }
    const struct nvg_texfmt *fs = &tpkg(src)->fmt, *fd = &tpkg(dst)->fmt;
    if ((fs->flags | fd->flags) & NVG_TEXFMT_Y422) { nvg_cmd_fail(c, -1, "a copy of a 4:2:2 texture: its packed bytes live beside the image (replaceRegion, getBytes)"); return; }
    uint32_t mips = src->mips < dst->mips ? src->mips : dst->mips;
    uint32_t sl = src->desc.type == NVG_TEX_3D ? 1 : src->layers, dl = dst->desc.type == NVG_TEX_3D ? 1 : dst->layers;
    if (fs->bytes_per_block != fd->bytes_per_block || fs->block_w != fd->block_w || fs->block_h != fd->block_h || src->desc.sample_count != dst->desc.sample_count ||
        sl != dl || src->desc.width != dst->desc.width || src->desc.height != dst->desc.height || src->desc.depth != dst->desc.depth ||
        nvg_tex_aspect(src) != nvg_tex_aspect(dst)) {
        nvg_cmd_fail(c, -1, "copyFromTexture:toTexture: the textures differ in size, slices, samples or texel size"); return;
    }
    if (image_copy_compatible(c, src, dst)) return;
    struct nvg_hz_use u[2] = {
        nvg_texture_use(src, 0, mips, 0, sl, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
        nvg_texture_use(dst, 0, mips, 0, dl, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
    if (nvg_cmd_point(c, u, 2)) return;
    VkImageAspectFlags as = nvg_tex_aspect(src);
    VkImageCopy r[16];
    for (uint32_t m0 = 0; m0 < mips; m0 += 16) {
        uint32_t k = 0;
        for (uint32_t m = m0; m < mips && k < 16; m++, k++)
            r[k] = (VkImageCopy){ { as, nvg_tex_mip(src, m), nvg_tex_layer(src, 0), sl }, { 0, 0, 0 },
                                  { as, nvg_tex_mip(dst, m), nvg_tex_layer(dst, 0), dl }, { 0, 0, 0 },
                                  { nvg_tex_dim(src->desc.width, m), nvg_tex_dim(src->desc.height, m),
                                    src->desc.type == NVG_TEX_3D ? nvg_tex_dim(src->desc.depth, m) : 1 } };
        if (as == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
            for (uint32_t i = 0; i < k; i++)
                r[i].srcSubresource.aspectMask = r[i].dstSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            td->vk.CmdCopyImage(nvg_cb_vk(c->cb), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->image,
                                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, k, r);
            for (uint32_t i = 0; i < k; i++)
                r[i].srcSubresource.aspectMask = r[i].dstSubresource.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
        }
        td->vk.CmdCopyImage(nvg_cb_vk(c->cb), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->image,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, k, r);
    }
}

/* ---- buffer <-> texture --------------------------------------------------------------------------------------------- */
static int buffer_copy_(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, uint64_t bpr, uint64_t bpi, const uint32_t s[3],
                       struct nvg_texture *t, uint32_t slice, uint32_t mip, const uint32_t o[3], uint32_t options, int to_texture,
                       VkBufferImageCopy *out, uint64_t *step)
{
    *step = 0;
    if (c->error || !tdc(c)) return -1;
    if (!b || !t) { nvg_cmd_fail(c, -1, "buffer copy with no buffer or texture"); return -1; }
    nvg_tex_pin(c, t);   /* the image stays until this command buffer is done */
    struct nvg_texfmt f8 = tpkg(t)->fmt;
    if (f8.flags & NVG_TEXFMT_Y422) {
        if (!(options & NVG_BLIT_Y422_SAMPLES) || !to_texture) {
            nvg_cmd_fail(c, -1, "a blit of %s's packed bytes: the texture holds RGBA8 samples made from them by the CPU (replaceRegion, getBytes)", f8.name);
            return -1;
        }
        f8.block_w = f8.block_h = 1; f8.bytes_per_block = 4;   /* the package's own RGBA8 rows */
    }
    options &= ~NVG_BLIT_Y422_SAMPLES;
    VkImageAspectFlags as; uint32_t bpb, v[3];
    if (transfer_usage(c, t, to_texture ? VK_IMAGE_USAGE_TRANSFER_DST_BIT : VK_IMAGE_USAGE_TRANSFER_SRC_BIT) ||
        copy_aspect(c, t, options, &as, &bpb) || region_in(c, t, slice, mip, o, s, v)) return -1;
    const struct nvg_texfmt *f = &f8;
    if (t->desc.sample_count > 1) { nvg_cmd_fail(c, -1, "a buffer copy of a multisample texture"); return -1; }
    uint64_t row = (((uint64_t)s[0] + f->block_w - 1) / f->block_w) * bpb;
    uint64_t rows = ((uint64_t)s[1] + f->block_h - 1) / f->block_h;
    if (!bpb) { nvg_cmd_fail(c, -1, "invalid buffer copy texel size"); return -1; }
    uint32_t salign = (as & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) ? 4 : bpb;
    if (bpr < row || bpr % bpb || off % salign || off % bpb) {
        nvg_cmd_fail(c, -1, "buffer copy of %s: bytesPerRow %llu or offset %llu not a whole number of texels (or %u-aligned)", f->name,
                     (unsigned long long)bpr, (unsigned long long)off, salign);
        return -1;
    }
    if (!bpb || !bpr || !rows || bpr / bpb > UINT32_MAX / f->block_w ||
        rows > UINT64_MAX / bpr) {
        nvg_cmd_fail(c, -1, "buffer image copy row layout exceeds Vulkan limits"); return -1;
    }
    /* Metal only asks bytesPerImage >= bytesPerRow * rows (a 33^3 LUT with 132-byte rows and images padded to 4368);
     * VkBufferImageCopy counts the image stride in whole rows, so any other stride goes as one region per depth slice. */
    const int per_slice = s[2] > 1 && (bpi % bpr || bpi / bpr > UINT32_MAX / f->block_h);
    if (s[2] > 1 && (bpi < bpr * rows || (per_slice && (bpi % bpb || bpi % salign)))) {
        nvg_cmd_fail(c, -1, "buffer copy of %s: bytesPerImage %llu is smaller than the image or not a whole number of texels", f->name, (unsigned long long)bpi);
        return -1;
    }
    const uint64_t tail = (rows - 1) * bpr + row;
    if (s[2] > 1 && bpi > (UINT64_MAX - tail) / (s[2] - 1u)) {
        nvg_cmd_fail(c, -1, "buffer image copy extent overflow"); return -1;
    }
    uint64_t need = (s[2] - 1u) * bpi + tail;
    if (off > b->length || need > b->length - off) {
        nvg_cmd_fail(c, -1, "buffer copy of %llu bytes at %llu past the buffer (%llu)", (unsigned long long)need, (unsigned long long)off,
                     (unsigned long long)b->length);
        return -1;
    }
    struct nvg_hz_use u[2] = {
        { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, to_texture ? NVG_ACCESS_TRANSFER_READ : NVG_ACCESS_TRANSFER_WRITE, 0 },
        nvg_texture_use(t, mip, 1, slice, 1, NVG_STAGE_TRANSFER, to_texture ? NVG_ACCESS_TRANSFER_WRITE : NVG_ACCESS_TRANSFER_READ,
                        to_texture ? NVG_LAYOUT_TRANSFER_DST : NVG_LAYOUT_TRANSFER_SRC) };
    if (nvg_cmd_point(c, u, 2)) return -1;
    *out = (VkBufferImageCopy){ off, (uint32_t)(bpr / bpb * f->block_w), s[2] > 1 && !per_slice ? (uint32_t)(bpi / bpr * f->block_h) : 0,
                                { as, nvg_tex_mip(t, mip), nvg_tex_layer(t, slice), 1 }, { (int32_t)o[0], (int32_t)o[1], (int32_t)o[2] },
                                { v[0], v[1], v[2] } };
    if (per_slice) *step = bpi;
    return 0;
}

/* C-110: a refusal names the copy, the texture's format and size, its level and slice, the region and the buffer */
static int buffer_copy(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, uint64_t bpr, uint64_t bpi, const uint32_t s[3],
                       struct nvg_texture *t, uint32_t slice, uint32_t mip, const uint32_t o[3], uint32_t options, int to_texture,
                       VkBufferImageCopy *out, uint64_t *step)
{
    const int before = c->error != 0;
    int r = buffer_copy_(c, b, off, bpr, bpi, s, t, slice, mip, o, options, to_texture, out, step);
    if (r && !before && c->error && b && t) {
        size_t n = strlen(c->text);
        snprintf(c->text + n, sizeof c->text - n, " [%s %s %ux%ux%u level %u slice %u, region (%u,%u,%u)+(%u,%u,%u), buffer %llu bytes]",
                 to_texture ? "copyFromBuffer:toTexture:" : "copyFromTexture:toBuffer:", tpkg(t)->fmt.name, t->desc.width,
                 t->desc.height, t->desc.depth, mip, slice, o[0], o[1], o[2], s[0], s[1], s[2], (unsigned long long)b->length);
    }
    return r;
}

void nvg_blit_buffer_to_texture_opt(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t offset, uint64_t bpr, uint64_t bpi,
                                    const uint32_t size[3], struct nvg_texture *dst, uint32_t slice, uint32_t mip,
                                    const uint32_t origin[3], uint32_t options)
{
    VkBufferImageCopy r; uint64_t step;
    if (!size[0] || !size[1] || !size[2]) return;
    if (buffer_copy(c, src, offset, bpr, bpi, size, dst, slice, mip, origin, options, 1, &r, &step)) return;
    const uint32_t n = step ? r.imageExtent.depth : 1;
    if (step) r.imageExtent.depth = 1;
    for (uint32_t z = 0; z < n; z++, r.bufferOffset += step, r.imageOffset.z++)
        nvg_tex_dev(c->d)->vk.CmdCopyBufferToImage(nvg_cb_vk(c->cb), src->buffer, dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
}
void nvg_blit_texture_to_buffer_opt(struct nvg_cmd *c, struct nvg_texture *src, uint32_t slice, uint32_t mip, const uint32_t origin[3],
                                    const uint32_t size[3], const struct nvg_buffer *dst, uint64_t offset, uint64_t bpr, uint64_t bpi,
                                    uint32_t options)
{
    VkBufferImageCopy r; uint64_t step;
    if (!size[0] || !size[1] || !size[2]) return;
    if (buffer_copy(c, dst, offset, bpr, bpi, size, src, slice, mip, origin, options, 0, &r, &step)) return;
    const uint32_t n = step ? r.imageExtent.depth : 1;
    if (step) r.imageExtent.depth = 1;
    for (uint32_t z = 0; z < n; z++, r.bufferOffset += step, r.imageOffset.z++)
        nvg_tex_dev(c->d)->vk.CmdCopyImageToBuffer(nvg_cb_vk(c->cb), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->buffer, 1, &r);
}
void nvg_blit_buffer_to_texture(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t offset, uint64_t bpr, uint64_t bpi,
                                const uint32_t size[3], struct nvg_texture *dst, uint32_t slice, uint32_t mip, const uint32_t origin[3])
{
    nvg_blit_buffer_to_texture_opt(c, src, offset, bpr, bpi, size, dst, slice, mip, origin, 0);
}
void nvg_blit_texture_to_buffer(struct nvg_cmd *c, struct nvg_texture *src, uint32_t slice, uint32_t mip, const uint32_t origin[3],
                                const uint32_t size[3], const struct nvg_buffer *dst, uint64_t offset, uint64_t bpr, uint64_t bpi)
{
    nvg_blit_texture_to_buffer_opt(c, src, slice, mip, origin, size, dst, offset, bpr, bpi, 0);
}

/* ---- generateMipmaps --------------------------------------------------------------------------------------------- */
/* Each level from the one above with a linear filter (vkCmdBlitImage), every slice at once; a barrier point per level. */
void nvg_blit_generate_mipmaps(struct nvg_cmd *c, struct nvg_texture *t)
{
    struct tdev *td;
    if (c->error || !(td = tdc(c))) return;
    if (!t) { nvg_cmd_fail(c, -1, "generateMipmaps with no texture"); return; }
    nvg_tex_pin(c, t);
    if (transfer_usage(c, t, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return;
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    const uint32_t need = 0x400 | 0x800 | 0x1000;   /* BLIT_SRC, BLIT_DST, SAMPLED_IMAGE_FILTER_LINEAR */
    if ((f->features & need) != need || (f->flags & (NVG_TEXFMT_COMPRESSED | NVG_TEXFMT_DEPTH | NVG_TEXFMT_STENCIL | NVG_TEXFMT_INTEGER)) ||
        t->desc.sample_count > 1) {
        nvg_cmd_fail(c, -1, "generateMipmaps on %s: needs a filterable, uncompressed color format the driver can blit", f->name);
        return;
    }
    uint32_t layers = t->desc.type == NVG_TEX_3D ? 1 : t->layers;
    VkImageAspectFlags as = VK_IMAGE_ASPECT_COLOR_BIT;
    for (uint32_t m = 1; m < t->mips; m++) {
        struct nvg_hz_use u[2] = {
            nvg_texture_use(t, m - 1, 1, 0, layers, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
            nvg_texture_use(t, m, 1, 0, layers, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
        if (nvg_cmd_point(c, u, 2)) return;
        int is3d = t->desc.type == NVG_TEX_3D;
        VkImageBlit b = { { as, nvg_tex_mip(t, m - 1), nvg_tex_layer(t, 0), layers },
                          { { 0, 0, 0 }, { (int32_t)nvg_tex_dim(t->desc.width, m - 1), (int32_t)nvg_tex_dim(t->desc.height, m - 1),
                                           is3d ? (int32_t)nvg_tex_dim(t->desc.depth, m - 1) : 1 } },
                          { as, nvg_tex_mip(t, m), nvg_tex_layer(t, 0), layers },
                          { { 0, 0, 0 }, { (int32_t)nvg_tex_dim(t->desc.width, m), (int32_t)nvg_tex_dim(t->desc.height, m),
                                           is3d ? (int32_t)nvg_tex_dim(t->desc.depth, m) : 1 } } };
        td->vk.CmdBlitImage(nvg_cb_vk(c->cb), t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->image,
                            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    }
}

/* A 1:1 copy of one level and slice that converts between colour formats (vkCmdBlitImage: sRGB decoded and encoded):
 * the tile functions' twins of attachments that cannot be storage images themselves. */
void nvg_blit_convert(struct nvg_cmd *c, struct nvg_texture *src, uint32_t src_slice, uint32_t src_mip, struct nvg_texture *dst,
                      uint32_t dst_slice, uint32_t dst_mip, uint32_t width, uint32_t height)
{
    struct tdev *td;
    if (c->error || !(td = tdc(c))) return;
    if (!src || !dst || src->image == dst->image) { nvg_cmd_fail(c, -1, "converting copy needs two textures"); return; }
    nvg_tex_pin(c, src); nvg_tex_pin(c, dst);
    if (transfer_usage(c, src, VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || transfer_usage(c, dst, VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return;
    if (!(tpkg(src)->fmt.features & 0x400) || !(tpkg(dst)->fmt.features & 0x800)) {   /* BLIT_SRC, BLIT_DST */
        nvg_cmd_fail(c, -1, "converting copy %s to %s: the driver cannot blit it", tpkg(src)->fmt.name, tpkg(dst)->fmt.name); return;
    }
    struct nvg_hz_use u[2] = {
        nvg_texture_use(src, src_mip, 1, src_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
        nvg_texture_use(dst, dst_mip, 1, dst_slice, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
    if (nvg_cmd_point(c, u, 2)) return;
    VkImageBlit b = { { VK_IMAGE_ASPECT_COLOR_BIT, nvg_tex_mip(src, src_mip), nvg_tex_layer(src, src_slice), 1 },
                      { { 0, 0, 0 }, { (int32_t)width, (int32_t)height, 1 } },
                      { VK_IMAGE_ASPECT_COLOR_BIT, nvg_tex_mip(dst, dst_mip), nvg_tex_layer(dst, dst_slice), 1 },
                      { { 0, 0, 0 }, { (int32_t)width, (int32_t)height, 1 } } };
    td->vk.CmdBlitImage(nvg_cb_vk(c->cb), src->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->image,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
}

/* ---- argument tables: textures and samplers per stage (the device's argument hook, slot NVG_EXT_TEXTURE) ----------- */
struct tstage {
    struct nvg_texture *tex[NVG_BIND_TEXTURE_COUNT];
    const struct nvg_sampler *smp[NVG_BIND_SAMPLER_COUNT];
    uint32_t ntex, nsmp;              /* one past the highest bound index */
    uint32_t nlv;                     /* bound textures with storage views of several levels (nvg_texture_levels_table) */
    uint32_t lv_gen;                  /* changes whenever one of those is bound or unbound */
};
struct tcmd {
    struct tstage st[NVG_LAYOUT_STAGES];
    uint32_t gen;   /* changes with any texture binding (the hook's stamp) */
    VkDescriptorImageInfo ii[NVG_BIND_TEXTURE_COUNT * 2 + NVG_BIND_SAMPLER_COUNT];   /* infos of the last writes */
    VkBufferView bv[NVG_BIND_TEXTURE_COUNT * 2];   /* texel buffer views of the last writes */
    struct nvg_sampler **kept; size_t nkept, capkept;   /* nvg_cmd_keep_sampler: released when the GPU is done */
    struct nvg_buffer **via; size_t nvia, capvia;       /* copy_overlapping's buffers, the same way */
};
static void *tcmd_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct tcmd)); }
static void tcmd_free(struct nvg_cmd *c, void *p)
{
    struct tcmd *s = p;
    for (size_t i = 0; i < s->nkept; i++) nvg_sampler_destroy(c->d, s->kept[i]);
    free(s->kept);
    for (size_t i = 0; i < s->nvia; i++) nvg_buffer_destroy(c->d, s->via[i]);
    free(s->via);
    free(s);
}
static struct tcmd *tcmd(struct nvg_cmd *c, int make)
{
    struct tcmd *s = nvg_cmd_ext(c, NVG_EXT_TEXTURE, make ? tcmd_make : NULL, tcmd_free);
    if (!s && make) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "texture bindings");
    return s;
}
/* the command buffer owns b from here; -1: it failed and b is gone */
static int nvg_cmd_keep_buffer(struct nvg_cmd *c, struct nvg_buffer *b)
{
    struct tcmd *s = tcmd(c, 1);
    if (!s || nvg_grow((void **)&s->via, &s->capvia, s->nvia + 1, sizeof *s->via)) {
        if (s) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "buffer list");
        nvg_buffer_destroy(c->d, b);
        return -1;
    }
    s->via[s->nvia++] = b;
    return 0;
}
static int stage_ok(struct nvg_cmd *c, int stage)
{
    if (stage >= 0 && stage < NVG_LAYOUT_STAGES) return 1;
    nvg_cmd_fail(c, -1, "texture binding for stage %d", stage);
    return 0;
}

void nvg_stage_set_texture(struct nvg_cmd *c, int stage, uint32_t index, struct nvg_texture *t)
{
    if (!stage_ok(c, stage)) return;
    if (index >= NVG_BIND_TEXTURE_COUNT) { nvg_cmd_fail(c, -1, "texture index %u is past the table (%u)", index, NVG_BIND_TEXTURE_COUNT); return; }
    if (t && !nvg_tex_dev(c->d)) { nvg_cmd_fail(c, VK_ERROR_INITIALIZATION_FAILED, "textures: no device state"); return; }
    nvg_tex_pin(c, t);   /* before any handle of it is read at a draw or dispatch */
    struct tcmd *s = tcmd(c, t != NULL);
    if (!s) return;
    struct tstage *st = &s->st[stage];
    const int was = st->tex[index] && tpkg(st->tex[index])->nslv && tpkg(st->tex[index])->heap_index;
    const int now = t && tpkg(t)->nslv && tpkg(t)->heap_index;
    if (was || now) { st->nlv += now - was; st->lv_gen++; }
    if (st->tex[index] != t) s->gen++;
    st->tex[index] = t;
    if (t && index >= st->ntex) st->ntex = index + 1;
    while (st->ntex && !st->tex[st->ntex - 1]) st->ntex--;
}
void nvg_stage_set_sampler(struct nvg_cmd *c, int stage, uint32_t index, const struct nvg_sampler *sm)
{
    if (!stage_ok(c, stage)) return;
    if (index >= NVG_BIND_SAMPLER_COUNT) { nvg_cmd_fail(c, -1, "sampler index %u is past the table (%u)", index, NVG_BIND_SAMPLER_COUNT); return; }
    struct tcmd *s = tcmd(c, sm != NULL);
    if (!s) return;
    struct tstage *st = &s->st[stage];
    st->smp[index] = sm;
    if (sm && index >= st->nsmp) st->nsmp = index + 1;
    while (st->nsmp && !st->smp[st->nsmp - 1]) st->nsmp--;
}
void nvg_stage_set_static_samplers(struct nvg_cmd *c, int stage, const struct nvg_static_samplers *ss)
{
    if (!stage_ok(c, stage)) return;
    for (uint32_t i = NVG_STATIC_SAMPLER_FIRST; i < NVG_BIND_SAMPLER_COUNT; i++) {
        const struct nvg_sampler *sm = NULL;
        for (uint32_t k = 0; ss && k < ss->n; k++) if (ss->e[k].slot == i) sm = ss->e[k].s;
        nvg_stage_set_sampler(c, stage, i, sm);
    }
}
void nvg_cmd_keep_sampler(struct nvg_cmd *c, struct nvg_sampler *sm)
{
    if (!sm) return;
    struct tcmd *s = tcmd(c, 1);
    if (!s || nvg_grow((void **)&s->kept, &s->capkept, s->nkept + 1, sizeof *s->kept)) {
        if (s) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "sampler list");
        nvg_sampler_destroy(c->d, sm);   /* the command buffer fails: it never reaches the GPU */
        return;
    }
    s->kept[s->nkept++] = sm;
}
/* The levels table: when the stage has a storage texture with several levels bound, a generation that changes with those
 * bindings (0 when it has none), and the upload of the table, the heap index of each slot's texture (u32 per texture
 * slot, 0 = none), whose GPU address goes in address-table entry 31: a shader that picks a storage texture's level by its
 * lod reads it there (air2nvvm). */
uint32_t nvg_texture_levels_gen(struct nvg_cmd *c, int stage)
{
    struct tcmd *s = tcmd(c, 0);
    if (!s || stage < 0 || stage >= NVG_LAYOUT_STAGES || !s->st[stage].nlv) return 0;
    return s->st[stage].lv_gen | 1u;
}
int nvg_texture_levels_table(struct nvg_cmd *c, int stage, uint64_t *addr)
{
    *addr = 0;
    struct tcmd *s = tcmd(c, 0);
    if (!s || stage < 0 || stage >= NVG_LAYOUT_STAGES || !s->st[stage].nlv) return 0;
    const struct tstage *st = &s->st[stage];
    void *cpu; VkBuffer b; uint64_t off; VkDeviceAddress a = 0;
    int r = nvg_cmd_upload(c, 4 * NVG_BIND_TEXTURE_COUNT, 16, &cpu, &b, &off, &a);
    if (r) { nvg_cmd_fail(c, r, "upload memory for the levels table: %d", r); return -1; }
    uint32_t *w = cpu;
    for (uint32_t i = 0; i < NVG_BIND_TEXTURE_COUNT; i++) w[i] = i < st->ntex && st->tex[i] ? tpkg(st->tex[i])->heap_index : 0;
    *addr = a;
    return 0;
}

void nvg_compute_set_texture(struct nvg_cmd *c, uint32_t index, struct nvg_texture *t)
{
    nvg_stage_set_texture(c, NVG_LAYOUT_COMPUTE, index, t);
}
void nvg_compute_set_sampler(struct nvg_cmd *c, uint32_t index, const struct nvg_sampler *sm)
{
    nvg_stage_set_sampler(c, NVG_LAYOUT_COMPUTE, index, sm);
}

static int hk_bound(struct nvg_cmd *c, int stage)
{
    struct tcmd *s = tcmd(c, 0);
    return s && stage >= 0 && stage < NVG_LAYOUT_STAGES && (s->st[stage].ntex || s->st[stage].nsmp);
}
static int hk_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap)
{
    struct tcmd *s = tcmd(c, 0);
    if (!s) return 0;
    const struct tstage *st = &s->st[stage];
    uint64_t sh = stage == NVG_LAYOUT_COMPUTE ? NVG_STAGE_COMPUTE_SHADER
                : stage == NVG_LAYOUT_VERTEX ? NVG_STAGE_VERTEX_SHADER : stage == NVG_LAYOUT_OBJECT ? NVG_STAGE_TASK_SHADER
                : NVG_STAGE_FRAGMENT_SHADER;
    size_t n = 0;
    for (uint32_t i = 0; i < st->ntex; i++) {
        struct nvg_texture *t = st->tex[i];
        if (!t) continue;
        if (n == cap) { nvg_cmd_fail(c, -1, "more texture uses than the device's dispatch takes"); return -1; }
        if (t->desc.type == NVG_TEX_BUFFER) {   /* the buffer's own hazard entry */
            u[n++] = (struct nvg_hz_use){ t->rid, 0, 0, 0, 0, sh, ((t->desc.usage & NVG_TEX_USAGE_READ) ? NVG_ACCESS_SHADER_READ : 0) |
                                          ((t->desc.usage & NVG_TEX_USAGE_WRITE) ? NVG_ACCESS_SHADER_WRITE : 0), 0 };
            continue;
        }
        uint64_t acc = NVG_ACCESS_SHADER_READ | (nvg_texture_storage_view(t) ? NVG_ACCESS_SHADER_WRITE : 0);
        uint32_t layers = t->desc.type == NVG_TEX_3D ? 1 : t->layers;
        u[n++] = nvg_texture_use(t, 0, t->mips, 0, layers, sh, acc, NVG_LAYOUT_GENERAL);
    }
    return (int)n;
}
static int hk_writes(struct nvg_cmd *c, int stage, VkDescriptorSet set, VkWriteDescriptorSet *w, size_t cap)
{
    struct tcmd *s = tcmd(c, 0);
    if (!s) return 0;
    const struct tstage *st = &s->st[stage];
    size_t n = 0;
    VkDescriptorImageInfo *ii = s->ii;
    VkBufferView *bv = s->bv;
    size_t nb = 0;
#define PUTB(binding, type, view) do { \
        if (n == cap) { nvg_cmd_fail(c, -1, "more texture writes than the argument set takes"); return -1; } \
        bv[nb] = view; \
        w[n] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, binding, 0, 1, type, NULL, NULL, &bv[nb] }; \
        nb++; n++; } while (0)
#define PUT(binding, type, info) do { \
        if (n == cap) { nvg_cmd_fail(c, -1, "more texture writes than the argument set takes"); return -1; } \
        ii[n] = info; \
        w[n] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, binding, 0, 1, type, &ii[n], NULL, NULL }; \
        n++; } while (0)
    for (uint32_t i = 0; i < st->ntex; i++) {
        struct nvg_texture *t = st->tex[i];
        if (!t) continue;
        if (t->desc.type == NVG_TEX_BUFFER) {   /* the texel buffer view in the same bands (mutable bindings) */
            VkBufferView v = nvg_texture_texel_view(t);
            if (v && (t->desc.usage & NVG_TEX_USAGE_READ)) PUTB(NVG_BIND_TEXTURE_FIRST + i, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, v);
            if (v && (t->desc.usage & NVG_TEX_USAGE_WRITE)) PUTB(NVG_BIND_STORAGE_FIRST + i, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, v);
            continue;
        }
        VkImageView sv = nvg_texture_sampled_view(t), so = nvg_texture_storage_view(t);
        if (sv) PUT(NVG_BIND_TEXTURE_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                    ((VkDescriptorImageInfo){ VK_NULL_HANDLE, sv, VK_IMAGE_LAYOUT_GENERAL }));
        if (so) PUT(NVG_BIND_STORAGE_FIRST + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                    ((VkDescriptorImageInfo){ VK_NULL_HANDLE, so, VK_IMAGE_LAYOUT_GENERAL }));
    }
    for (uint32_t i = 0; i < st->nsmp; i++)
        if (st->smp[i])
            PUT(NVG_BIND_SAMPLER_FIRST + i, VK_DESCRIPTOR_TYPE_SAMPLER,
                ((VkDescriptorImageInfo){ st->smp[i]->sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED }));
#undef PUT
#undef PUTB
    return (int)n;
}
static void hk_encoder_end(struct nvg_cmd *c)
{
    struct tcmd *s = tcmd(c, 0);
    if (s) { memset(s->st, 0, sizeof s->st); s->gen++; }
}
static uint64_t hk_stamp(struct nvg_cmd *c, int stage)
{
    (void)stage;
    struct tcmd *s = tcmd(c, 0);
    return s ? (uint64_t)s->gen << 32 : 0;
}
const struct nvg_args_hook nvg_tex_args_hook = { hk_bound, hk_uses, hk_writes, NULL, hk_encoder_end, hk_stamp, NULL };
