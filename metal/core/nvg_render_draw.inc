/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_render.c, part: draws and indirect draws. Included by nvg_render.c only, in this place: it shares that file's static helpers. */
/* ---- draws -------------------------------------------------------------------------------------------------------------- */
/* The set with the packages' bindings for the stage: the last one when their writes (asked without a set: the hooks
 * only describe what is bound) and the table's chunk are what they were, else a new one (nvg_cmd_args_set). */
static VkDescriptorSet extra_set(struct rcmd *x, struct stage *st, int L, int also)
{
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct wsig sig[NVG_ARGS_BINDINGS];
    VkWriteDescriptorSet w[NVG_ARGS_BINDINGS];
    uint32_t n = 0;
    int known = 1;   /* every write described (one descriptor each, an image, sampler or buffer) */
    for (int i = 0; i < 2 * NVG_EXT_SLOTS && known; i++) {   /* L's writes, then also's (the merged set) */
        const struct nvg_args_hook *h = &d->args_hook[i % NVG_EXT_SLOTS];
        const int ls = i < NVG_EXT_SLOTS ? L : also;
        if (ls < 0 || !h->bound || !h->writes || !h->bound(c, ls)) continue;
        int k = h->writes(c, ls, VK_NULL_HANDLE, w, NVG_ARGS_BINDINGS);
        if (k < 0) return VK_NULL_HANDLE;
        for (int j = 0; j < k && known; j++) {
            if (n == NVG_ARGS_BINDINGS || w[j].descriptorCount != 1 || w[j].dstArrayElement) { known = 0; break; }
            struct wsig g = { w[j].dstBinding | (ls != L ? 0x80000000u : 0), (uint32_t)w[j].descriptorType, 0, 0, 0 };
            if (w[j].pImageInfo) { g.a = (uint64_t)w[j].pImageInfo->sampler; g.b = (uint64_t)w[j].pImageInfo->imageView; g.c = (uint64_t)w[j].pImageInfo->imageLayout; }
            else if (w[j].pBufferInfo) { g.a = (uint64_t)w[j].pBufferInfo->buffer; g.b = w[j].pBufferInfo->offset; g.c = w[j].pBufferInfo->range; }
            else if (w[j].pTexelBufferView) g.a = (uint64_t)w[j].pTexelBufferView[0];
            else { known = 0; break; }
            sig[n++] = g;
        }
    }
    if (known && st->xset && st->xset_buffer == st->set_buffer && n == st->nsig && !memcmp(sig, st->sig, n * sizeof *sig)) {
        x->st.sets_reused++;
        return st->xset;
    }
    VkDescriptorSet set = nvg_cmd_args_set_merged(c, L, st->set_buffer, also);
    if (!set) return VK_NULL_HANDLE;
    x->st.sets++;
    st->xset = known ? set : VK_NULL_HANDLE;
    st->xset_buffer = st->set_buffer;
    st->nsig = n;
    memcpy(st->sig, sig, n * sizeof *sig);
    return set;
}

/* the stage's table and argument set, bound in the segment, and the uses of what the stage may touch */
static int stage_bind(struct rcmd *x, int s, VkCommandBuffer cb)
{
    struct nvg_cmd *c = x->c;
    struct nvg_device *d = c->d;
    struct stage *st = &x->s[s];
    int L = stage_layout[s];
    int extra = nvg_cmd_args_bound(c, L);   /* textures, samplers ... that another package keeps for this stage */
    /* a mesh stage with an object function: the driver gives the task stage the mesh's set 0 descriptors (ronda 63), so
     * the object's textures and samplers go into the mesh's set too, at the indices the mesh leaves free */
    const int also = !s && x->pipe && x->pipe->desc.mesh && x->pipe->desc.object ? NVG_LAYOUT_OBJECT : -1;
    if (also >= 0 && nvg_cmd_args_bound(c, also)) extra = 1;
    const uint32_t lv = nvg_texture_levels_gen ? nvg_texture_levels_gen(c, L) : 0;
    if (lv != st->lv_gen) { st->lv_gen = lv; st->table_dirty = 1; }
    if (st->table_dirty) {
        void *cpu; VkBuffer buf; uint64_t off, lva = 0;
        if (lv && nvg_texture_levels_table(c, L, &lva)) return -1;
        int r = nvg_cmd_upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &cpu, &buf, &off, &st->table_va);
        if (r) { nvg_cmd_fail(c, r, "upload memory for the address table: %d", r); return -1; }
        memcpy(cpu, st->addr, sizeof st->addr);
        nvg_table_fill_unbound(c, (uint64_t *)cpu, &x->st.unbound);
        ((uint64_t *)cpu)[NVG_ADDRESS_TABLE_ENTRIES] = lva;   /* entry 31: the levels table, or 0 */
        if (buf != st->set_buffer) { st->set_buffer = buf; st->set = VK_NULL_HANDLE; }
        st->dyn_off = (uint32_t)off;
        st->table_dirty = 0; st->bind_dirty = 1;
    }
    VkDescriptorSet want;
    if (extra) {
        /* the packages' bindings (they keep no version): the last set if they are the same, else a new one */
        if (!(want = extra_set(x, st, L, also))) return -1;
    } else {
        if (!st->set) {
            if (!(st->set = nvg_cmd_args_set(c, L, st->set_buffer))) return -1;
            x->st.sets++;
        }
        want = st->set;
    }
    if (st->bind_dirty || want != st->bound) {   /* a new table offset (dynamic), a new segment or another set */
        d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, x->lay, stage_set[s], 1, &want, 1, &st->dyn_off);
        st->bound = want;
        st->bind_dirty = 0;
        if (L == NVG_LAYOUT_OBJECT) {   /* the object function reads its table by these words, not by set 3 */
            const VkPushConstantRange *pr = NULL;
            nvg_device_object_layout(d, NULL, &pr);
            const uint32_t w[2] = { (uint32_t)st->table_va, (uint32_t)(st->table_va >> 32) };
            d->vk.CmdPushConstants(cb, x->lay, pr->stageFlags, 4 * NVG_OBJECT_PUSH_TABLE, sizeof w, w);
        }
    }
    if (nvg_cmd_args_prepare(c, L, cb, x->lay, VK_PIPELINE_BIND_POINT_GRAPHICS)) return -1;
    if (st->uses_dirty) {   /* what the stage's shader may touch through its table */
        uint64_t stage_bit = s == 2 ? NVG_STAGE_TASK_SHADER : s ? NVG_STAGE_FRAGMENT_SHADER : NVG_STAGE_VERTEX_SHADER;
        if (!s && x->pipe && x->pipe->desc.tess.control_points) stage_bit |= NVG_STAGE_TESS_EVAL_SHADER;
        if (!s && x->pipe && x->pipe->desc.mesh) stage_bit = NVG_STAGE_MESH_SHADER;
        for (uint32_t i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++) {
            if (!st->buf[i]) continue;
            struct nvg_hz_use u = { st->buf[i]->rid, 0, 0, 0, 0, stage_bit, NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE | (st->buf[i]->accel ? NVG_ACCESS_AS_READ : 0), 0 };
            if (use_add(x, &u)) goto oom;
        }
        st->uses_dirty = 0;
    }
    {   /* what the packages bound for the stage, and what the encoder declared (useResource/useHeap): every draw */
        /* a mesh pipeline reads set 0 in its mesh stage: the packages say vertex (K1 15-dic, mesh-resources: a texture the
         * mesh function wrote read back before the write, the barrier waited on the vertex stage) */
        const int mesh = !s && x->pipe && x->pipe->desc.mesh;
        /* only what changed since the stage's last draw in this segment: what it added then is still in x->uses (the
         * same draws per texture and useResource list are most of a frame: No Man's Sky, 31-dic) */
        const int all = st->useg != x->useg || st->umesh != mesh;
        struct nvg_hz_use *u = nvg_cmd_uses(c);
        int n = u ? nvg_cmd_args_uses_since(c, L, u, NVG_CMD_USES, st->ustamp, all) : -1;
        if (n < 0) return -1;
        st->useg = x->useg; st->umesh = mesh;
        for (int i = 0; i < n; i++) {
            if (mesh && (u[i].stages & NVG_STAGE_VERTEX_SHADER)) u[i].stages = (u[i].stages & ~NVG_STAGE_VERTEX_SHADER) | NVG_STAGE_MESH_SHADER;
            if (use_add(x, &u[i])) goto oom;
        }
    }
    return 0;
