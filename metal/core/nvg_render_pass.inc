/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_render.c, part: render passes: attachments, stand-ins of linear targets, split depth/stencil, load and store. Included by nvg_render.c only, in this place: it shares that file's static helpers. */
/* ---- render pass -------------------------------------------------------------------------------------------------------- */
/* one attachment of the descriptor: its view, its extent at the level, and its use */
static int att_setup(struct rcmd *x, const struct nvg_render_attachment *a, struct att *o, int kind, uint32_t layers,
                     VkExtent2D *ext, uint32_t *samples, char *why, size_t why_len)
{
    struct nvg_device *d = x->c->d;
    static const char *const kn[3] = { "color", "depth", "stencil" };
    struct nvg_texture *t = a->texture;
    memset(o, 0, sizeof *o);
    /* usage 0 is MTLTextureUsageUnknown: any use (CoreAnimation's drawables and WindowServer's surfaces come so; the
     * textures package made the image with every usage its format allows) */
    if (t->desc.usage && !(t->desc.usage & NVG_TEX_USAGE_RENDER_TARGET)) REFUSE("%s attachment: the texture's usage lacks RenderTarget", kn[kind]);
    if (a->level >= t->mips) REFUSE("%s attachment: level %u of a texture with %u", kn[kind], a->level, t->mips);
    int is3d = t->desc.type == NVG_TEX_3D;
    uint32_t base = is3d ? a->depth_plane : a->slice;
    uint32_t avail = is3d ? ((t->desc.depth >> a->level) ? (t->desc.depth >> a->level) : 1) : t->layers;
    if (base >= avail || layers > avail - base) REFUSE("%s attachment: slice %u + %u layers outside the texture", kn[kind], base, layers);
    if (a->load > NVG_LOAD_CLEAR || a->store > NVG_STORE_CUSTOM_RESOLVE) REFUSE("%s attachment: load or store action out of range", kn[kind]);
    if (a->store == NVG_STORE_CUSTOM_RESOLVE) REFUSE("%s attachment: MTLStoreActionCustomSampleDepthStore: programmable sample positions are not supported", kn[kind]);
    o->tex = t; o->load = a->load; o->store = a->store;
    if (nvg_texture_pin) nvg_texture_pin(x->c, t);   /* before its attachment view is read */
    o->view = nvg_texture_attachment_view(d, t, a->level, base, layers);
    if (!o->view) REFUSE("%s attachment: no view of level %u, slice %u", kn[kind], a->level, base);
    uint32_t w = t->desc.width >> a->level, h = t->desc.height >> a->level;
    w = w ? w : 1; h = h ? h : 1;
    if (!ext->width || w < ext->width) ext->width = w;
    if (!ext->height || h < ext->height) ext->height = h;
    uint32_t s = t->desc.sample_count ? t->desc.sample_count : 1;
    if (*samples && *samples != s) REFUSE("%s attachment: %u samples where another attachment has %u", kn[kind], s, *samples);
    *samples = s;
    struct nvg_render_format f;
    nvg_render_pixel_format(t->desc.pixel_format, &f);
    if (kind == 0) {
        o->clear.color.float32[0] = (float)a->clear[0]; o->clear.color.float32[1] = (float)a->clear[1];
        o->clear.color.float32[2] = (float)a->clear[2]; o->clear.color.float32[3] = (float)a->clear[3];
        if (f.integer) {   /* integer formats clear with integer values (Metal's MTLClearColor holds them as doubles) */
            for (int i = 0; i < 4; i++) o->clear.color.int32[i] = (int32_t)a->clear[i];
            if (strstr(f.name, "Uint")) for (int i = 0; i < 4; i++) o->clear.color.uint32[i] = (uint32_t)a->clear[i];
        }
    } else {
        o->clear.depthStencil.depth = (float)a->clear[0];
        o->clear.depthStencil.stencil = a->clear_stencil;
    }
    uint32_t lc = is3d ? 1 : layers, bl = is3d ? 0 : base;
    o->use = nvg_texture_use(t, a->level, 1, bl, lc, 0, 0, 0);
    o->level = a->level; o->base = bl; o->nlay = lc;
    if (kind == 0) {
        o->use.stages = NVG_STAGE_COLOR_ATTACHMENT_OUT;
        o->use.access = NVG_ACCESS_COLOR_ATTACHMENT_READ | NVG_ACCESS_COLOR_ATTACHMENT_WRITE;
        o->use.layout = NVG_LAYOUT_COLOR_ATTACHMENT;
    } else {
        o->use.stages = NVG_STAGE_EARLY_FRAGMENT_TESTS | NVG_STAGE_LATE_FRAGMENT_TESTS;
        o->use.access = NVG_ACCESS_DEPTH_STENCIL_READ | NVG_ACCESS_DEPTH_STENCIL_WRITE;
        o->use.layout = NVG_LAYOUT_DEPTH_STENCIL;
    }
    /* resolve */
    int resolving = a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE;
    if (!resolving && !(a->store == NVG_STORE_UNKNOWN && a->resolve)) return 0;
    struct nvg_texture *rt = a->resolve;
    if (!rt) REFUSE("%s attachment: a resolve store action with no resolve texture", kn[kind]);
    if (s < 2) REFUSE("%s attachment: a resolve store action on a texture with one sample", kn[kind]);
    if (rt->desc.sample_count > 1) REFUSE("%s attachment: the resolve texture has %u samples", kn[kind], rt->desc.sample_count);
    if (rt->desc.pixel_format != t->desc.pixel_format) REFUSE("%s attachment: the resolve texture's format differs", kn[kind]);
    if (a->resolve_level >= rt->mips) REFUSE("%s attachment: resolve level %u of a texture with %u", kn[kind], a->resolve_level, rt->mips);
    int r3d = rt->desc.type == NVG_TEX_3D;
    uint32_t rb = r3d ? a->resolve_depth_plane : a->resolve_slice;
    uint32_t rw = rt->desc.width >> a->resolve_level, rh = rt->desc.height >> a->resolve_level;
    rw = rw ? rw : 1; rh = rh ? rh : 1;
    if (rw < ext->width) ext->width = rw;
    if (rh < ext->height) ext->height = rh;
    if (rt->image == t->image) REFUSE("%s attachment: resolve target aliases the multisample image", kn[kind]);
    o->res = rt;
    if (nvg_texture_pin) nvg_texture_pin(x->c, rt);
    o->res_view = nvg_texture_attachment_view(d, rt, a->resolve_level, rb, layers);
    o->res_level = a->resolve_level; o->res_slice = rb;
    /* No view: the texture does not declare RenderTarget, so its image has no attachment usage. Metal resolves into it
     * all the same (MapsUI, macOS 26): a colour resolve goes through a stand-in (standins_begin). */
    if (!o->res_view && (kind || layers > 1))
        REFUSE("%s attachment: no view of the resolve texture (usage 0x%x, level %u, slice %u)", kn[kind], rt->desc.usage,
               a->resolve_level, rb);
    if (kind == 0) {
        if (f.integer) REFUSE("color attachment: %s is an integer format, which Metal does not resolve", f.name);
        o->mode = VK_RESOLVE_MODE_AVERAGE_BIT;
    } else if (kind == 1) {
        switch (a->resolve_filter) {
        case NVG_DEPTH_RESOLVE_SAMPLE0: o->mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT; break;
        case NVG_DEPTH_RESOLVE_MIN: o->mode = VK_RESOLVE_MODE_MIN_BIT; break;
        case NVG_DEPTH_RESOLVE_MAX: o->mode = VK_RESOLVE_MODE_MAX_BIT; break;
        default: REFUSE("unknown depth resolve filter %u", a->resolve_filter);
        }
        if (!(x->r->resolve.supportedDepthResolveModes & o->mode))
            REFUSE("depth resolve filter %u is not supported by the Vulkan ICD", a->resolve_filter);
    } else {
        if (a->resolve_filter != NVG_STENCIL_RESOLVE_SAMPLE0) REFUSE("stencil resolve filter %u: only Sample0", a->resolve_filter);
        o->mode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
        if (!(x->r->resolve.supportedStencilResolveModes & o->mode))
            REFUSE("stencil sample-zero resolve is not supported by the Vulkan ICD");
    }
    /* resolves run in the color attachment output stage, for depth and stencil too */
    o->res_use = nvg_texture_use(rt, a->resolve_level, 1, r3d ? 0 : rb, r3d ? 1 : layers,
                                 NVG_STAGE_COLOR_ATTACHMENT_OUT, NVG_ACCESS_COLOR_ATTACHMENT_WRITE,
                                 kind ? NVG_LAYOUT_DEPTH_STENCIL : NVG_LAYOUT_COLOR_ATTACHMENT);
    if (kind) {
        o->res_use.stages |= NVG_STAGE_LATE_FRAGMENT_TESTS | NVG_STAGE_EARLY_FRAGMENT_TESTS;
        o->res_use.access |= NVG_ACCESS_DEPTH_STENCIL_WRITE | NVG_ACCESS_DEPTH_STENCIL_READ;
        o->use.stages |= NVG_STAGE_COLOR_ATTACHMENT_OUT;
        o->use.access |= NVG_ACCESS_COLOR_ATTACHMENT_READ;
    }
    return 0;
}

