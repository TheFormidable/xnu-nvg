/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_render.c, part: encoder state and the state saved for indirect command buffers. Included by nvg_render.c only, in this place: it shares that file's static helpers. */
/* ---- state -------------------------------------------------------------------------------------------------------------- */
void nvg_render_set_pipeline(struct nvg_cmd *c, struct nvg_render_pipeline *p)
{
    struct rcmd *x = enc(c, "setRenderPipelineState");
    if (!x) return;
    if (x->pipe != p) x->pipe_checked = 0;
    x->pipe = p;
}
void nvg_render_set_depth_stencil(struct nvg_cmd *c, const struct nvg_depth_stencil_desc *ds)
{
    struct rcmd *x = enc(c, "setDepthStencilState");
    if (!x) return;
    if (ds) x->ds = *ds; else nvg_depth_stencil_default(&x->ds);
    x->dyn_dirty |= DYN_DS;
}
void nvg_render_set_viewports(struct nvg_cmd *c, const double *v, uint32_t n)
{
    struct rcmd *x = enc(c, "setViewports");
    if (!x) return;
    /* Metal takes a negative height (Apple's GL renderer flips y with it, Chess on K1 12-dic): its mapping
     * y = originY + (1 - ndc) * height / 2 holds for either sign, and the record's flip below (y + height, -height) gives
     * Vulkan the same mapping, a positive height for a negative one (VK_KHR_maintenance1 allows both).
     * A zero width or height is legal in Metal and draws nothing; Vulkan wants width > 0 and height != 0, so a 1x1
     * viewport is recorded and the draws get an empty scissor (vp_empty) until a real viewport comes. znear/zfar outside
     * [0, 1] (Apple GPUs take any value) are clamped as Vulkan requires; NaN takes Metal's defaults (0, 1). Negative
     * widths (a mirrored x, which Vulkan cannot express) and non-finite values are still refused with the reason.
     * Several viewports (setViewports:count:) go to the pipelines whose vertex function picks one ([[viewport_array_index]]);
     * the others draw with the first, as on Apple's GPUs. */
    if (!n || n > NVG_RENDER_VIEWPORTS) { nvg_cmd_fail(c, -1, "setViewports with %u viewports (Metal takes 1 to %u)", n, NVG_RENDER_VIEWPORTS); return; }
    VkViewport nv[NVG_RENDER_VIEWPORTS]; uint32_t empty = 0;
    for (uint32_t i = 0; i < n; i++) {
        double vx = v[6 * i], vy = v[6 * i + 1], w = v[6 * i + 2], h = v[6 * i + 3], zn = v[6 * i + 4], zf = v[6 * i + 5];
        if (!(w >= 0) || !isfinite(w) || !isfinite(h) || !isfinite(vx) || !isfinite(vy)) {
            nvg_cmd_fail(c, -1, "setViewport %u with width %g and height %g", i, w, h); return;
        }
        if (w == 0 || h == 0) { w = 1; h = 1; empty |= 1u << i; }
        if (!(zn >= 0)) zn = 0; else if (zn > 1) zn = 1;
        if (!(zf >= 0)) zf = isnan(zf) ? 1 : 0; else if (zf > 1) zf = 1;
        nv[i] = (VkViewport){ (float)vx, (float)vy, (float)w, (float)h, (float)zn, (float)zf };
    }
    if (empty != x->vp_empty) { x->vp_empty = empty; x->dyn_dirty |= DYN_SCISSOR; }
    if (n != x->nvp || memcmp(nv, x->viewport, n * sizeof *nv)) { memcpy(x->viewport, nv, n * sizeof *nv); x->nvp = n; x->dyn_dirty |= DYN_VIEWPORT; }
}
void nvg_render_set_viewport(struct nvg_cmd *c, double vx, double vy, double w, double h, double zn, double zf)
{
    const double v[6] = { vx, vy, w, h, zn, zf };
    nvg_render_set_viewports(c, v, 1);
}
void nvg_render_set_scissors(struct nvg_cmd *c, const uint32_t *r, uint32_t n)
{
    struct rcmd *x = enc(c, "setScissorRects");
    if (!x) return;
    /* Metal's validation layer refuses a rectangle that leaves the render target; its drivers, without the layer, keep
     * the part inside, which is what the draws get here (an empty rectangle when nothing is inside). */
    if (!n || n > NVG_RENDER_VIEWPORTS) { nvg_cmd_fail(c, -1, "setScissorRects with %u rectangles (Metal takes 1 to %u)", n, NVG_RENDER_VIEWPORTS); return; }
    VkRect2D ns[NVG_RENDER_VIEWPORTS];
    for (uint32_t i = 0; i < n; i++) {
        uint32_t sx = r[4 * i], sy = r[4 * i + 1], w = r[4 * i + 2], h = r[4 * i + 3];
        if (sx > x->extent.width) sx = x->extent.width;
        if (sy > x->extent.height) sy = x->extent.height;
        if ((uint64_t)sx + w > x->extent.width) w = x->extent.width - sx;
        if ((uint64_t)sy + h > x->extent.height) h = x->extent.height - sy;
        ns[i] = (VkRect2D){ { (int32_t)sx, (int32_t)sy }, { w, h } };
    }
    if (n != x->nsc || memcmp(ns, x->scissor, n * sizeof *ns)) { memcpy(x->scissor, ns, n * sizeof *ns); x->nsc = n; x->dyn_dirty |= DYN_SCISSOR; }
}
void nvg_render_set_scissor(struct nvg_cmd *c, uint32_t sx, uint32_t sy, uint32_t w, uint32_t h)
{
    const uint32_t r[4] = { sx, sy, w, h };
    nvg_render_set_scissors(c, r, 1);
}
void nvg_render_set_cull(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setCullMode");
    if (!x) return;
    if (m > NVG_CULL_BACK) { nvg_cmd_fail(c, -1, "setCullMode %u", m); return; }
    x->cull = m; x->dyn_dirty |= DYN_RASTER;
}
/* MTLRenderCommandEncoderSPI setPrimitiveRestartEnabled:index: (Apple's GL renderer: off, GL's default, at each pass):
 * Metal restarts strips at the all-ones index always; Vulkan only at that index too, so the index itself is not ours */