oom:
    nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses");
    return -1;
}

static void dynamic_state(struct rcmd *x, VkCommandBuffer cb)
{
    struct rdev *r = x->r;
    uint32_t g = x->dyn_dirty;
    /* the bound pipeline's count (pipeline_viewports): viewports past the ones set repeat the first, scissor rectangles past
     * the ones set are the whole target (Metal's default); a shader index past the count is undefined in Metal too */
    const uint32_t n = x->vp_recorded;
    if (g & DYN_VIEWPORT) {
        /* Metal's clip space has y up: the viewport is flipped (negative height, Vulkan 1.1) so the image is Metal's */
        VkViewport v[NVG_RENDER_VIEWPORTS];
        for (uint32_t i = 0; i < n; i++) {
            v[i] = x->viewport[i < x->nvp ? i : 0];
            v[i].y += v[i].height;
            v[i].height = -v[i].height;
        }
        r->CmdSetViewport(cb, 0, n, v);
    }
    if (g & DYN_SCISSOR) {
        VkRect2D sc[NVG_RENDER_VIEWPORTS];
        for (uint32_t i = 0; i < n; i++) {
            uint32_t vi = i < x->nvp ? i : 0;
            if (x->vp_empty >> vi & 1) sc[i] = (VkRect2D){ { 0, 0 }, { 0, 0 } };   /* a zero-size viewport draws nothing */
            else sc[i] = i < x->nsc ? x->scissor[i] : (VkRect2D){ { 0, 0 }, x->extent };
        }
        r->CmdSetScissor(cb, 0, n, sc);
    }
    if (g & DYN_RASTER) {
        r->CmdSetCullMode(cb, (VkCullModeFlags)x->cull);
        /* Metal's winding is the one seen in its y-up clip space, which the flipped viewport keeps on screen */
        r->CmdSetFrontFace(cb, x->winding == NVG_WINDING_CLOCKWISE ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
        int bias = x->bias != 0 || x->slope != 0 || x->bias_clamp != 0;
        r->CmdSetDepthBiasEnable(cb, bias ? VK_TRUE : VK_FALSE);
        if (bias) r->CmdSetDepthBias(cb, x->bias, x->bias_clamp, x->slope);
    }
    if (g & DYN_BOUNDS && x->c->d->caps.depth_bounds) {
        const int on = x->bounds_min != 0 || x->bounds_max != 1;
        r->CmdSetDepthBoundsTestEnable(cb, on ? VK_TRUE : VK_FALSE);
        r->CmdSetDepthBounds(cb, x->bounds_min, x->bounds_max);
    }
    if (g & DYN_BLEND) r->CmdSetBlendConstants(cb, x->blend);
    if (g & DYN_DS) {
        const struct nvg_depth_stencil_desc *ds = &x->ds;
        int dt = ds->depth_compare != 7 || ds->depth_write;
        r->CmdSetDepthTestEnable(cb, dt ? VK_TRUE : VK_FALSE);
        r->CmdSetDepthWriteEnable(cb, ds->depth_write ? VK_TRUE : VK_FALSE);
        r->CmdSetDepthCompareOp(cb, (VkCompareOp)(ds->depth_compare & 7));
        int stencil = ds->front_enabled || ds->back_enabled;
        r->CmdSetStencilTestEnable(cb, stencil ? VK_TRUE : VK_FALSE);
        const struct nvg_stencil_desc *f = &ds->front, *b = &ds->back;
        struct nvg_stencil_desc def = { 7, 0, 0, 0, 0xff, 0xff };
        if (!ds->front_enabled) f = &def;
        if (!ds->back_enabled) b = &def;
        r->CmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_BIT, (VkStencilOp)(f->stencil_fail & 7), (VkStencilOp)(f->pass & 7),
                           (VkStencilOp)(f->depth_fail & 7), (VkCompareOp)(f->compare & 7));
        r->CmdSetStencilOp(cb, VK_STENCIL_FACE_BACK_BIT, (VkStencilOp)(b->stencil_fail & 7), (VkStencilOp)(b->pass & 7),
                           (VkStencilOp)(b->depth_fail & 7), (VkCompareOp)(b->compare & 7));
        r->CmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_BIT, f->read_mask);
        r->CmdSetStencilCompareMask(cb, VK_STENCIL_FACE_BACK_BIT, b->read_mask);
        r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, f->write_mask);
        r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, b->write_mask);
    }
    if (g & DYN_REF) {
        r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_BIT, x->ref_front);
        r->CmdSetStencilReference(cb, VK_STENCIL_FACE_BACK_BIT, x->ref_back);
    }
    x->dyn_dirty = 0;
}

static const VkPrimitiveTopology prim_topo[5] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
    VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP };
static const uint8_t prim_class[5] = { NVG_TOPO_POINT, NVG_TOPO_LINE, NVG_TOPO_LINE, NVG_TOPO_TRIANGLE, NVG_TOPO_TRIANGLE };