static void state_defaults(struct rcmd *x)
{
    x->pipe = NULL; x->pipe_checked = 0; x->fetch_valid = 0; x->floop_valid = 0;
    nvg_depth_stencil_default(&x->ds);
    x->viewport[0] = (VkViewport){ 0, 0, (float)x->extent.width, (float)x->extent.height, 0, 1 };
    x->scissor[0] = (VkRect2D){ { 0, 0 }, x->extent }; x->vp_empty = 0; x->nvp = 1; x->nsc = 1;
    x->cull = NVG_CULL_NONE; x->winding = NVG_WINDING_CLOCKWISE; x->fill = NVG_FILL_FILL; x->clip = NVG_DEPTH_CLIP; x->restart_off = 0;
    x->bias = x->slope = x->bias_clamp = 0; x->ref_front = x->ref_back = 0;
    x->bounds_min = 0; x->bounds_max = 1;
    x->mapped = 0;
    memset(x->blend, 0, sizeof x->blend);
    memset(x->s, 0, sizeof x->s); memset(x->otg, 0, sizeof x->otg);
    for (int s = 0; s < NSTAGES; s++) x->s[s].table_dirty = x->s[s].uses_dirty = 1;
}

/* an optimal-tiled 2D image of the given size and format that no other attachment of this pass has */
static struct nvg_texture *standin_make(struct rcmd *x, uint32_t pixel_format, uint32_t width, uint32_t height)
{
    for (size_t i = 0; i < x->nstandins; i++) {
        struct standin *s = &x->standins[i];
        if (s->pass != x->pass && s->t->desc.width == width && s->t->desc.height == height &&
            s->t->desc.pixel_format == pixel_format) { s->pass = x->pass; return s->t; }
    }
    if (nvg_grow((void **)&x->standins, &x->capstandins, x->nstandins + 1, sizeof *x->standins)) return NULL;
    const struct nvg_texture_desc td = { NVG_TEX_2D, pixel_format, width, height, 1, 1, 1, 1,
                                         NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_READ, NVG_STORAGE_PRIVATE, 0, 0 };
    struct nvg_texture *n = NULL;
    char why[160];
    if (tmp_get(x->c->d, x->r, &td, &n, why, sizeof why)) {
        snprintf(x->standin_why, sizeof x->standin_why, "%s", why);
        return NULL;
    }
    x->standins[x->nstandins++] = (struct standin){ n, x->pass };
    return n;
}
/* Depth and stencil in different textures (Depth32Float + Stencil8, which Metal allows): Vulkan renders both from one image,
 * so the pass draws to a Depth32Float_Stencil8 stand-in of the attachments' size; each aspect is copied in when its
 * attachment loads and back when it stores, so both textures end as Metal leaves them. */
static uint32_t lvl_dim(uint32_t base, uint32_t mip) { uint32_t v = mip < 32 ? base >> mip : 0; return v ? v : 1; }
static int split_ds_begin(struct rcmd *x, const struct nvg_render_pass_desc *p, char *why, size_t why_len)
{
    struct nvg_texture *dt = p->depth.texture, *st = p->stencil.texture;
    if (!nvg_texture_create || !nvg_blit_copy_aspect)
        REFUSE("depth and stencil attachments are different textures: the textures package is not linked");
    if (dt->desc.pixel_format != 252 || st->desc.pixel_format != 253)
        REFUSE("depth and stencil attachments are different textures (%u and %u): only Depth32Float with Stencil8 is drawn through one stand-in",
               dt->desc.pixel_format, st->desc.pixel_format);
    if (dt->desc.sample_count > 1 || st->desc.sample_count > 1 || p->depth.resolve || p->stencil.resolve)
        REFUSE("depth and stencil attachments are different multisampled or resolved textures: not drawn through a stand-in yet");
    if ((p->layers ? p->layers : 1) > 1 || dt->desc.type == NVG_TEX_3D || st->desc.type == NVG_TEX_3D)
        REFUSE("depth and stencil attachments are different textures in a layered pass: not drawn through a stand-in yet");
    const uint32_t w = lvl_dim(dt->desc.width, p->depth.level), h = lvl_dim(dt->desc.height, p->depth.level);
    if (w != lvl_dim(st->desc.width, p->stencil.level) || h != lvl_dim(st->desc.height, p->stencil.level))
        REFUSE("depth and stencil attachments of different sizes");
    struct nvg_texture *s = standin_make(x, 260, w, h);
    if (!s) REFUSE("depth and stencil attachments are different textures: no Depth32Float_Stencil8 stand-in");
    VkImageView v = nvg_texture_attachment_view(x->c->d, s, 0, 0, 1);
    if (!v) REFUSE("depth and stencil attachments are different textures: no view of the stand-in");
    x->via = NULL;
    if (p->depth.load == NVG_LOAD_LOAD || p->stencil.load == NVG_LOAD_LOAD || p->depth.store == NVG_STORE_STORE ||
        p->stencil.store == NVG_STORE_STORE || p->depth.store == NVG_STORE_UNKNOWN || p->stencil.store == NVG_STORE_UNKNOWN) {
        if (nvg_grow((void **)&x->vias, &x->capvias, x->nvias + 1, sizeof *x->vias) ||
            nvg_buffer_create(x->c->d, (uint64_t)w * h * 4, NVG_STORAGE_PRIVATE, &x->via))
            REFUSE("depth and stencil attachments are different textures: no memory for the copies");
        x->vias[x->nvias++] = x->via;
    }
    struct nvg_hz_use u = nvg_texture_use(s, 0, 1, 0, 1, x->depth.use.stages | x->stencil.use.stages,
                                          x->depth.use.access | x->stencil.use.access, x->depth.use.layout);
    x->depth.split = dt; x->depth.split_level = p->depth.level; x->depth.split_slice = p->depth.slice;
    x->stencil.split = st; x->stencil.split_level = p->stencil.level; x->stencil.split_slice = p->stencil.slice;
    x->depth.tex = x->stencil.tex = s; x->depth.view = x->stencil.view = v; x->depth.use = x->stencil.use = u;
    x->depth.level = x->stencil.level = 0; x->depth.base = x->stencil.base = 0;
    x->ds_combined = 1;
    x->depth_vk = x->stencil_vk = s->format;
    return 0;
}