void nvg_render_set_primitive_restart(struct nvg_cmd *c, int on)
{
    struct rcmd *x = enc(c, "setPrimitiveRestartEnabled");
    if (!x) return;
    x->restart_off = !on;
}
void nvg_render_set_vertex_stride(struct nvg_cmd *c, uint32_t index, uint32_t stride)
{
    struct rcmd *x = enc(c, "attributeStride");
    if (!x) return;
    if (index >= NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "attributeStride: buffer index %u", index); return; }
    x->s[0].vstride[index] = stride;
}
void nvg_render_set_winding(struct nvg_cmd *c, uint32_t w)
{
    struct rcmd *x = enc(c, "setFrontFacingWinding");
    if (!x) return;
    if (w > NVG_WINDING_COUNTER_CLOCKWISE) { nvg_cmd_fail(c, -1, "setFrontFacingWinding %u", w); return; }
    x->winding = w; x->dyn_dirty |= DYN_RASTER;
}
void nvg_render_set_fill(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setTriangleFillMode");
    if (!x) return;
    if (m == NVG_FILL_LINES && !c->d->caps.fill_mode_non_solid) { nvg_cmd_fail(c, -1, "setTriangleFillMode Lines: the device has no fillModeNonSolid feature"); return; }
    if (m > NVG_FILL_LINES) { nvg_cmd_fail(c, -1, "setTriangleFillMode %u", m); return; }
    x->fill = m;
}
void nvg_render_set_depth_clip(struct nvg_cmd *c, uint32_t m)
{
    struct rcmd *x = enc(c, "setDepthClipMode");
    if (!x) return;
    if (m == NVG_DEPTH_CLAMP && !c->d->caps.depth_clamp) { nvg_cmd_fail(c, -1, "setDepthClipMode Clamp: the device has no depthClamp feature"); return; }
    if (m > NVG_DEPTH_CLAMP) { nvg_cmd_fail(c, -1, "setDepthClipMode %u", m); return; }
    x->clip = m;
}
void nvg_render_set_depth_bias(struct nvg_cmd *c, float bias, float slope, float clamp)
{
    struct rcmd *x = enc(c, "setDepthBias");
    if (!x) return;
    if (clamp != 0 && !c->d->caps.depth_bias_clamp) { nvg_cmd_fail(c, -1, "setDepthBias with clamp %g: the device has no depthBiasClamp feature", clamp); return; }
    x->bias = bias; x->slope = slope; x->bias_clamp = clamp; x->dyn_dirty |= DYN_RASTER;
}
void nvg_render_set_color_map(struct nvg_cmd *c, const uint8_t map[8])
{
    struct rcmd *x = enc(c, "setColorAttachmentMap");
    if (!x) return;
    uint8_t m[8];
    int mapped = 0;
    for (uint32_t i = 0; i < 8; i++) {
        m[i] = map ? map[i] : (uint8_t)i;
        if (m[i] > 7) { nvg_cmd_fail(c, -1, "setColorAttachmentMap: attachment %u", m[i]); return; }
        mapped |= m[i] != i;
    }
    if (mapped == x->mapped && (!mapped || !memcmp(m, x->cmap, sizeof m))) return;
    x->mapped = (uint8_t)mapped; memcpy(x->cmap, m, sizeof m);
    x->pipe_checked = 0; x->fetch_valid = 0;
}