/* Framebuffer fetch ([[color(n)]]) by copies, as the reference driver does it (written here, not taken from it): a draw whose fragment
 * function reads attachments ends the segment, so what was drawn is in them, copies each to a scratch image of its own and
 * binds that at the fragment texture slot the shader reads it at (air2nvvm turns [[color(n)]] into a texel load at the
 * pixel's position, layer = the fragment's layer). The scratch images live as long as the command buffer; the copies
 * are made again only when a draw was recorded since the last ones. The slot is the encoder's binding from here on. */
/* Framebuffer fetch without copies (caps.fetch_local, NVG_FETCH_LOCAL=1; docs/ADAPTADORES.md): the same texel load reads a 2D array
 * view of the attachment itself (its level and slices), which the segment then holds in GENERAL (the tracker sees the attachment
 * read as a texture too); the pipeline has the feedback loop as dynamic state and the draw turns it on; a draw recorded since
 * the last fetch is made visible by a by-region barrier inside the pass (dynamic_rendering_local_read), so the pass is never
 * split and nothing is copied. 1 done, 0 when this draw has to take the copies (no view of that attachment), -1 failed. */
static uint32_t color_at(const struct rcmd *x, uint32_t logical) { return x->mapped ? x->cmap[logical & 7] : logical; }

static int fetch_local(struct rcmd *x, const struct nvg_render_pipeline *p)
{
    struct nvg_cmd *c = x->c;
    if (!c->d->caps.fetch_local || !nvg_texture_create_view || !nvg_texture_sampled_view || !x->r->CmdSetAttachmentFeedbackLoopEnableEXT || !x->r->CmdPipelineBarrier2)
        return 0;
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = color_at(x, (uint32_t)__builtin_ctz(m));
        struct att *a = &x->color[n];
        /* no such attachment or a multisample one: fetch_prepare refuses the draw with the reason; a stand-in (its contents
         * go back to the linear texture at the end) keeps the copies */
        if (n >= x->ncolor || !a->tex || a->tex->desc.sample_count > 1 || a->linear) return 0;
        if (x->fview[n] && x->fview_of[n] == a->view) continue;
        if (x->fview[n]) { nvg_texture_destroy(c->d, x->fview[n]); x->fview[n] = NULL; x->fview_of[n] = VK_NULL_HANDLE; }
        char why[160];
        struct nvg_texture *v = NULL;
        if (nvg_texture_create_view(c->d, a->tex, a->tex->desc.pixel_format, NVG_TEX_2D_ARRAY, a->level, 1, a->base, a->nlay, 0, &v, why, sizeof why))
            return 0;
        if (!nvg_texture_sampled_view(v)) { nvg_texture_destroy(c->d, v); return 0; }   /* a format the device cannot sample */
        x->fview[n] = v; x->fview_of[n] = a->view;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, p->desc.fetch_slot[n], x->fview[color_at(x, n)]);
    }
    return c->error ? -1 : 1;
}

static uint64_t fetch_copy_draws, fetch_local_draws;   /* nvg_render_fetch_counts */
void nvg_render_fetch_counts(uint64_t *copies, uint64_t *local)
{
    *copies = __atomic_load_n(&fetch_copy_draws, __ATOMIC_RELAXED);
    *local = __atomic_load_n(&fetch_local_draws, __ATOMIC_RELAXED);
}

/* in the pass, before a draw that reads its attachments themselves: what earlier draws (or the load) wrote is visible to it */
static void fetch_local_record(struct rcmd *x, VkCommandBuffer cb)
{
    if (!x->floop_valid) {
        VkMemoryBarrier2 mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, NULL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT };
        VkDependencyInfo di = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO, NULL,
                                VK_DEPENDENCY_BY_REGION_BIT | (VkDependencyFlags)0x8 /* VK_DEPENDENCY_FEEDBACK_LOOP_BIT_EXT */,
                                1, &mb, 0, NULL, 0, NULL };
        x->r->CmdPipelineBarrier2(cb, &di);
        x->floop_valid = 1;
    }
    x->r->CmdSetAttachmentFeedbackLoopEnableEXT(cb, VK_IMAGE_ASPECT_COLOR_BIT);
}

static int fetch_prepare(struct rcmd *x, const struct nvg_render_pipeline *p)
{
    struct nvg_cmd *c = x->c;
    if (!nvg_texture_create || !nvg_blit_copy_texture || !nvg_stage_set_texture) {
        nvg_cmd_fail(c, -1, "framebuffer fetch needs the textures package");
        return -1;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = color_at(x, (uint32_t)__builtin_ctz(m));
        if (n >= x->ncolor || !x->color[n].tex) {
            nvg_cmd_fail(c, -1, "the fragment function reads [[color(%u)]] and the pass has no colour attachment %u", n, n);
            return -1;
        }
        if (x->color[n].tex->desc.sample_count > 1) {
            nvg_cmd_fail(c, -1, "[[color(%u)]] of a multisample attachment: framebuffer fetch is not emulated for it", n);
            return -1;
        }
    }
    if (!x->fetch_valid) {
        /* the first segment has not begun its pass: end it even with no draws, so its load action (a clear) is applied */
        if (x->seg || x->segment == 0) {
            segment_end(x, 0);
            if (c->error) return -1;
        }
        for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
            uint32_t n = color_at(x, (uint32_t)__builtin_ctz(m));
            struct att *a = &x->color[n];
            uint32_t w = a->tex->desc.width >> a->level, h = a->tex->desc.height >> a->level;
            w = w ? w : 1; h = h ? h : 1;
            struct nvg_texture *sc = x->fscratch[n];
            if (sc && (sc->desc.width != w || sc->desc.height != h || sc->desc.array_length != a->nlay ||
                       sc->desc.pixel_format != a->tex->desc.pixel_format)) {
                nvg_texture_destroy(c->d, sc);
                x->fscratch[n] = sc = NULL;
            }
            if (!sc) {
                struct nvg_texture_desc td = { NVG_TEX_2D_ARRAY, a->tex->desc.pixel_format, w, h, 1, 1, a->nlay, 1, 0, NVG_STORAGE_PRIVATE, 0, 0 };
                char why[160];
                int r = tmp_get(c->d, x->r, &td, &sc, why, sizeof why);
                if (r) { nvg_cmd_fail(c, r, "framebuffer fetch copy of [[color(%u)]]: %s", n, r == -1 ? why : "no memory or a Vulkan error"); return -1; }
                x->fscratch[n] = sc;
            }
            const uint32_t origin[3] = { 0, 0, 0 }, size[3] = { w, h, 1 };
            for (uint32_t l = 0; l < a->nlay; l++) {
                nvg_blit_copy_texture(c, a->tex, a->base + l, a->level, origin, size, sc, l, 0, origin);
                if (c->error) return -1;
            }
        }
        x->fetch_valid = 1;
    }
    for (uint32_t m = p->desc.fetch_mask; m; m &= m - 1) {
        uint32_t n = (uint32_t)__builtin_ctz(m);
        nvg_stage_set_texture(c, NVG_LAYOUT_FRAGMENT, p->desc.fetch_slot[n], x->fscratch[color_at(x, n)]);
    }
    return c->error ? -1 : 0;
}