static int standin_swap(struct rcmd *x, struct nvg_texture **tex, VkImageView *view, struct nvg_hz_use *use,
                        struct nvg_texture **linear, uint32_t level)
{
    x->standin_why[0] = 0;
    struct nvg_texture *s = standin_make(x, (*tex)->desc.pixel_format, lvl_dim((*tex)->desc.width, level),
                                         lvl_dim((*tex)->desc.height, level));
    if (!s) return -1;
    VkImageView v = nvg_texture_attachment_view(x->c->d, s, 0, 0, 1);
    if (!v) { snprintf(x->standin_why, sizeof x->standin_why, "no attachment view of the stand-in"); return -1; }
    struct nvg_hz_use u = nvg_texture_use(s, 0, 1, 0, 1, use->stages, use->access, use->layout);
    *linear = *tex; *tex = s; *view = v; *use = u;
    return 0;
}

/* NVIDIA's 3D engine faults (Xid 69, and the command buffer never completes) drawing to a pitch-linear colour target beside
 * a depth/stencil or a block-linear colour target, and a resolve into a linear image lands in block-linear order (K1 12-dic,
 * ControlCenter drawing into its IOSurface). Such attachments are drawn to an optimal stand-in, copied in if the pass loads
 * and back at the end if it stores. */
static int standins_begin(struct rcmd *x, char *why, size_t why_len)
{
    if (!nvg_texture_is_linear || !nvg_texture_create || !nvg_blit_copy_texture) {
        for (uint32_t i = 0; i < x->ncolor; i++)
            if (x->color[i].res && !x->color[i].res_view) REFUSE("color attachment %u: no view of the resolve texture", i);
        return 0;
    }
    int beside = x->depth.tex != NULL || x->stencil.tex != NULL;
    for (uint32_t i = 0; i < x->ncolor; i++)
        if (x->color[i].tex && !nvg_texture_is_linear(x->color[i].tex)) beside = 1;
    x->pass++;
    for (uint32_t i = 0; i < x->ncolor; i++) {
        struct att *a = &x->color[i];
        if (!a->tex) continue;
        if (beside && nvg_texture_is_linear(a->tex) && standin_swap(x, &a->tex, &a->view, &a->use, &a->linear, 0))
            REFUSE("color attachment %u: no optimal stand-in for the linear texture (%ux%u, pixel format %u): %s", i,
                   a->tex->desc.width, a->tex->desc.height, a->tex->desc.pixel_format, x->standin_why);
        if (a->res && (!a->res_view || nvg_texture_is_linear(a->res)) &&
            standin_swap(x, &a->res, &a->res_view, &a->res_use, &a->res_linear, a->res_level))
            REFUSE("color attachment %u: no optimal stand-in for the resolve texture: %s", i, x->standin_why);
    }
    return 0;
}

int nvg_render_begin(struct nvg_cmd *c, const struct nvg_render_pass_desc *p, char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    struct rcmd *x = rcmd(c);
    if (!x) REFUSE("render encoder: the graphics layout could not be made, or no memory");
    if (x->active || c->in_compute) REFUSE("an encoder is already open on this command buffer");
    if (p->visibility_buffer && (!p->visibility_buffer->buffer || p->visibility_buffer->length < 8 ||
        !x->r->CreateQueryPool || !x->r->DestroyQueryPool || !x->r->CmdResetQueryPool ||
        !x->r->CmdBeginQuery || !x->r->CmdEndQuery || !x->r->CmdCopyQueryPoolResults))
        REFUSE("visibilityResultBuffer: invalid buffer or missing Vulkan query entry points");
    uint32_t layers = p->layers ? p->layers : 1;
    VkExtent2D ext = { 0, 0 };
    uint32_t samples = 0;
    memset(x->color, 0, sizeof x->color); memset(&x->depth, 0, sizeof x->depth); memset(&x->stencil, 0, sizeof x->stencil);
    memset(x->pass_fmt, 0, sizeof x->pass_fmt);
    x->ncolor = 0; x->ds_combined = 0;
    x->pass_depth_fmt = x->pass_stencil_fmt = 0;
    x->depth_vk = x->stencil_vk = VK_FORMAT_UNDEFINED;
    for (uint32_t i = 0; i < 8; i++) {
        x->color_vk[i] = VK_FORMAT_UNDEFINED;
        if (!p->color[i].texture) continue;
        struct nvg_render_format f;
        if (nvg_render_pixel_format(p->color[i].texture->desc.pixel_format, &f) || f.depth || f.stencil)
            REFUSE("color attachment %u: the texture's format is not a color format", i);
        if (att_setup(x, &p->color[i], &x->color[i], 0, layers, &ext, &samples, why, why_len)) return -1;
        x->color_vk[i] = p->color[i].texture->format;
        x->pass_fmt[i] = p->color[i].texture->desc.pixel_format;
        x->ncolor = i + 1;
    }
    struct nvg_texture *dt = p->depth.texture, *st = p->stencil.texture;
    if (dt) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(dt->desc.pixel_format, &f) || !f.depth) REFUSE("depth attachment: the texture has no depth");
        if (att_setup(x, &p->depth, &x->depth, 1, layers, &ext, &samples, why, why_len)) return -1;
        x->depth_vk = dt->format; x->pass_depth_fmt = dt->desc.pixel_format;
    }
    if (st) {
        struct nvg_render_format f;
        if (nvg_render_pixel_format(st->desc.pixel_format, &f) || !f.stencil) REFUSE("stencil attachment: the texture has no stencil");
        if (dt && dt != st) {   /* two textures: one stand-in (split_ds_begin) */
            if (att_setup(x, &p->stencil, &x->stencil, 2, layers, &ext, &samples, why, why_len)) return -1;
        } else if (dt) {   /* one image: the stencil's load, store and clear join the depth's view */
            if (p->stencil.level != p->depth.level || p->stencil.slice != p->depth.slice) REFUSE("depth and stencil attachments name different levels or slices");
            struct att tmp;
            if (att_setup(x, &p->stencil, &tmp, 2, layers, &ext, &samples, why, why_len)) return -1;
            x->stencil = tmp; x->stencil.view = x->depth.view; x->ds_combined = 1;
        } else if (att_setup(x, &p->stencil, &x->stencil, 2, layers, &ext, &samples, why, why_len)) return -1;
        x->stencil_vk = st->format; x->pass_stencil_fmt = st->desc.pixel_format;
        if (dt && dt != st && split_ds_begin(x, p, why, why_len)) return -1;
    }
    if (!x->ncolor && !dt && !st) {
        if (!p->width || !p->height) REFUSE("a render pass without attachments needs renderTargetWidth and renderTargetHeight");
        samples = p->default_samples ? p->default_samples : 1;
        if (!samples_ok(samples, c->d->caps.props.limits.framebufferNoAttachmentsSampleCounts)) REFUSE("defaultRasterSampleCount %u", samples);
    }
    if (p->width && (!ext.width || p->width < ext.width)) ext.width = p->width;
    if (p->height && (!ext.height || p->height < ext.height)) ext.height = p->height;
    const VkPhysicalDeviceLimits *lim = &c->d->caps.props.limits;
    if (ext.width > lim->maxFramebufferWidth || ext.height > lim->maxFramebufferHeight || layers > lim->maxFramebufferLayers)
        REFUSE("render target %ux%u x %u layers past the device's limits", ext.width, ext.height, layers);
    x->extent = ext; x->layers = layers; x->samples = samples;
    x->nsloc = 0; x->view_mask = 0; x->seg_view_mask = 0;
    if (p->nsample_positions) {
        if (!(c->d->caps.sample_locations & samples) || !x->r->CmdSetSampleLocationsEXT)
            REFUSE("programmable sample positions at %u samples: the device's sampleLocationSampleCounts (0x%x) lack it", samples, c->d->caps.sample_locations);
        if (p->nsample_positions != samples) REFUSE("%u sample positions for a %u-sample pass", p->nsample_positions, samples);
        for (uint32_t i = 0; i < samples; i++)
            if (!(p->sample_positions[i][0] >= 0 && p->sample_positions[i][0] <= 0.9375f && p->sample_positions[i][1] >= 0 && p->sample_positions[i][1] <= 0.9375f))
                REFUSE("sample position %u (%g, %g) is outside [0, 15/16]", i, p->sample_positions[i][0], p->sample_positions[i][1]);
        x->nsloc = samples; memcpy(x->sloc, p->sample_positions, sizeof x->sloc);
    }
    if (standins_begin(x, why, why_len)) return -1;
    x->vis_buffer = p->visibility_buffer;
    x->vis_pass = x->vis_segment = x->nvis; x->vis_active = x->vis_resume = 0;
    x->active = 1; x->segment = 0; x->seg = VK_NULL_HANDLE;
    uses_reset(x);
    state_defaults(x);
    for (uint32_t i = 0; i < x->ncolor; i++) {
        const struct att *a = &x->color[i];
        if (!a->linear || a->load != NVG_LOAD_LOAD) continue;
        const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { a->linear->desc.width, a->linear->desc.height, 1 };
        nvg_blit_copy_texture(c, a->linear, 0, 0, origin, size, a->tex, 0, 0, origin);
    }
    for (int k = 0; k < 2; k++) {   /* depth and stencil in two textures: what each loads goes into the stand-in */
        const struct att *a = k ? &x->stencil : &x->depth;
        if (a->split && a->load == NVG_LOAD_LOAD)
            nvg_blit_copy_aspect(c, a->split, a->split_slice, a->split_level, a->tex, 0, 0, k, x->extent.width, x->extent.height, x->via);
    }
    return 0;
}