void nvg_render_set_depth_bounds(struct nvg_cmd *c, float lo, float hi)
{
    struct rcmd *x = enc(c, "setDepthTestBounds");
    if (!x) return;
    if (!(lo >= 0 && lo <= hi && hi <= 1)) { nvg_cmd_fail(c, -1, "depth bounds [%g, %g]", lo, hi); return; }
    if ((lo != 0 || hi != 1) && !c->d->caps.depth_bounds) { nvg_cmd_fail(c, -1, "depth bounds test: the device has no depthBounds feature"); return; }
    x->bounds_min = lo; x->bounds_max = hi; x->dyn_dirty |= DYN_BOUNDS;
}
void nvg_render_set_blend_color(struct nvg_cmd *c, float r, float g, float b, float a)
{
    struct rcmd *x = enc(c, "setBlendColor");
    if (!x) return;
    x->blend[0] = r; x->blend[1] = g; x->blend[2] = b; x->blend[3] = a; x->dyn_dirty |= DYN_BLEND;
}
void nvg_render_set_stencil_ref(struct nvg_cmd *c, uint32_t front, uint32_t back)
{
    struct rcmd *x = enc(c, "setStencilReferenceValue");
    if (!x) return;
    x->ref_front = front; x->ref_back = back; x->dyn_dirty |= DYN_REF;
}

static int stage_index(struct nvg_cmd *c, uint32_t stage)
{
    if (stage == NVG_RENDER_STAGE_VERTEX) return 0;
    if (stage == NVG_RENDER_STAGE_FRAGMENT) return 1;
    if (stage == NVG_RENDER_STAGE_OBJECT) return 2;
    nvg_cmd_fail(c, -1, "render stage %u", stage);
    return -1;
}
void nvg_render_set_buffer(struct nvg_cmd *c, uint32_t stage, uint32_t i, const struct nvg_buffer *b, uint64_t offset)
{
    struct rcmd *x = enc(c, "setBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    if (i >= NVG_ADDRESS_TABLE_ENTRIES) { nvg_cmd_fail(c, -1, "buffer index %u is past the table (%u entries)", i, NVG_ADDRESS_TABLE_ENTRIES); return; }
    struct stage *st = &x->s[s];
    st->buf[i] = b; st->off[i] = offset; st->bytes_buf[i] = VK_NULL_HANDLE;
    st->addr[i] = b ? b->address + offset : 0;
    st->table_dirty = st->uses_dirty = 1;
}
/* M12 phase 2: what an execution of a GPU-encoded ICB asks of a candidate pipeline */
/* a descriptor with attributes (Metal's descriptor always has a vertexDescriptor object, often empty) */
int nvg_render_pipeline_has_vertex_descriptor(const struct nvg_render_pipeline *p)
{
    if (!p || !p->desc.has_vertex_descriptor) return 0;
    for (int i = 0; i < 31; i++) if (p->desc.attr[i].format) return 1;
    return 0;
}
uint32_t nvg_render_pipeline_topology_class(const struct nvg_render_pipeline *p) { return p ? p->desc.topology_class : 0; }
/* M12 phase 2: a stage's address table as the next draw would bind it (unbound entries filled, entry 31 the levels table) */
int nvg_render_stage_table(struct nvg_cmd *c, uint32_t stage, uint64_t out[NVG_ADDRESS_TABLE_ENTRIES + 1])
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return -1;
    struct stage *st = &x->s[s];
    uint64_t lva = 0;
    if (nvg_texture_levels_gen && nvg_texture_levels_gen(c, stage_layout[s]) && nvg_texture_levels_table(c, stage_layout[s], &lva)) return -1;
    memcpy(out, st->addr, sizeof st->addr);
    nvg_table_fill_unbound(c, out, &x->st.unbound);
    out[NVG_ADDRESS_TABLE_ENTRIES] = lva;
    return c->error ? -1 : 0;
}
/* the next draws of the stage read their table at off in buf (TABLE_BYTES, ubo-aligned) instead of the encoder's; any
 * later setBuffer, or nvg_render_stage_table_release, makes the encoder's again */