static VkCommandBuffer prepare(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype,
                               const uint32_t *mesh_local);
VkCommandBuffer nvg_render_prepare_draw(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype)
{
    return prepare(c, prim, ib, ib_off, itype, NULL);
}

/* mesh_local: a mesh draw's threadsPerMesh/ObjectThreadgroup (mesh_sizes: six words; prim and the index buffer unused), NULL for the other draws */
static VkCommandBuffer prepare(struct nvg_cmd *c, uint32_t prim, const struct nvg_buffer *ib, uint64_t ib_off, uint32_t itype,
                               const uint32_t *mesh_local)
{
    struct rcmd *x = enc(c, "draw");
    if (!x || c->error) return VK_NULL_HANDLE;
    struct nvg_render_pipeline *p = x->pipe;
    if (!p) { nvg_cmd_fail(c, -1, "draw with no render pipeline"); return VK_NULL_HANDLE; }
    const int mesh = mesh_local != NULL;
    if (mesh != (p->desc.mesh != 0)) {
        nvg_cmd_fail(c, -1, mesh ? "drawMeshThreadgroups with a pipeline that has no mesh function" : "a vertex draw with a mesh pipeline (drawMeshThreadgroups draws it)");
        return VK_NULL_HANDLE;
    }
    if (mesh && p->desc.object && !mesh_local[3]) {
        nvg_cmd_fail(c, -1, "a mesh draw with an object function and no threadsPerObjectThreadgroup (indirect command buffers: not yet)");
        return VK_NULL_HANDLE;
    }
    if (mesh) prim = NVG_PRIM_TRIANGLE;
    if (prim > NVG_PRIM_PATCH) { nvg_cmd_fail(c, -1, "draw with primitive type %u", prim); return VK_NULL_HANDLE; }
    const int tess = p->desc.tess.control_points != 0;
    if (tess != (prim == NVG_PRIM_PATCH)) {
        nvg_cmd_fail(c, -1, tess ? "a tessellated pipeline draws patches only (drawPatches), not primitive type %u" : "drawPatches with a pipeline that is not tessellated (primitive type %u)", prim);
        return VK_NULL_HANDLE;
    }
    if (tess && !x->tess_buf) { nvg_cmd_fail(c, -1, "drawPatches with no tessellation factor buffer (setTessellationFactorBuffer)"); return VK_NULL_HANDLE; }
    if (tess && ((ib != NULL) != (p->desc.tess.cp_index_type != NVG_TESS_CP_INDEX_NONE))) {
        nvg_cmd_fail(c, -1, ib ? "drawPatches with a control point index buffer but a pipeline with no control point index type" : "drawPatches with no control point index buffer but a pipeline with a control point index type");
        return VK_NULL_HANDLE;
    }
    if (!x->pipe_checked) {
        /* the sample count must be the pass's; attachment formats that are not the pass's (RGBA8 on a BGRA8 target, a depth
         * format the pass does not have) draw into the pass's attachments, as Apple's GPUs do: a variant for them (C-081, C-099) */
        if ((uint32_t)p->samples != x->samples) { nvg_cmd_fail(c, -1, "the pipeline's sample count %u is not the pass's %u", (unsigned)p->samples, x->samples); return VK_NULL_HANDLE; }
        struct rfmt f;
        memset(&f, 0, sizeof f);
        if (x->mapped) { f.mapped = 1; memcpy(f.map, x->cmap, sizeof f.map); }
        memcpy(f.color, x->pass_fmt, sizeof f.color); f.depth = x->pass_depth_fmt; f.stencil = x->pass_stencil_fmt;
        x->pipe_fkey = fmt_key(p, &f);
        if (x->pipe_fkey == UINT64_MAX) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render pipeline: no memory for the pass's formats"); return VK_NULL_HANDLE; }
        x->pipe_checked = 1;
        x->last_vp = VK_NULL_HANDLE;   /* the remembered variant was another pipeline's or pass's */
    }
    if (p->view_mask != x->view_mask) {   /* the pass's view mask is the pipeline's (one pipeline, one amplification count) */
        nvg_cmd_fail(c, -1, x->view_mask ? "the encoder's vertex amplification count is not the one the pipeline was made for (maxVertexAmplificationCount)"
                                         : "the pipeline amplifies vertices (maxVertexAmplificationCount %u) and the encoder's count is 1",
                     (unsigned)__builtin_popcount(p->view_mask));
        return VK_NULL_HANDLE;
    }
    uint32_t cls = tess || mesh ? NVG_TOPO_TRIANGLE : prim_class[prim];
    uint32_t mk = 0;
    if (mesh && !(mk = mesh_key(p, mesh_local))) { nvg_cmd_fail(c, VK_ERROR_TOO_MANY_OBJECTS, "mesh pipeline: too many threadgroup sizes"); return VK_NULL_HANDLE; }
    if (!tess && !mesh && p->desc.topology_class && p->desc.topology_class != cls) {
        nvg_cmd_fail(c, -1, "primitive type %u is not of the pipeline's topology class %u", prim, p->desc.topology_class);
        return VK_NULL_HANDLE;
    }
    char why[160];
    VkPipeline vp;
    const int dfc = c->d->caps.dyn_fill_clamp && x->r->CmdSetPolygonModeEXT && x->r->CmdSetDepthClampEnableEXT;   /* PA8 */
    uint64_t vkey = x->pipe_fkey | cls | (dfc ? 0 : (uint64_t)x->fill << 2 | (uint64_t)x->clip << 3) | mk | (x->nsloc ? NVG_KEY_SLOC : 0);
    unsigned gen = __atomic_load_n(&p->gen, __ATOMIC_ACQUIRE);
    if (x->last_vp && x->last_key == vkey && x->last_gen == gen) vp = x->last_vp;   /* same state as the last draw (PA8) */
    else {
        VkResult res = variant(p, vkey, &vp, why, sizeof why);
        if (res) { nvg_cmd_fail(c, res, "render pipeline variant: %s", why); return VK_NULL_HANDLE; }
        x->last_key = vkey; x->last_vp = vp; x->last_gen = gen;
    }
    int local = 0;
    if (p->desc.fetch_mask) {
        local = fetch_local(x, p);
        if (local < 0 || (!local && fetch_prepare(x, p))) return VK_NULL_HANDLE;
        __atomic_add_fetch(local ? &fetch_local_draws : &fetch_copy_draws, 1, __ATOMIC_RELAXED);
    }
    VkCommandBuffer cb = segment(x);
    if (!cb) return VK_NULL_HANDLE;
    if (local) fetch_local_record(x, cb);
    x->fetch_valid = 0; x->floop_valid = 0;   /* this draw writes the attachments */
    struct nvg_device *d = c->d;
    struct rdev *r = x->r;
    if (vp != x->bound) {
        d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vp); x->bound = vp;
        if (x->nsloc) {   /* VkSampleLocationsInfoEXT: one pixel's grid, the pass's positions */
            struct { VkStructureType sType; const void *pNext; VkSampleCountFlagBits per; VkExtent2D grid; uint32_t n; const float *loc; }
                li = { (VkStructureType)1000143000, NULL, (VkSampleCountFlagBits)x->samples, { 1, 1 }, x->nsloc, &x->sloc[0][0] };
            r->CmdSetSampleLocationsEXT(cb, &li);
        }
    }
    {   /* a pipeline with another viewport count needs them all again */
        uint32_t n = pipeline_viewports(p);
        if (n != x->vp_recorded) { x->vp_recorded = n; x->dyn_dirty |= DYN_VIEWPORT | DYN_SCISSOR; }
    }
    if (x->dyn_dirty) dynamic_state(x, cb);
    if (dfc) {
        const uint32_t fc = x->fill << 1 | x->clip;
        if (fc != x->fc_rec) {
            r->CmdSetPolygonModeEXT(cb, x->fill ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL);
            r->CmdSetDepthClampEnableEXT(cb, x->clip ? VK_TRUE : VK_FALSE);
            x->fc_rec = fc;
        }
    }
    if (tess) {   /* topology and restart are the pipeline's; the control stage gets the factors' address and the scale by push words */
        const VkPushConstantRange *pr = NULL;
        nvg_device_graphics_layout(d, NULL, &pr);
        uint32_t w[NVG_PUSH_CONSTANT_BYTES / 4];
        memset(w, 0, sizeof w);
        const float scale = x->tess_scale_set ? x->tess_scale : 1.0f;
        memcpy(&w[NVG_TESS_PUSH_SCALE], &scale, sizeof scale);
        uint64_t fa = x->tess_buf->address + x->tess_off;
        w[NVG_TESS_PUSH_FACTORS] = (uint32_t)fa; w[NVG_TESS_PUSH_FACTORS + 1] = (uint32_t)(fa >> 32);
        d->vk.CmdPushConstants(cb, x->r->layout, pr->stageFlags, 0, sizeof w, w);
        struct nvg_hz_use fu = { x->tess_buf->rid, 0, 0, 0, 0, NVG_STAGE_TESS_CONTROL_SHADER, NVG_ACCESS_SHADER_READ, 0 };
        if (use_add(x, &fu)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
    } else if (!mesh) {
    int er;
    uint32_t restart = ib && !x->restart_off && (prim == NVG_PRIM_LINE_STRIP || prim == NVG_PRIM_TRIANGLE_STRIP);   /* Metal: always on for strips */
    if (nvg_draw_cache_topology(&x->dc, prim_topo[prim], restart, &er)) r->CmdSetPrimitiveTopology(cb, prim_topo[prim]);
    else x->st.binds_skipped++;
    if (er) r->CmdSetPrimitiveRestartEnable(cb, restart ? VK_TRUE : VK_FALSE);
    }
    {   /* an object pipeline binds with the object layout (other push range: not compatible with the graphics one), so a
         * switch binds every set again */
        const VkPipelineLayout want = p->desc.object ? r->olayout : r->layout;
        if (want != x->lay) { x->lay = want; for (int s = 0; s < NSTAGES; s++) x->s[s].bind_dirty = 1; }
    }
    for (int s = 0; s < NSTAGES; s++) if ((s < 2 || p->desc.object) && stage_bind(x, s, cb)) return VK_NULL_HANDLE;
    /* vertex buffers the vertex descriptor reads: the vertex stage's [[buffer(n)]] */
    struct stage *vs = &x->s[0];
    for (uint32_t m = p->vb_mask; m; m &= m - 1) {
        uint32_t b = (uint32_t)__builtin_ctz(m);
        VkBuffer vb; uint64_t off;
        if (vs->buf[b]) { vb = vs->buf[b]->buffer; off = vs->off[b]; }
        else if (vs->bytes_buf[b]) {
            vb = vs->bytes_buf[b]; off = vs->bytes_off[b];
        } else { nvg_cmd_fail(c, -1, "the vertex descriptor reads buffer %u, which is not set", b); return VK_NULL_HANDLE; }
        if (p->desc.dynamic_stride_mask) {   /* the state is dynamic for every binding: each takes its stride with it */
            VkDeviceSize st = 0;
            if (p->desc.dynamic_stride_mask & (1u << b)) st = vs->vstride[b];
            else for (uint32_t k = 0; k < p->nvb; k++) if (p->vb[k].binding == b) st = p->vb[k].stride;
            if (st % 4) { nvg_cmd_fail(c, -1, "vertex buffer %u: attributeStride %llu is not a multiple of 4", b, (unsigned long long)st); return VK_NULL_HANDLE; }
            nvg_draw_cache_vertex(&x->dc, b, (uint64_t)vb, off, 1);
            r->CmdBindVertexBuffers2(cb, b, 1, &vb, &off, NULL, &st);
        } else if (nvg_draw_cache_vertex(&x->dc, b, (uint64_t)vb, off, 0)) r->CmdBindVertexBuffers(cb, b, 1, &vb, &off);
        else x->st.binds_skipped++;
        if (vs->buf[b]) {
            struct nvg_hz_use u = { vs->buf[b]->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_VERTEX_ATTRIBUTE_READ, 0 };
            if (use_add(x, &u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
        }
    }
    if (ib) {
        VkIndexType it = itype == NVG_INDEX_UINT32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
        if (nvg_draw_cache_index(&x->dc, (uint64_t)ib->buffer, ib_off, it)) r->CmdBindIndexBuffer(cb, ib->buffer, ib_off, it);
        else x->st.binds_skipped++;
        struct nvg_hz_use u = { ib->rid, 0, 0, 0, 0, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_INDEX_READ, 0 };
        if (use_add(x, &u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "render encoder uses"); return VK_NULL_HANDLE; }
    }
    x->st.draws++;
    return cb;
}

/* [[stencil]] export without VK_EXT_shader_stencil_export (NVIDIA offers none): as the reference driver and Blender
 * do where it is missing. The fragment drops itself where (value & word) == 0 with a non-zero push word
 * NVG_STENCIL_PUSH_WORD. The draw runs once with word 0 and reference 0 (colour, depth, and the write-masked stencil
 * bits cleared where the stencil op replaces), then once per write-mask bit b with only b writable, reference b, word b
 * and no depth writes (the depth test made EQUAL where the first pass wrote depth), and the encoder's state back.
 * Exact for Replace ops with an Always compare; a blended pipeline gets its colour blended once per pass (logged). */
static int semu_pass(struct nvg_cmd *c, struct rcmd *x, VkCommandBuffer cb, unsigned pass)
{
    const struct nvg_render_pipeline *p = x->pipe;
    if (!p || !p->desc.stencil_export) return pass == 0;
    struct nvg_device *d = c->d;
    const struct nvg_depth_stencil_desc *ds = &x->ds;
    const uint32_t wf = ds->front_enabled ? ds->front.write_mask : 0, wb = ds->back_enabled ? ds->back.write_mask : 0, m = (wf | wb) & 0xffu;
    const VkPushConstantRange *pr = NULL;
    const VkPipelineLayout pl = pipe_layout(d, &p->desc, &pr);
    uint32_t bit = 0;
    if (pass) {   /* the pass'th set bit of the write mask */
        unsigned k = 0;
        for (uint32_t b = 1; b <= 0x80u; b <<= 1) if ((m & b) && ++k == pass) { bit = b; break; }
        if (!bit) {   /* past the last bit: the encoder's state back, and no more passes */
            if (pass > 1) {
                x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, ds->front_enabled ? ds->front.write_mask : 0xff);
                x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, ds->back_enabled ? ds->back.write_mask : 0xff);
                x->r->CmdSetDepthWriteEnable(cb, ds->depth_write ? VK_TRUE : VK_FALSE);
                x->r->CmdSetDepthCompareOp(cb, (VkCompareOp)(ds->depth_compare & 7));
            }
            x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_BIT, x->ref_front);
            x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_BACK_BIT, x->ref_back);
            return 0;
        }
    }
    if (pass == 0) {
        static int said;
        int blends = 0;
        for (uint32_t i = 0; i < 8; i++) blends |= p->desc.color[i].pixel_format && p->desc.color[i].blending;
        if (!said++ && (blends || (ds->front_enabled && ds->front.compare != 7) || (ds->back_enabled && ds->back.compare != 7)))
            fprintf(stderr, "nvg: [[stencil]] export is drawn once per write-mask bit (no VK_EXT_shader_stencil_export): "
                            "exact only for an Always stencil compare without blending\n");
    } else if (pass == 1) {
        x->r->CmdSetDepthWriteEnable(cb, VK_FALSE);
        if (ds->depth_write) x->r->CmdSetDepthCompareOp(cb, VK_COMPARE_OP_EQUAL);
    }
    d->vk.CmdPushConstants(cb, pl, pr->stageFlags, 4 * NVG_STENCIL_PUSH_WORD, 4, &bit);
    if (pass) {
        x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, wf & bit);
        x->r->CmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, wb & bit);
    }
    x->r->CmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, bit);
    return 1;
}
#define SEMU_DRAW(x, cb, DRAW) do { for (unsigned semu_ = 0; semu_pass(c, (x), (cb), semu_); semu_++) { DRAW; } } while (0)