void nvg_render_set_store_action(struct nvg_cmd *c, uint32_t i, uint32_t store)
{
    struct rcmd *x = enc(c, "setStoreAction");
    if (!x) return;
    struct att *a = i < 8 ? &x->color[i] : i == NVG_RENDER_ATTACHMENT_DEPTH ? &x->depth : i == NVG_RENDER_ATTACHMENT_STENCIL ? &x->stencil : NULL;
    if (!a || !a->tex) { nvg_cmd_fail(c, -1, "setStoreAction on attachment %u, which the pass does not have", i); return; }
    if (a->store != NVG_STORE_UNKNOWN) { nvg_cmd_fail(c, -1, "setStoreAction on attachment %u, whose store action is not Unknown", i); return; }
    if (store == NVG_STORE_RESOLVE || store == NVG_STORE_STORE_AND_RESOLVE) {
        if (!a->res) { nvg_cmd_fail(c, -1, "setStoreAction resolve on attachment %u, which has no resolve texture", i); return; }
    } else if (store != NVG_STORE_DONT_CARE && store != NVG_STORE_STORE) { nvg_cmd_fail(c, -1, "setStoreAction %u", store); return; }
    a->store = store;
}

/* begins the segment's secondary command buffer */
static void visibility_begin(struct rcmd *x, uint64_t offset, uint32_t flags);
static VkCommandBuffer segment(struct rcmd *x)
{
    if (x->seg) return x->seg;
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct rdev *r = x->r;
    VkResult res;
    if (!x->sp.pool) {
        pthread_mutex_lock(&r->mu);
        if (r->ncpools) x->sp = r->cpools[--r->ncpools];
        pthread_mutex_unlock(&r->mu);
        if (!x->sp.pool) {
            VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, r->family };
            if ((res = r->CreateCommandPool(d->dev, &pi, NULL, &x->sp.pool))) { x->sp.pool = VK_NULL_HANDLE; nvg_cmd_fail(c, res, "command pool for render: %d", res); return VK_NULL_HANDLE; }
        }
    }
    if (x->sp.used == x->sp.ncbs) {
        VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, x->sp.pool, VK_COMMAND_BUFFER_LEVEL_SECONDARY, 1 };
        VkCommandBuffer made;
        if (nvg_grow((void **)&x->sp.cbs, &x->sp.capcbs, x->sp.ncbs + 1, sizeof *x->sp.cbs)) { nvg_cmd_fail(c, -1, "no memory for a secondary command buffer"); return VK_NULL_HANDLE; }
        if ((res = r->AllocateCommandBuffers(d->dev, &ai, &made))) { nvg_cmd_fail(c, res, "secondary command buffer: %d", res); return VK_NULL_HANDLE; }
        x->sp.cbs[x->sp.ncbs++] = made;
    }
    VkCommandBuffer cb = x->sp.cbs[x->sp.used++];
    VkCommandBufferInheritanceRenderingInfo ir = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO, NULL, 0, x->view_mask, x->ncolor,
        x->color_vk, x->ds_combined || x->depth.tex ? x->depth_vk : VK_FORMAT_UNDEFINED, x->stencil_vk, (VkSampleCountFlagBits)x->samples };
    VkCommandBufferInheritanceInfo ii = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO, &ir, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, VK_FALSE, 0, 0 };
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT | VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT, &ii };
    if ((res = r->BeginCommandBuffer(cb, &bi))) { nvg_cmd_fail(c, res, "secondary command buffer begin: %d", res); return VK_NULL_HANDLE; }
    x->seg = cb; x->seg_view_mask = x->view_mask;
    if (x->vis_resume) { x->vis_resume = 0; visibility_begin(x, x->vis_cur, x->vis_flags); }
    /* nothing carries over from another command buffer: every binding and dynamic state is recorded again */
    x->bound = VK_NULL_HANDLE; x->lay = VK_NULL_HANDLE;
    x->dyn_dirty = DYN_ALL; x->fc_rec = UINT32_MAX;   /* fill and clip too (caps.dyn_fill_clamp) */
    nvg_draw_cache_reset(&x->dc);
    for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1;
    x->st.segments++;
    return cb;
}

/* Queries execute in the segment's secondary command buffer; resets and result
 * copies are recorded on the primary outside dynamic rendering. Each slot is
 * allocated once per command buffer and held until completion. */