void nvg_render_stage_table_at(struct nvg_cmd *c, uint32_t stage, VkBuffer buf, uint64_t off, VkDeviceAddress va)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    struct stage *st = &x->s[s];
    if (buf != st->set_buffer) { st->set_buffer = buf; st->set = VK_NULL_HANDLE; }
    st->dyn_off = (uint32_t)off; st->table_va = va;
    st->table_dirty = 0; st->bind_dirty = 1;
}
void nvg_render_stage_table_release(struct nvg_cmd *c, uint32_t stage)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    int s = x ? stage_index(c, stage) : -1;
    if (s >= 0) x->s[s].table_dirty = 1;
}
void nvg_render_set_offset(struct nvg_cmd *c, uint32_t stage, uint32_t i, uint64_t offset)
{
    struct rcmd *x = enc(c, "setBufferOffset");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return;
    struct stage *st = &x->s[s];
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || !st->buf[i]) { nvg_cmd_fail(c, -1, "setBufferOffset on index %u with no buffer", i); return; }
    st->off[i] = offset; st->addr[i] = st->buf[i]->address + offset;
    st->table_dirty = 1;
}
int nvg_render_set_bytes(struct nvg_cmd *c, uint32_t stage, uint32_t i, const void *data, size_t len)
{
    struct rcmd *x = enc(c, "setBytes");
    int s = x ? stage_index(c, stage) : -1;
    if (s < 0) return -1;
    if (i >= NVG_ADDRESS_TABLE_ENTRIES || len > MAX_BYTES_ARG) { nvg_cmd_fail(c, -1, "setBytes of %zu bytes at index %u", len, i); return -1; }
    /* 0 bytes is legal in Metal (WindowServer sends it while rotated, K1 14-dic): a zeroed 16-byte slot, never a failed CB */
    void *cpu; VkBuffer vb; uint64_t off; VkDeviceAddress va;
    int r = nvg_cmd_upload(c, len ? (uint32_t)len : 16u, 16, &cpu, &vb, &off, &va);
    if (r) { nvg_cmd_fail(c, r, "upload memory for setBytes: %d", r); return -1; }
    if (len) memcpy(cpu, data, len); else memset(cpu, 0, 16);
    struct stage *st = &x->s[s];
    st->buf[i] = NULL; st->off[i] = 0; st->addr[i] = va;
    st->bytes_buf[i] = vb; st->bytes_off[i] = off;
    st->table_dirty = 1;
    return 0;
}
/* ---- saved state (indirect command buffers) -------------------------------------------------------------------------- */
struct nvg_render_saved {
    struct nvg_render_pipeline *pipe;
    struct nvg_depth_stencil_desc ds;   /* the raster state an indirect command may set (M12) */
    uint32_t cull, winding, fill, clip;
    float bias, slope, bias_clamp;
    uint32_t otg[NVG_TG_SLOTS];         /* setObjectThreadgroupMemoryLength (an indirect mesh command may set it) */
    struct saved_stage {
        uint64_t addr[NVG_ADDRESS_TABLE_ENTRIES];
        const struct nvg_buffer *buf[NVG_ADDRESS_TABLE_ENTRIES];
        uint64_t off[NVG_ADDRESS_TABLE_ENTRIES];
        VkBuffer bytes_buf[NVG_ADDRESS_TABLE_ENTRIES];
        uint64_t bytes_off[NVG_ADDRESS_TABLE_ENTRIES];
    } s[NSTAGES];
    uint32_t vstride[NVG_ADDRESS_TABLE_ENTRIES];   /* the vertex stage's attributeStride (an indirect command may set it) */
};
struct nvg_render_saved *nvg_render_save(struct nvg_cmd *c)
{
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    if (!x) return NULL;
    struct nvg_render_saved *v = malloc(sizeof *v);
    if (!v) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "saving the render encoder's state"); return NULL; }
    v->pipe = x->pipe;
    v->ds = x->ds; v->cull = x->cull; v->winding = x->winding; v->fill = x->fill; v->clip = x->clip;
    v->bias = x->bias; v->slope = x->slope; v->bias_clamp = x->bias_clamp;
    memcpy(v->otg, x->otg, sizeof v->otg);
    memcpy(v->vstride, x->s[0].vstride, sizeof v->vstride);
    for (int i = 0; i < NSTAGES; i++) {
        const struct stage *st = &x->s[i];
        memcpy(v->s[i].addr, st->addr, sizeof st->addr);
        memcpy(v->s[i].buf, st->buf, sizeof st->buf);
        memcpy(v->s[i].off, st->off, sizeof st->off);
        memcpy(v->s[i].bytes_buf, st->bytes_buf, sizeof st->bytes_buf);
        memcpy(v->s[i].bytes_off, st->bytes_off, sizeof st->bytes_off);
    }
    return v;
}
void nvg_render_restore(struct nvg_cmd *c, struct nvg_render_saved *v)
{
    if (!v) return;
    struct rcmd *x = enc(c, "executeCommandsInBuffer");
    if (x) {
        if (x->pipe != v->pipe) x->pipe_checked = 0;
        x->pipe = v->pipe;
        if (memcmp(&x->ds, &v->ds, sizeof v->ds)) { x->ds = v->ds; x->dyn_dirty |= DYN_DS; }
        if (x->cull != v->cull || x->winding != v->winding || x->bias != v->bias || x->slope != v->slope || x->bias_clamp != v->bias_clamp) {
            x->cull = v->cull; x->winding = v->winding; x->bias = v->bias; x->slope = v->slope; x->bias_clamp = v->bias_clamp;
            x->dyn_dirty |= DYN_RASTER;
        }
        x->fill = v->fill; x->clip = v->clip;   /* pipeline variant keys, read at the next draw */
        memcpy(x->otg, v->otg, sizeof x->otg);  /* likewise (the object variant's threadgroup lengths) */
        memcpy(x->s[0].vstride, v->vstride, sizeof v->vstride);   /* read at the next draw, as the encoder's own */
        for (int i = 0; i < NSTAGES; i++) {
            struct stage *st = &x->s[i];
            if (!memcmp(st->addr, v->s[i].addr, sizeof st->addr) && !memcmp(st->buf, v->s[i].buf, sizeof st->buf) &&
                !memcmp(st->bytes_buf, v->s[i].bytes_buf, sizeof st->bytes_buf) &&
                !memcmp(st->bytes_off, v->s[i].bytes_off, sizeof st->bytes_off) && !memcmp(st->off, v->s[i].off, sizeof st->off))
                continue;   /* unchanged: the table already bound stays */
            memcpy(st->addr, v->s[i].addr, sizeof st->addr);
            memcpy(st->buf, v->s[i].buf, sizeof st->buf);
            memcpy(st->off, v->s[i].off, sizeof st->off);
            memcpy(st->bytes_buf, v->s[i].bytes_buf, sizeof st->bytes_buf);
            memcpy(st->bytes_off, v->s[i].bytes_off, sizeof st->bytes_off);
            st->table_dirty = st->uses_dirty = 1;
        }
    }
    free(v);
}