int nvg_render_draw(struct nvg_cmd *c, uint32_t prim, uint32_t start, uint32_t count, uint32_t instances, uint32_t base_instance)
{
    if (!count || !instances) return 0;   /* Metal draws nothing */
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, NULL, 0, 0);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    SEMU_DRAW(x, cb, x->r->CmdDraw(cb, count, instances, start, base_instance));
    return 0;
}

/* a mesh draw's threadgroup sizes, each >= 1: mesh in l[0..2], object in l[3..5] (0 without an object function), checked
 * against the device; the object function's threadgroup memory in l[6..] (the encoder's setObjectThreadgroupMemoryLength,
 * only with an object function); -1 when refused */
static int mesh_sizes(struct nvg_cmd *c, const uint32_t mesh_local[3], const uint32_t *object_local, uint32_t l[NVG_MESH_KEY_WORDS])
{
    const struct nvg_device_caps *cp = &c->d->caps;
    memset(l, 0, NVG_MESH_KEY_WORDS * sizeof *l);
    for (int i = 0; i < 3; i++) { l[i] = mesh_local[i] ? mesh_local[i] : 1; l[3 + i] = object_local ? (object_local[i] ? object_local[i] : 1) : 0; }
    if ((uint64_t)l[0] * l[1] * l[2] > cp->max_mesh_invocations) {
        nvg_cmd_fail(c, -1, "threadsPerMeshThreadgroup %ux%ux%u past the device's %u threads", l[0], l[1], l[2], cp->max_mesh_invocations);
        return -1;
    }
    if (object_local && (uint64_t)l[3] * l[4] * l[5] > cp->max_task_invocations) {
        nvg_cmd_fail(c, -1, "threadsPerObjectThreadgroup %ux%ux%u past the device's %u threads", l[3], l[4], l[5], cp->max_task_invocations);
        return -1;
    }
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    if (object_local && x) memcpy(l + 6, x->otg, sizeof x->otg);
    return 0;
}
/* the object threadgroup size goes with the pipeline: Metal ignores it without an object function */
static const uint32_t *object_size(struct nvg_cmd *c, const uint32_t *object_local)
{
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    return x && x->pipe && x->pipe->desc.object ? object_local : NULL;
}