static void visibility_end(struct rcmd *x)
{
    if (!x->vis_active) return;
    const struct vis_query *q = &x->vis[x->nvis - 1];
    x->r->CmdEndQuery(x->seg, q->pool, q->index);
    x->vis_active = 0;
}

static void visibility_begin(struct rcmd *x, uint64_t offset, uint32_t flags)
{
    struct nvg_cmd *c = x->c;
    VkCommandBuffer cb = segment(x);
    if (!cb || c->error) return;
    if (nvg_grow((void **)&x->vis, &x->capvis, x->nvis + 1, sizeof *x->vis)) {
        nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility records"); return;
    }
    const uint32_t index = (uint32_t)(x->nvis % VIS_QUERIES_PER_POOL);
    if (!index) {
        if (nvg_grow((void **)&x->vis_pools, &x->cappools, x->npools + 1, sizeof *x->vis_pools)) {
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility pool list"); return;
        }
        VkQueryPoolCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                     .queryType = VK_QUERY_TYPE_OCCLUSION, .queryCount = VIS_QUERIES_PER_POOL };
        VkQueryPool pool = VK_NULL_HANDLE;
        VkResult r = x->r->CreateQueryPool(c->d->dev, &ci, NULL, &pool);
        if (r) { nvg_cmd_fail(c, r, "visibility query pool: %d", r); return; }
        x->vis_pools[x->npools++] = pool;
    }
    VkQueryPool pool = x->vis_pools[x->npools - 1];
    x->vis[x->nvis++] = (struct vis_query){ pool, index, offset };
    x->r->CmdBeginQuery(cb, pool, index, flags);
    x->vis_active = 1; x->vis_cur = offset; x->vis_flags = flags;
}

/* Metal's two modes on one Vulkan occlusion query: Counting needs the exact sample count (occlusionQueryPrecise);
 * Boolean only needs "zero or not", which a precise count also answers, and a non-precise query answers when the
 * device has no precise one. An offset used again in the same pass (or a query that a fence or barrier split into two
 * segments) accumulates, as in Metal: each use is its own query and the pass end adds them (visibility_copy). */
void nvg_render_set_visibility(struct nvg_cmd *c, uint32_t mode, uint64_t offset)
{
    struct rcmd *x = enc(c, "setVisibilityResultMode");
    if (!x || c->error) return;
    if (mode == 0) { visibility_end(x); x->vis_resume = 0; return; }
    if (mode > 2) { nvg_cmd_fail(c, -1, "unknown MTLVisibilityResultMode %u", mode); return; }
    const int precise = c->d->caps.occlusion_query_precise != 0;
    if (mode == 2 && !precise) {
        nvg_cmd_fail(c, -1, "MTLVisibilityResultModeCounting needs occlusionQueryPrecise, which the device does not have");
        return;
    }
    if (!x->vis_buffer || (offset & 7) || offset > x->vis_buffer->length ||
        x->vis_buffer->length - offset < 8) {
        nvg_cmd_fail(c, -1, "visibility offset must name an aligned uint64 in the result buffer"); return;
    }
    const uint32_t flags = precise ? VK_QUERY_CONTROL_PRECISE_BIT : 0;
    if (x->vis_active && x->vis_cur == offset && x->vis_flags == flags) return;
    visibility_end(x);
    x->vis_resume = 0;
    visibility_begin(x, offset, flags);
}

/* Private result buffer: the queries go to a GPU-only scratch buffer and nvg_vis_sum (the kernel the frontal registers,
 * AIR through the same compiler as any Metal kernel) writes each group's sum after the encoder ends. desc: the group
 * count, then per group the result's uint64 index, its first scratch slot and its query count. */
struct vis_gpu { struct nvg_device *d; struct nvg_buffer *scratch, *desc; const struct nvg_buffer *vis_dst; uint32_t n; };
static void vis_gpu_free(struct vis_gpu *g)
{
    if (!g) return;
    nvg_buffer_destroy(g->d, g->scratch); nvg_buffer_destroy(g->d, g->desc);
    free(g);
}
static void vis_gpu_done(void *ctx, struct nvg_cb *cb) { (void)cb; vis_gpu_free(ctx); }

struct vis_sum { struct nvg_device *d; struct nvg_buffer *scratch; uint8_t *dst; uint64_t dst_len; size_t n;
                 struct { uint64_t off; uint32_t first, count; } g[]; };
static void vis_sum_done(void *ctx, struct nvg_cb *cb)
{
    struct vis_sum *s = ctx;
    if (nvg_cb_status(cb) == NVG_CB_COMPLETED)
        for (size_t i = 0; i < s->n; i++) {
            uint64_t sum = 0, v;
            for (uint32_t k = 0; k < s->g[i].count; k++) {
                memcpy(&v, (const uint8_t *)s->scratch->contents + 8 * ((size_t)s->g[i].first + k), 8);
                sum += v;
            }
            if (s->g[i].off + 8 <= s->dst_len) memcpy(s->dst + s->g[i].off, &sum, 8);
        }
    nvg_buffer_destroy(s->d, s->scratch);
    free(s);
}

/* The pass's results go to the visibility buffer once its last segment ended (on the primary, outside rendering). An
 * offset with one query gets it copied in place; an offset with several gets each copied to a staging buffer and their
 * sum written by the CPU when the command buffer completes, before the app's completion handlers and before
 * waitUntilCompleted returns, when the device has no nvg_vis_sum kernel. With it (the frontal registers it), every
 * buffer gets the sums from that kernel dispatched after the encoder ends (struct vis_gpu), so a blit or a pass later
 * in the same command buffer reads them, as in Metal; a Private buffer without it is refused with the reason. */