int nvg_render_set_object_threadgroup_bytes(struct nvg_cmd *c, uint32_t i, uint32_t len)
{
    struct rcmd *x = enc(c, "setObjectThreadgroupMemoryLength");
    if (!x) return -1;
    if (i >= NVG_TG_SLOTS) { nvg_cmd_fail(c, -1, "setObjectThreadgroupMemoryLength: index %u (the device has %u)", i, NVG_TG_SLOTS); return -1; }
    uint32_t v = (uint32_t)(((uint64_t)len + 15) & ~(uint64_t)15), sum = 0;
    for (uint32_t k = 0; k < NVG_TG_SLOTS; k++) sum += k == i ? v : x->otg[k];
    if (sum > c->d->caps.max_task_shared) {
        nvg_cmd_fail(c, -1, "setObjectThreadgroupMemoryLength: %u bytes of object threadgroup memory, the device has %u", sum, c->d->caps.max_task_shared);
        return -1;
    }
    x->otg[i] = v;
    return 0;
}

int nvg_render_draw_mesh(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t mesh_local[3], const uint32_t object_local[3])
{
    if (!groups[0] || !groups[1] || !groups[2]) return 0;   /* Metal draws nothing */
    if (!enc(c, "drawMeshThreadgroups")) return -1;
    const uint32_t *ol = object_size(c, object_local);
    uint32_t l[NVG_MESH_KEY_WORDS];
    if (mesh_sizes(c, mesh_local, ol, l)) return -1;
    const struct nvg_device_caps *cp = &c->d->caps;
    const uint32_t *gmax = ol ? cp->max_task_groups : cp->max_mesh_groups;   /* with an object function the grid is object threadgroups */
    for (int i = 0; i < 3; i++)
        if (groups[i] > gmax[i]) { nvg_cmd_fail(c, -1, "%u %s threadgroups in dimension %d past the device's %u", groups[i], ol ? "object" : "mesh", i, gmax[i]); return -1; }
    VkCommandBuffer cb = prepare(c, 0, NULL, 0, 0, l);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    x->r->CmdDrawMeshTasksEXT(cb, groups[0], groups[1], groups[2]);
    return 0;
}

__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b);
/* drawMeshThreadgroupsWithIndirectBuffer: (M11): Metal's MTLDispatchThreadgroupsIndirectArguments (three uint32) is
 * VkDrawMeshTasksIndirectCommandEXT (object threadgroups when the pipeline has an object function, as in Metal) */
int nvg_render_draw_mesh_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t mesh_local[3],
                                  const uint32_t object_local[3])
{
    if (!enc(c, "drawMeshThreadgroupsWithIndirectBuffer")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect mesh draw without an indirect buffer"); return -1; }
    if (off % 4 || off > b->length || b->length - off < 12) {
        nvg_cmd_fail(c, -1, "drawMeshThreadgroupsWithIndirectBuffer: offset %llu of a %llu-byte buffer", (unsigned long long)off, (unsigned long long)b->length);
        return -1;
    }
    uint32_t l[NVG_MESH_KEY_WORDS];
    if (mesh_sizes(c, mesh_local, object_size(c, object_local), l)) return -1;
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = prepare(c, 0, NULL, 0, 0, l);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    if (!x->r->CmdDrawMeshTasksIndirectEXT) { nvg_cmd_fail(c, -1, "drawMeshThreadgroupsWithIndirectBuffer: no entry point"); return -1; }
    x->r->CmdDrawMeshTasksIndirectEXT(cb, b->buffer, off, 1, 12);
    return 0;
}

int nvg_render_set_tess_factors(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t offset, uint64_t instance_stride)
{
    struct rcmd *x = enc(c, "setTessellationFactorBuffer");
    if (!x) return -1;
    if (b && (offset % 2 || offset > b->length)) { nvg_cmd_fail(c, -1, "tessellation factor buffer offset %llu (half factors, buffer of %llu bytes)", (unsigned long long)offset, (unsigned long long)b->length); return -1; }
    if (instance_stride) { nvg_cmd_fail(c, -1, "tessellation factor instance stride %llu: per-instance factors are not supported", (unsigned long long)instance_stride); return -1; }
    x->tess_buf = b; x->tess_off = offset; x->tess_stride = instance_stride;
    return 0;
}
void nvg_render_set_tess_factor_scale(struct nvg_cmd *c, float scale)
{
    struct rcmd *x = enc(c, "setTessellationFactorScale");
    if (!x) return;
    x->tess_scale = scale; x->tess_scale_set = 1;
}

int nvg_render_draw_patches(struct nvg_cmd *c, uint32_t patch_start, uint32_t patch_count, const struct nvg_buffer *patch_index,
                            const struct nvg_buffer *cp_index, uint64_t cp_index_offset, uint32_t instances, uint32_t base_instance)
{
    struct rcmd *x = enc(c, "drawPatches");
    if (!x) return -1;
    struct nvg_render_pipeline *p = x->pipe;
    if (!p || !p->desc.tess.control_points) { nvg_cmd_fail(c, -1, "drawPatches with %s", p ? "a pipeline that is not tessellated" : "no render pipeline"); return -1; }
    if (patch_index) { nvg_cmd_fail(c, -1, "drawPatches with a patch index buffer: not supported"); return -1; }
    if (patch_start) { nvg_cmd_fail(c, -1, "drawPatches with patchStart %u: the patch numbering of a start other than 0 is not measured", patch_start); return -1; }
    const uint32_t n = p->desc.tess.control_points;
    if (patch_count > 0xffffffffu / n) { nvg_cmd_fail(c, -1, "drawPatches: %u patches of %u control points overflow", patch_count, n); return -1; }
    uint32_t isz = p->desc.tess.cp_index_type == NVG_TESS_CP_INDEX_UINT32 ? 4 : 2;
    if (cp_index) {
        if (cp_index_offset % isz) { nvg_cmd_fail(c, -1, "control point index buffer offset %llu is not a multiple of %u", (unsigned long long)cp_index_offset, isz); return -1; }
        if (cp_index_offset > cp_index->length || (uint64_t)patch_count * n > (cp_index->length - cp_index_offset) / isz) {
            nvg_cmd_fail(c, -1, "%u patches of control point indices at offset %llu read past the index buffer", patch_count, (unsigned long long)cp_index_offset);
            return -1;
        }
    }
    if (!patch_count || !instances) return 0;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, NVG_PRIM_PATCH, cp_index, cp_index_offset,
                                                 p->desc.tess.cp_index_type == NVG_TESS_CP_INDEX_UINT32 ? NVG_INDEX_UINT32 : NVG_INDEX_UINT16);
    if (!cb) return -1;
    if (cp_index) x->r->CmdDrawIndexed(cb, patch_count * n, instances, 0, 0, base_instance);
    else x->r->CmdDraw(cb, patch_count * n, instances, 0, base_instance);
    return 0;
}

int nvg_render_draw_indexed(struct nvg_cmd *c, uint32_t prim, uint32_t count, uint32_t itype, const struct nvg_buffer *ib,
                            uint64_t ib_off, uint32_t instances, int32_t base_vertex, uint32_t base_instance)
{
    if (!ib) { nvg_cmd_fail(c, -1, "drawIndexedPrimitives with no index buffer"); return -1; }
    if (itype > NVG_INDEX_UINT32) { nvg_cmd_fail(c, -1, "index type %u", itype); return -1; }
    uint32_t isz = itype == NVG_INDEX_UINT32 ? 4 : 2;
    if (ib_off % isz) { nvg_cmd_fail(c, -1, "index buffer offset %llu is not a multiple of %u", (unsigned long long)ib_off, isz); return -1; }
    /* Subtraction avoids wrapping the offset plus the index span. */
    if (ib_off > ib->length || (uint64_t)count > (ib->length - ib_off) / isz) { nvg_cmd_fail(c, -1, "%u indices at offset %llu read past the index buffer", count, (unsigned long long)ib_off); return -1; }
    if (!count || !instances) return 0;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, ib_off, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    SEMU_DRAW(x, cb, x->r->CmdDrawIndexed(cb, count, instances, 0, base_vertex, base_instance));
    return 0;
}