static void visibility_copy(struct rcmd *x, VkCommandBuffer pcb)
{
    struct nvg_cmd *c = x->c;
    struct rdev *r = x->r;
    const size_t first = x->vis_pass, n = x->nvis - first;
    if (!n || c->error) return;
    size_t ngroups = 0, nextra = 0;
    for (size_t i = first; i < x->nvis; i++) {
        size_t seen = 0, before = 0;
        for (size_t j = first; j < x->nvis; j++)
            if (x->vis[j].offset == x->vis[i].offset) { seen++; if (j < i) before++; }
        if (seen > 1) { nextra++; if (!before) ngroups++; }
    }
    struct vis_sum *sum = NULL;
    struct vis_gpu *gpu = NULL;
    if (ngroups) {
        if (!x->vis_buffer->contents && !c->d->vis_sum_kernel) {
            nvg_cmd_fail(c, -1, "visibility: an offset used more than once in a pass accumulates; with a Private result "
                                "buffer that sum needs the nvg_vis_sum kernel, which this device has not (use Shared or Managed)");
            return;
        }
        sum = calloc(1, sizeof *sum + ngroups * sizeof sum->g[0]);
        if (!sum) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation"); return; }
        /* the kernel whenever the device has it: Metal's sums are in the buffer when the pass ends, so a blit or a draw
         * later in the same command buffer reads them; the CPU sum at completion is only the fallback without it */
        if (c->d->vis_sum_kernel) {
            if (!(gpu = calloc(1, sizeof *gpu))) { free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation"); return; }
            gpu->d = c->d; gpu->vis_dst = x->vis_buffer;
            if (nvg_buffer_create(c->d, nextra * 8, NVG_STORAGE_PRIVATE, &gpu->scratch) ||
                nvg_buffer_create_staging(c->d, 4 + 12 * (uint64_t)ngroups, &gpu->desc)) {
                vis_gpu_free(gpu); free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation scratch"); return;
            }
            sum->scratch = gpu->scratch;
        } else if (nvg_buffer_create_staging(c->d, nextra * 8, &sum->scratch)) {
            free(sum); nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation staging"); return;
        }
        sum->d = c->d; sum->dst = x->vis_buffer->contents; sum->dst_len = x->vis_buffer->length;
    }
    struct nvg_hz_use u[2] = { { x->vis_buffer->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 },
                               { sum ? sum->scratch->rid : 0, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 } };
    if (nvg_cmd_point(c, u, sum ? 2 : 1)) {
        if (gpu) vis_gpu_free(gpu); else if (sum) nvg_buffer_destroy(c->d, sum->scratch);
        free(sum); return;
    }
    if (sum) {   /* the staging buffer may be a recycled one whose last reads the tracker no longer knows (new rid) */
        VkMemoryBarrier2 wb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
        VkDependencyInfo wd = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &wb, 0, NULL, 0, NULL };
        r->CmdPipelineBarrier2(pcb, &wd);
    }
    for (size_t i = first; i < x->nvis; i++) {
        const struct vis_query *q = &x->vis[i];
        size_t seen = 0, head = i;
        for (size_t j = first; j < x->nvis; j++)
            if (x->vis[j].offset == q->offset) { if (!seen) head = j; seen++; }
        if (seen == 1) {
            r->CmdCopyQueryPoolResults(pcb, q->pool, q->index, 1, x->vis_buffer->buffer, q->offset, 8,
                                       VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            continue;
        }
        if (head == i) sum->g[sum->n++].off = q->offset;   /* first use of an accumulated offset: its group */
    }
    /* each group's queries into its own contiguous run of staging slots */
    uint32_t slot = 0;
    for (size_t g = 0; sum && g < sum->n; g++) {
        sum->g[g].first = slot;
        for (size_t i = first; i < x->nvis; i++) {
            const struct vis_query *q = &x->vis[i];
            if (q->offset != sum->g[g].off) continue;
            r->CmdCopyQueryPoolResults(pcb, q->pool, q->index, 1, sum->scratch->buffer, 8ull * slot, 8,
                                       VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
            slot++; sum->g[g].count++;
        }
    }
    if (gpu) {   /* the kernel reads the scratch slots after the encoder ends; the tracker orders the copies before it */
        uint32_t *w = gpu->desc->contents;
        w[0] = gpu->n = (uint32_t)sum->n;
        for (size_t g = 0; g < sum->n; g++) {
            w[1 + 3 * g] = (uint32_t)(sum->g[g].off / 8); w[2 + 3 * g] = sum->g[g].first; w[3 + 3 * g] = sum->g[g].count;
        }
        free(sum);
        vis_gpu_free(x->vis_gpu);
        x->vis_gpu = gpu;
        return;
    }
    if (sum) {
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
        r->CmdPipelineBarrier2(pcb, &di);
        if (nvg_cb_on_completed(c->cb, vis_sum_done, sum)) {
            nvg_buffer_destroy(c->d, sum->scratch); free(sum);
            nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility accumulation handler");
        }
    }
}

/* after the encoder: one thread per accumulated offset, in a compute encoder of NVGMetal's own */
static void visibility_gpu_sum(struct nvg_cmd *c, struct vis_gpu *g)
{
    if (c->error || nvg_compute_begin(c)) { vis_gpu_free(g); if (!c->error) nvg_cmd_fail(c, -1, "visibility sum: an encoder is open"); return; }
    nvg_compute_set_kernel(c, c->d->vis_sum_kernel);
    nvg_compute_set_buffer(c, 0, g->scratch, 0);
    nvg_compute_set_buffer(c, 1, g->vis_dst, 0);
    nvg_compute_set_buffer(c, 2, g->desc, 0);
    const uint32_t threads[3] = { g->n, 1, 1 }, tg[3] = { 32, 1, 1 };
    int r = nvg_compute_dispatch_threads(c, threads, tg);
    nvg_compute_end(c);
    if (r || c->error || nvg_cb_on_completed(c->cb, vis_gpu_done, g)) {
        vis_gpu_free(g);   /* deferred destroy: the GPU may still read them */
        if (!c->error) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "visibility sum");
    }
}

static int resolves(const struct att *a)
{
    return a->res && (a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE);
}

/* Combined depth/stencil resolve must honor the driver's independence rules. */
static int resolve_pair_valid(struct rcmd *x)
{
    if (!x->ds_combined) return 1;
    const int dep = resolves(&x->depth), sten = resolves(&x->stencil);
    if (!dep && !sten) return 1;
    if (dep != sten) return x->r->resolve.independentResolveNone != 0;
    if (x->depth.res_view != x->stencil.res_view) return 0;
    return x->depth.mode == x->stencil.mode || x->r->resolve.independentResolve;
}

static void fill_att(const struct att *a, VkRenderingAttachmentInfo *o, int first, int last, VkImageLayout layout, VkImageLayout res_layout,
                     int depth_stencil, int empty)
{
    *o = (VkRenderingAttachmentInfo){ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO };
    if (!a->tex) return;
    o->imageView = a->view;
    o->imageLayout = layout;
    /* Metal's DontCare/DontCare: on the tile GPUs nothing is loaded or written back, so memory keeps what earlier passes
     * left, and apps read it later (No Man's Sky: the second G-buffer pass has its RG16Float target DontCare/DontCare, then
     * a pass samples it; NVIDIA's DONT_CARE leaves NaN and 65504 there). The pass loads it and the store touches nothing:
     * STORE_OP_NONE keeps what the pass does not write. */
    const int untouched = a->load == NVG_LOAD_DONT_CARE && a->store == NVG_STORE_DONT_CARE && !a->res;
    /* DontCare and stored (or resolved): an Apple GPU starts it at zero (colour and stencil) or 1.0 (depth), and apps show it
     * where they do not draw; NVIDIA's DONT_CARE leaves what the memory held. A pass that records nothing keeps it. */
    const int zero = first && a->load == NVG_LOAD_DONT_CARE && !untouched && !empty;
    o->loadOp = !first || a->load == NVG_LOAD_LOAD || untouched || (a->load == NVG_LOAD_DONT_CARE && !zero) ? VK_ATTACHMENT_LOAD_OP_LOAD
              : VK_ATTACHMENT_LOAD_OP_CLEAR;
    /* Metal's DontCare after Load: on the tile GPUs Metal was made for, nothing is written back and memory keeps what the
     * pass loaded, and apps rely on it (No Man's Sky: G-buffer pass with depth Load/DontCare, then 8x8 blocks in what reads it).
     * NVIDIA's DONT_CARE drops the compressed tiles instead (8x8 blocks of garbage): a loaded attachment is stored. */
    const int loaded = !first || a->load == NVG_LOAD_LOAD;
    int store = !last || a->store == NVG_STORE_STORE || a->store == NVG_STORE_STORE_AND_RESOLVE || a->store == NVG_STORE_UNKNOWN ||
                (loaded && a->store == NVG_STORE_DONT_CARE);
    o->storeOp = store ? VK_ATTACHMENT_STORE_OP_STORE : untouched ? VK_ATTACHMENT_STORE_OP_NONE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    o->clearValue = a->clear;
    if (zero) {
        memset(&o->clearValue, 0, sizeof o->clearValue);
        if (depth_stencil) o->clearValue.depthStencil.depth = 1.0f;
    }
    if (last && a->res && (a->store == NVG_STORE_RESOLVE || a->store == NVG_STORE_STORE_AND_RESOLVE)) {
        o->resolveMode = a->mode;
        o->resolveImageView = a->res_view;
        o->resolveImageLayout = res_layout;   /* the resolve target is its own image: never the attachment's GENERAL */
    }
}

/* ends the segment: its barriers, then the pass around the secondary */
static void segment_end(struct rcmd *x, int last)
{
    struct nvg_cmd *c = x->c;
    struct rdev *r = x->r;
    if (x->vis_active) {
        visibility_end(x);
        if (!last) x->vis_resume = 1;   /* the next segment reopens it at the same offset; visibility_copy adds them */
    }
    VkCommandBuffer seg = x->seg;
    x->seg = VK_NULL_HANDLE;
    if (seg) {
        VkResult res = r->EndCommandBuffer(seg);
        if (res) nvg_cmd_fail(c, res, "secondary command buffer end: %d", res);
    }
    int first = x->segment == 0;
    const int empty = first && last && !seg;
    x->segment++;
    if (c->error) { uses_reset(x); return; }
    if (last && !resolve_pair_valid(x)) {
        nvg_cmd_fail(c, -1, "combined depth/stencil resolve is incompatible with ICD capabilities or target views");
        uses_reset(x); return;
    }
    /* the attachments' uses join the draws' */
    for (uint32_t i = 0; i < x->ncolor; i++) {
        if (!x->color[i].tex) continue;
        if (use_add(x, &x->color[i].use)) goto oom;
        if (last && resolves(&x->color[i]) && use_add(x, &x->color[i].res_use)) goto oom;
    }
    struct att *dsa[2] = { &x->depth, x->ds_combined ? NULL : &x->stencil };
    for (int i = 0; i < 2; i++) {
        if (!dsa[i] || !dsa[i]->tex) continue;
        if (use_add(x, &dsa[i]->use)) goto oom;
    }
    struct att *res_ds[2] = { &x->depth, &x->stencil };
    for (int i = 0; i < 2; i++)
        if (last && res_ds[i]->res && (res_ds[i]->store == NVG_STORE_RESOLVE || res_ds[i]->store == NVG_STORE_STORE_AND_RESOLVE) &&
            use_add(x, &res_ds[i]->res_use)) goto oom;
    /* an attachment the segment also reads or writes another way (a texture sampled while it is the attachment, K1 24H241
     * 18:03) is put in GENERAL by the tracker (nvg_hz_point): the pass must name that layout, not the attachment one
     * (VUID-vkCmdBeginRendering-pRenderingInfo-09592, validation layers 1.4.3xx) */
    VkImageLayout lay[3 + 8];
    struct att *all[3 + 8] = { &x->depth, &x->stencil, NULL };
    for (uint32_t i = 0; i < x->ncolor; i++) all[3 + i] = &x->color[i];
    for (uint32_t i = 0; i < 3 + x->ncolor; i++) {
        lay[i] = i < 2 ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (!all[i] || !all[i]->tex) continue;
        for (size_t u = 0; u < x->nuses; u++)
            if (x->uses[u].rid == all[i]->use.rid && x->uses[u].layout != all[i]->use.layout) { lay[i] = VK_IMAGE_LAYOUT_GENERAL; break; }
    }
    if (nvg_cmd_point(c, x->uses, x->nuses)) { uses_reset(x); return; }
    uses_reset(x);
    VkRenderingAttachmentInfo col[8], dep, sten;
    for (uint32_t i = 0; i < x->ncolor; i++) fill_att(&x->color[i], &col[i], first, last, lay[3 + i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, empty);
    fill_att(&x->depth, &dep, first, last, lay[0], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 1, empty);
    fill_att(&x->stencil, &sten, first, last, x->ds_combined ? lay[0] : lay[1], VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 1, empty);
    if (x->ds_combined) sten.imageView = x->depth.view;
    VkRenderingInfo ri = { VK_STRUCTURE_TYPE_RENDERING_INFO, NULL, seg ? VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT : 0,
                           { { 0, 0 }, x->extent }, x->layers, seg ? x->seg_view_mask : 0, x->ncolor, col,
                           dep.imageView ? &dep : NULL, sten.imageView ? &sten : NULL };
    VkCommandBuffer pcb = nvg_cb_vk(c->cb);
    for (size_t i = x->vis_segment; i < x->nvis; i++)
        r->CmdResetQueryPool(pcb, x->vis[i].pool, x->vis[i].index, 1);
    r->CmdBeginRendering(pcb, &ri);
    if (seg) r->CmdExecuteCommands(pcb, 1, &seg);
    r->CmdEndRendering(pcb);
    x->vis_segment = x->nvis;
    if (last) visibility_copy(x, pcb);
    for (uint32_t k = 0; last && k < x->ncolor; k++) {   /* the stand-ins go back to their linear textures */
        const struct att *a = &x->color[k];
        const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { x->extent.width, x->extent.height, 1 };
        if (a->linear && (a->store == NVG_STORE_STORE || a->store == NVG_STORE_STORE_AND_RESOLVE || a->store == NVG_STORE_UNKNOWN))
            nvg_blit_copy_texture(c, a->tex, 0, 0, origin, size, a->linear, 0, 0, origin);
        if (a->res_linear && resolves(a)) {
            const int deep = a->res_linear->desc.type == NVG_TEX_3D;
            const uint32_t to[3] = { 0, 0, deep ? a->res_slice : 0 };
            nvg_blit_copy_texture(c, a->res, 0, 0, origin, size, a->res_linear, deep ? 0 : a->res_slice, a->res_level, to);
        }
    }
    for (int k = 0; last && k < 2; k++) {   /* and each aspect the pass stores goes back to its own texture */
        const struct att *a = k ? &x->stencil : &x->depth;
        if (a->split && (a->store == NVG_STORE_STORE || a->store == NVG_STORE_UNKNOWN))
            nvg_blit_copy_aspect(c, a->tex, 0, 0, a->split, a->split_slice, a->split_level, k, x->extent.width, x->extent.height, x->via);
    }
    return;
oom:
    uses_reset(x);
    nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses");
}

void nvg_render_memory_barrier(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "memoryBarrier");
    if (x) segment_end(x, 0);
}
/* waitForFence:beforeStages: and sampleCountersInBuffer: inside the pass: the draws recorded so far run first (their
 * segment ends), so what the caller records next into the primary command buffer (a barrier, a timestamp) orders
 * after them and before the draws that follow. A segment with nothing recorded yet is not ended: the primary's next
 * command already comes before its pass. */
int nvg_render_break(struct nvg_cmd *c, const char *what)
{
    struct rcmd *x = enc(c, what);
    if (!x) return -1;
    if (x->seg) segment_end(x, 0);
    if (c->error) return -1;
    x->st.breaks++;
    return 0;
}
/* dispatchThreadsPerTile:. Vulkan has no tile memory, so the tile function runs as a compute kernel between two segments of
 * the pass (air2nvvm --tile): the draws so far run, the kernel reads and writes the colour attachments as storage images,
 * and the next segment loads them. An attachment the kernel cannot write as it is (no STORAGE usage: a plain render
 * target, sRGB, a level or slice of a larger texture) goes through a twin, copied in and back. Method from the driver of
 * reference (plugin/NVMTLObjects.m, commit 9b26f25, GPL-3.0-only), Copyright (C) NullMoth Systems.
 * begin: tex[n] is what the kernel's texture 120+n must be; the caller binds it and the rest with nvg_compute_* and
 * dispatches, then calls end. */
static void tile_barrier(struct nvg_cmd *c)
{
    VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL, 0, 1, &mb, 0, NULL, 0, NULL };
    PFN_vkCmdPipelineBarrier2 pb = (PFN_vkCmdPipelineBarrier2)c->d->gdpa(c->d->dev, "vkCmdPipelineBarrier2");
    if (pb) pb(nvg_cb_vk(c->cb), &di);
}
/* one sample: a converting blit; several: a raw copy between images of the same format (a blit takes one sample only) */
static void tile_copy(struct nvg_cmd *c, struct nvg_texture *src, uint32_t ss, uint32_t sm, struct nvg_texture *dst, uint32_t ds,
                      uint32_t dm, uint32_t w, uint32_t h)
{
    const uint32_t o[3] = { 0, 0, 0 }, size[3] = { w, h, 1 };
    if (src->desc.sample_count > 1) nvg_blit_copy_texture(c, src, ss, sm, o, size, dst, ds, dm, o);
    else nvg_blit_convert(c, src, ss, sm, dst, ds, dm, w, h);
}
int nvg_render_tile_begin(struct nvg_cmd *c, uint32_t samples, uint32_t *width, uint32_t *height, struct nvg_texture *tex[8], char *why, size_t why_len)
{
    nvg_say(why, why_len, "ok");
    struct rcmd *x = enc(c, "dispatchThreadsPerTile");
    if (!x || c->error) REFUSE("dispatchThreadsPerTile: no render encoder");
    if (x->layers > 1) REFUSE("dispatchThreadsPerTile on a layered pass");
    for (uint32_t i = 0; i < 8; i++)
        if (i < x->ncolor && x->color[i].tex && x->color[i].tex->desc.sample_count != samples)
            REFUSE("dispatchThreadsPerTile: colour attachment %u has %u sample(s), the tile pipeline was made for %u",
                   i, x->color[i].tex->desc.sample_count, samples);
    /* the first segment has not begun its pass: end it even with no draws, so its load action (a clear) is applied */
    if (x->seg || x->segment == 0) segment_end(x, 0);
    if (c->error) REFUSE("dispatchThreadsPerTile: the pass so far failed");
    *width = x->extent.width; *height = x->extent.height;
    x->tile_twins = 0;
    for (uint32_t i = 0; i < 8; i++) {
        tex[i] = NULL;
        if (i >= x->ncolor || !x->color[i].tex) continue;
        struct att *a = &x->color[i];
        if (!a->level && !a->base && nvg_texture_is_storage && nvg_texture_is_storage(a->tex)) { tex[i] = a->tex; continue; }
        if (!nvg_texture_create || !nvg_blit_convert || !nvg_texture_is_storage) REFUSE("dispatchThreadsPerTile: no textures package");
        uint32_t w = a->tex->desc.width >> a->level, h = a->tex->desc.height >> a->level;
        w = w ? w : 1; h = h ? h : 1;
        struct nvg_texture *t = x->tscratch[i];
        if (t && (t->desc.width != w || t->desc.height != h || t->desc.sample_count != samples ||
                  (x->color_vk[i] != t->format && t->desc.pixel_format != 115))) { nvg_texture_destroy(c->d, t); x->tscratch[i] = t = NULL; }
        if (!t) {
            struct nvg_texture_desc td = { samples > 1 ? NVG_TEX_2D_MS : NVG_TEX_2D, a->tex->desc.pixel_format, w, h, 1, 1, 1, samples,
                                           NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE,
                                           NVG_STORAGE_PRIVATE, 0, 0 };
            char twhy[160] = "";
            if (tmp_get(c->d, x->r, &td, &t, twhy, sizeof twhy)) t = NULL;
            if (samples > 1 && (!t || !nvg_texture_is_storage(t))) {
                /* a multisampled image converts only through a shader: not carried */
                tmp_give(c->d, x->r, t);   /* unused by this command buffer */
                REFUSE("dispatchThreadsPerTile: a multisampled colour attachment whose format shaders cannot write (sRGB and the like): %s", twhy);
            }
            if (!t || !nvg_texture_is_storage(t)) {   /* sRGB and the like: values travel as linear half floats */
                tmp_give(c->d, x->r, t);
                t = NULL;
                td.pixel_format = 115;   /* MTLPixelFormatRGBA16Float */
                if (tmp_get(c->d, x->r, &td, &t, twhy, sizeof twhy)) t = NULL;
            }
            if (!t) REFUSE("dispatchThreadsPerTile: no storage twin for colour attachment %u: %s", i, twhy);
            x->tscratch[i] = t;
        }
        tile_copy(c, a->tex, a->base, a->level, t, 0, 0, w, h);
        x->tile_twins |= 1u << i;
        tex[i] = t;
    }
    if (c->error) REFUSE("dispatchThreadsPerTile: copying the attachments failed");
    tile_barrier(c);
    if (nvg_compute_begin(c)) REFUSE("dispatchThreadsPerTile: a compute encoder is open");
    return 0;
}
void nvg_render_tile_end(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "dispatchThreadsPerTile");
    if (!x || !c->in_compute) return;
    /* the kernel's bindings end with it; not nvg_compute_end, which would also drop the render encoder's useResource */
    if (nvg_stage_set_texture) for (uint32_t i = 0; i < NVG_BIND_TEXTURE_COUNT; i++) nvg_stage_set_texture(c, NVG_LAYOUT_COMPUTE, i, NULL);
    c->in_compute = 0; c->kernel = NULL; c->bound = VK_NULL_HANDLE;
    tile_barrier(c);
    for (uint32_t i = 0; i < 8; i++) {
        if (!(x->tile_twins >> i & 1)) continue;
        struct att *a = &x->color[i];
        tile_copy(c, x->tscratch[i], 0, 0, a->tex, a->base, a->level, x->tscratch[i]->desc.width, x->tscratch[i]->desc.height);
    }
    x->tile_twins = 0;
    x->fetch_valid = 0;   /* [[color(n)]] copies are stale now */
    tile_barrier(c);
}

/* a sub-encoder of a parallel render encoder starts as a new encoder does: Metal's default state and no bindings,
 * in the same pass (and segment) as the one before it */
void nvg_render_reset_state(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "renderCommandEncoder (parallel)");
    if (!x) return;
    visibility_end(x);
    state_defaults(x);
    x->dyn_dirty = DYN_ALL; x->fc_rec = UINT32_MAX;   /* fill and clip too (caps.dyn_fill_clamp) */
    nvg_draw_cache_reset(&x->dc);
    for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1;
    nvg_cmd_args_encoder_end(c);   /* textures, samplers, useResource/useHeap of the packages: per encoder */
}
void nvg_render_end(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "endEncoding");
    if (!x) return;
    segment_end(x, 1);
    x->active = 0;
    x->pipe = NULL;
    nvg_cmd_args_encoder_end(c);
    struct vis_gpu *g = x->vis_gpu;
    x->vis_gpu = NULL;
    if (g) visibility_gpu_sum(c, g);
}