struct nvg_render_stats nvg_render_stats(struct nvg_cmd *c)
{
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    struct nvg_render_stats s = { 0 };
    return x ? x->st : s;
}

/* ---- indirect draws (the arguments package records them: nvg_args.h) ------------------------------------------------ */
/* Until nvg_args.c is linked, these weak definitions stand in: the use is the one an indirect buffer has, the draws fail
 * the command buffer with the reason (never a draw that silently does nothing). nvg_args.c's own replace them. */
__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b);
__attribute__((weak)) int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
__attribute__((weak)) int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
__attribute__((weak)) struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b)
{
    return (struct nvg_hz_use){ b->rid, 0, 0, 0, 0, NVG_STAGE_DRAW_INDIRECT, NVG_ACCESS_INDIRECT_COMMAND_READ, 0 };
}
__attribute__((weak)) int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    (void)cb; (void)b; (void)off;
    nvg_cmd_fail(c, -1, "drawPrimitives:indirectBuffer: needs the arguments package (nvg_args.c), not linked");
    return -1;
}
__attribute__((weak)) int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    (void)cb; (void)b; (void)off;
    nvg_cmd_fail(c, -1, "drawIndexedPrimitives:indirectBuffer: needs the arguments package (nvg_args.c), not linked");
    return -1;
}
__attribute__((weak)) int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off,
                                                 uint32_t count, uint32_t stride, int indexed);
__attribute__((weak)) int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off,
                                                 uint32_t count, uint32_t stride, int indexed)
{
    (void)cb; (void)b; (void)off; (void)count; (void)stride; (void)indexed;
    nvg_cmd_fail(c, -1, "executeCommandsInBuffer (GPU-encoded) needs the arguments package (nvg_args.c), not linked");
    return -1;
}
static int indirect_draw(struct nvg_cmd *c, uint32_t prim, uint32_t itype, const struct nvg_buffer *ib, uint64_t ib_off,
                         const struct nvg_buffer *b, uint64_t off)
{
    if (!enc(c, ib ? "drawIndexedPrimitives:indirectBuffer:" : "drawPrimitives:indirectBuffer:")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect draw without an indirect buffer"); return -1; }
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, ib_off, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    int rc = 0;
    SEMU_DRAW(x, cb, if ((rc = ib ? nvg_args_draw_indexed_indirect(c, cb, b, off) : nvg_args_draw_indirect(c, cb, b, off))) return rc);
    return rc;
}
int nvg_render_draw_indirect_n(struct nvg_cmd *c, uint32_t prim, uint32_t itype, const struct nvg_buffer *ib, const struct nvg_buffer *b,
                               uint64_t off, uint32_t count, uint32_t stride)
{
    if (!enc(c, "executeCommandsInBuffer")) return -1;
    if (!b) { nvg_cmd_fail(c, -1, "an indirect draw without an indirect buffer"); return -1; }
    if (!count) return 0;
    struct nvg_hz_use u = nvg_args_indirect_use(b);
    if (nvg_render_use(c, &u, 1)) return -1;
    VkCommandBuffer cb = nvg_render_prepare_draw(c, prim, ib, 0, itype);
    if (!cb) return -1;
    struct rcmd *x = nvg_cmd_ext(c, NVG_EXT_RENDER, NULL, NULL);
    int rc = 0;
    SEMU_DRAW(x, cb, if ((rc = nvg_args_draw_indirect_n(c, cb, b, off, count, stride, ib != NULL))) return rc);
    return rc;
}
int nvg_render_draw_indirect(struct nvg_cmd *c, uint32_t primitive, const struct nvg_buffer *indirect, uint64_t offset)
{
    return indirect_draw(c, primitive, 0, NULL, 0, indirect, offset);
}
int nvg_render_draw_indexed_indirect(struct nvg_cmd *c, uint32_t primitive, uint32_t index_type, const struct nvg_buffer *index_buffer,
                                     uint64_t index_offset, const struct nvg_buffer *indirect, uint64_t offset)
{
    if (!index_buffer) { nvg_cmd_fail(c, -1, "drawIndexedPrimitives:indirectBuffer: without an index buffer"); return -1; }
    /* Indirect counts are GPU data; the binding itself still has a statically checkable type and range. */
    if (index_type > NVG_INDEX_UINT32) { nvg_cmd_fail(c, -1, "index type %u", index_type); return -1; }
    const uint32_t isz = index_type == NVG_INDEX_UINT32 ? 4 : 2;
    if (index_offset % isz) { nvg_cmd_fail(c, -1, "index buffer offset %llu is not a multiple of %u", (unsigned long long)index_offset, isz); return -1; }
    if (index_offset >= index_buffer->length || index_buffer->length - index_offset < isz) {
        nvg_cmd_fail(c, -1, "indirect index binding reads past the index buffer"); return -1;
    }
    return indirect_draw(c, primitive, index_type, index_buffer, index_offset, indirect, offset);
}

/* setVertexAmplificationCount:viewMappings: (M10) as a multiview pass: view i to slice i of every attachment and
 * viewport 0 (mappings NULL is Metal's default for that). Another routing is refused, as is a count past the pass's
 * slices. The draws recorded so far keep their own view mask (their segment ends). */
void nvg_render_set_amplification(struct nvg_cmd *c, uint32_t count, const uint32_t (*map)[2])
{
    struct rcmd *x = enc(c, "setVertexAmplificationCount");
    if (!x) return;
    uint32_t mask = 0;
    if (count > 1) {
        if (!c->d->caps.multiview || count > c->d->caps.multiview) { nvg_cmd_fail(c, -1, "vertex amplification %u: the device has %u views", count, c->d->caps.multiview); return; }
        for (uint32_t i = 0; map && i < count; i++)
            if (map[i][0] != i || map[i][1] != 0) {
                nvg_cmd_fail(c, -1, "vertex amplification view %u: render target offset %u, viewport offset %u (only view i to slice i and viewport 0 map to multiview)",
                             i, map[i][0], map[i][1]);
                return;
            }
        if (count > (x->layers ? x->layers : 1)) { nvg_cmd_fail(c, -1, "vertex amplification %u: the pass has %u slices (renderTargetArrayLength)", count, x->layers); return; }
        mask = count == 32 ? 0xffffffffu : (1u << count) - 1u;
    }
    if (mask == x->view_mask) return;
    if (x->seg) segment_end(x, 0);
    x->view_mask = mask;
}
