/* nvg_args_comandos.inc: trozo de nvg_args.c, que lo incluye; no se compila solo. */
/* ==== per-command-buffer state ======================================================================================= */
struct args_cmd {
    struct nvg_hz_use *u; size_t n, cap;
    uint32_t gen;   /* changes when an entry of u changes or u empties; adding one only grows n (the hook's stamp) */
    /* where the heap was last bound, per bind point (graphics, compute): every NVGMetal layout is the device's fixed
     * one for its bind point, so sets 0 and 1 bound since then with that layout left set 2 as it was */
    struct { VkCommandBuffer cb; VkPipelineLayout layout; VkDescriptorSet set; } heap_at[2];
};
static void *cmd_make(struct nvg_cmd *c) { (void)c; return calloc(1, sizeof(struct args_cmd)); }
static void cmd_release(struct nvg_cmd *c, void *p)
{
    (void)c;
    struct args_cmd *x = p;
    free(x->u);
    free(x);
}
static struct args_cmd *cmd_state(struct nvg_cmd *c) { return nvg_cmd_ext(c, NVG_EXT_ARGS, cmd_make, cmd_release); }

int nvg_args_bind_heap(struct nvg_cmd *c, VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout layout)
{
    struct nvg_device *d = c->d;
    VkDescriptorSet s = nvg_args_heap_set(d);
    if (!s) {
        nvg_cmd_fail(c, -1, "a pipeline needs the bindless heap and the device has none: %s", nvg_args_heap_info(d).why);
        return -1;
    }
    struct args_cmd *x = cmd_state(c);
    int k = bp == VK_PIPELINE_BIND_POINT_COMPUTE;
    /* bound already in this command buffer with this layout: binding it again at every draw would only add calls
     * (a layout switch, or another VkCommandBuffer: a new segment, a new part, binds it again) */
    if (x && x->heap_at[k].cb == cb && x->heap_at[k].layout == layout && x->heap_at[k].set == s) return 0;
    d->vk.CmdBindDescriptorSets(cb, bp, layout, NVG_SET_HEAP, 1, &s, 0, NULL);
    if (x) { x->heap_at[k].cb = cb; x->heap_at[k].layout = layout; x->heap_at[k].set = s; }
    return 0;
}

/* ---- the package's hook in every dispatch and draw (nvg_device_internal.h nvg_args_hook) ---- */
static uint64_t stage_bits(int stage)
{
    return stage == NVG_LAYOUT_COMPUTE ? NVG_STAGE_COMPUTE_SHADER : stage == NVG_LAYOUT_VERTEX
         ? NVG_STAGE_VERTEX_SHADER | NVG_STAGE_MESH_SHADER : stage == NVG_LAYOUT_OBJECT ? NVG_STAGE_TASK_SHADER : NVG_STAGE_FRAGMENT_SHADER;
}
static int hk_bound(struct nvg_cmd *c, int stage)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    if (!x) return 0;
    uint64_t m = stage_bits(stage);
    for (size_t i = 0; i < x->n; i++) if (x->u[i].stages & m) return 1;
    return 0;
}
static int hk_uses_from(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap, uint32_t from)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    uint64_t m = stage_bits(stage);
    size_t n = 0;
    for (size_t i = from; x && i < x->n; i++) {
        if (!(x->u[i].stages & m)) continue;
        if (n == cap) { nvg_cmd_fail(c, -1, "more resources in use (useResource/useHeap) than a barrier point holds (%zu)", cap); return -1; }
        u[n] = x->u[i];
        u[n++].stages &= m;
    }
    return (int)n;
}
static int hk_uses(struct nvg_cmd *c, int stage, struct nvg_hz_use *u, size_t cap) { return hk_uses_from(c, stage, u, cap, 0); }
static uint64_t hk_stamp(struct nvg_cmd *c, int stage)
{
    (void)stage;
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    return x ? (uint64_t)x->gen << 32 | (uint32_t)x->n : 0;
}
static int hk_writes(struct nvg_cmd *c, int stage, VkDescriptorSet set, VkWriteDescriptorSet *w, size_t cap)
{
    (void)c; (void)stage; (void)set; (void)w; (void)cap;
    return 0;   /* nothing of this package lives in sets 0 and 1 */
}
static int hk_prepare(struct nvg_cmd *c, int stage, VkCommandBuffer cb, VkPipelineLayout layout, VkPipelineBindPoint bp)
{
    (void)stage;
    return nvg_args_bind_heap(c, cb, bp, layout);
}
static void hk_encoder_end(struct nvg_cmd *c) { nvg_args_encoder_end(c); }
static void hook_register(struct nvg_device *d, struct args_dev *a)
{
    if (atomic_exchange(&a->hooked, 1)) return;
    const struct nvg_args_hook h = { hk_bound, hk_uses, hk_writes, hk_prepare, hk_encoder_end, hk_stamp, hk_uses_from };
    nvg_dev_set_args_hook(d, NVG_EXT_ARGS, &h);
}

/* ==== useResource / useHeap ========================================================================================= */
int nvg_args_use(struct nvg_cmd *c, nvg_rid rid, uint32_t usage, uint64_t stages)
{
    if (!rid) return 0;   /* untracked: the app orders it with fences and events */
    struct args_cmd *x = cmd_state(c);
    if (!x) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "argument state"); return -1; }
    uint64_t access = 0;
    if (usage & (NVG_USAGE_READ | NVG_USAGE_SAMPLE) || !usage) access |= NVG_ACCESS_SHADER_READ;
    if (usage & NVG_USAGE_WRITE) access |= NVG_ACCESS_SHADER_WRITE;
    /* already in use in this encoder (an app that declares its resources before every draw): only new bits change it */
    for (size_t i = 0; i < x->n; i++)
        if (x->u[i].rid == rid) {
            if ((x->u[i].stages | stages) != x->u[i].stages || (x->u[i].access | access) != x->u[i].access) {
                x->u[i].stages |= stages; x->u[i].access |= access; x->gen++;
            }
            return 0;
        }
    uint32_t mips = 0, layers = 0;
    struct nvg_hz *h = nvg_pq_hazards_lock(c->d->pq);
    int known = nvg_hz_shape(h, rid, &mips, &layers);
    nvg_pq_hazards_unlock(c->d->pq);
    if (known) { nvg_cmd_fail(c, -1, "useResource of a resource the device does not track (0x%llx)", (unsigned long long)rid); return -1; }
    if (nvg_grow((void **)&x->u, &x->cap, x->n + 1, sizeof *x->u)) { nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "useResource"); return -1; }
    x->u[x->n++] = (struct nvg_hz_use){ rid, 0, mips, 0, layers, stages, access, mips ? NVG_LAYOUT_GENERAL : 0 };
    return 0;
}
size_t nvg_args_encoder_uses(struct nvg_cmd *c, const struct nvg_hz_use **u)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    *u = x ? x->u : NULL;
    return x ? x->n : 0;
}
void nvg_args_encoder_end(struct nvg_cmd *c)
{
    struct args_cmd *x = c->ext[NVG_EXT_ARGS];
    /* after a render encoder's secondary command buffers run (vkCmdExecuteCommands), the primary's bindings are
     * undefined: the next encoder binds the heap again */
    if (x) { x->n = 0; x->gen++; memset(x->heap_at, 0, sizeof x->heap_at); }
}

/* ==== argument encoders ============================================================================================= */
static uint32_t vec_size(uint32_t scalar, uint32_t n) { return scalar * (n == 3 ? 4 : n); }
uint32_t nvg_args_type_size(uint32_t t, uint32_t *align)
{
    uint32_t s = 0, a = 0;
    /* scalar and vector families: base type, scalar size */
    static const struct { uint32_t base, size; } fam[] = {
        { 3, 4 }, { 16, 2 }, { 29, 4 }, { 33, 4 }, { 37, 2 }, { 41, 2 }, { 45, 1 }, { 49, 1 }, { 53, 1 }, { 81, 8 }, { 85, 8 }, { 121, 2 }
    };
    for (unsigned i = 0; i < sizeof fam / sizeof fam[0] && !s; i++)
        if (t >= fam[i].base && t < fam[i].base + 4) { s = a = vec_size(fam[i].size, t - fam[i].base + 1); }
    /* matrices: floatCxR 7..15 and halfCxR 20..28, C columns of R-vectors */
    if (!s && ((t >= 7 && t <= 15) || (t >= 20 && t <= 28))) {
        uint32_t k = t >= 20 ? t - 20 : t - 7, cols = 2 + k / 3, rows = 2 + k % 3, sc = t >= 20 ? 2 : 4;
        a = vec_size(sc, rows); s = cols * a;
    }
    /* packed pixel types (r8unorm<T> ... rgb9e5<T>) */
    static const uint8_t px[] = { 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 8, 8, 4, 4, 4 };
    if (!s && t >= NVG_DT_R8UNORM && t <= NVG_DT_RGB9E5FLOAT) s = a = px[t - NVG_DT_R8UNORM];
    if (align) *align = a;
    return s;
}

static int cmp_desc(const void *x, const void *y)
{
    const struct nvg_arg_desc *a = x, *b = y;
    return a->index < b->index ? -1 : a->index > b->index;
}
struct nvg_arg_layout *nvg_args_layout(const struct nvg_arg_desc *in, uint32_t n, char *why, size_t why_len)
{
    if (!n) { nvg_say(why, why_len, "an argument encoder with no arguments"); return NULL; }
    struct nvg_arg_desc *a = malloc(n * sizeof *a);
    struct nvg_arg_layout *l = calloc(1, sizeof *l + n * sizeof l->m[0]);
    if (!a || !l) { free(a); free(l); nvg_say(why, why_len, "out of memory"); return NULL; }
    memcpy(a, in, n * sizeof *a);
    qsort(a, n, sizeof *a, cmp_desc);
    uint64_t off = 0;
    uint32_t maxa = 1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t count = a[i].array_length ? a[i].array_length : 1, size, al;
        switch (a[i].data_type) {
        case NVG_DT_POINTER: case NVG_DT_TEXTURE: case NVG_DT_SAMPLER: size = al = 8; break;
        /* M12 phase 2: an indirect command buffer is the address of its records (nvg_icb_gpu.h), a pipeline state its
         * gpuResourceID: 64 bits each, what kernels that encode commands read */
        case NVG_DT_INDIRECT_COMMAND_BUFFER: case NVG_DT_RENDER_PIPELINE: case NVG_DT_COMPUTE_PIPELINE:
            a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        /* M5: a visible function table is its buffer's address (64-bit ids: the translator's switch, air2nvvm) */
        case NVG_DT_VISIBLE_FUNCTION_TABLE: a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        case NVG_DT_INTERSECTION_FUNCTION_TABLE: a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        /* M36: an acceleration structure is the address a ray query takes (nvg_as_query_address) */
        case NVG_DT_PRIMITIVE_ACCELERATION_STRUCTURE: case NVG_DT_INSTANCE_ACCELERATION_STRUCTURE:
            a[i].data_type = NVG_DT_POINTER; size = al = 8; break;
        case NVG_DT_STRUCT: case NVG_DT_ARRAY:
            nvg_say(why, why_len, "argument %u: an inline %s has no size in an MTLArgumentDescriptor (encode it from the "
                    "function's reflection)", a[i].index, a[i].data_type == NVG_DT_STRUCT ? "struct" : "array");
            goto fail;
        default:
            if (!(size = nvg_args_type_size(a[i].data_type, &al))) {
                nvg_say(why, why_len, "argument %u: MTLDataType %u is not a type an argument buffer holds", a[i].index, a[i].data_type);
                goto fail;
            }
            if (a[i].constant_block_alignment > al) {
                uint32_t cb = a[i].constant_block_alignment;
                if (cb & (cb - 1)) { nvg_say(why, why_len, "argument %u: constantBlockAlignment %u is not a power of two", a[i].index, cb); goto fail; }
                al = cb;
            }
        }
        if (i && (uint64_t)a[i - 1].index + (a[i - 1].array_length ? a[i - 1].array_length : 1) > a[i].index) {
            nvg_say(why, why_len, "arguments %u and %u overlap", a[i - 1].index, a[i].index); goto fail;
        }
        off = (off + al - 1) & ~(uint64_t)(al - 1);
        uint32_t stride = (size + al - 1) & ~(al - 1);
        l->m[i] = (struct nvg_arg_member){ a[i].index, count, a[i].data_type, (uint32_t)off, stride, size };
        off += (uint64_t)stride * count;
        if (off > UINT32_MAX / 2) { nvg_say(why, why_len, "argument buffer larger than 2 GiB"); goto fail; }
        if (al > maxa) maxa = al;
    }
    l->count = n;
    l->alignment = maxa;
    l->length = (uint32_t)((off + maxa - 1) & ~(uint64_t)(maxa - 1));
    free(a);
    nvg_say(why, why_len, "ok");
    return l;
fail:
    free(a); free(l);
    return NULL;
}
const struct nvg_arg_member *nvg_args_find(const struct nvg_arg_layout *l, uint32_t index, uint32_t *offset)
{
    for (uint32_t i = 0; i < l->count; i++) {
        const struct nvg_arg_member *m = &l->m[i];
        if (index >= m->index && index - m->index < m->count) {
            if (offset) *offset = m->offset + (index - m->index) * m->stride;
            return m;
        }
    }
    return NULL;
}

/* ==== indirect work ================================================================================================= */
void nvg_args_indirect_push(const uint32_t tg[3], uint32_t w[12])
{
    for (int i = 0; i < 3; i++) {
        w[i] = 0x80000000u | tg[i];   /* threads_per_grid = nctaid x tg (air2nvvm) */
        w[3 + i] = 0;                 /* thread_base */
        w[6 + i] = 0;                 /* threadgroup_base */
        w[9 + i] = 0x80000000u;       /* threadgroups_per_grid = nctaid */
    }
}
struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b)
{
    return (struct nvg_hz_use){ b ? b->rid : 0, 0, 0, 0, 0, NVG_STAGE_DRAW_INDIRECT, NVG_ACCESS_INDIRECT_COMMAND_READ, 0 };
}
static int indirect_ok(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, uint64_t bytes, const char *what)
{
    if (c->error) return 0;
    if (!b || (off & 3) || off > b->length || bytes > b->length - off) {
        nvg_cmd_fail(c, -1, "%s: %llu bytes at offset %llu are not inside the indirect buffer, or the offset is not a "
                     "multiple of 4", what, (unsigned long long)bytes, (unsigned long long)off);
        return 0;
    }
    return 1;
}

int nvg_args_dispatch_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3])
{
    return nvg_args_dispatch_indirect_table(c, b, off, tg, NULL, 0);
}
/* table: the address table the dispatch reads (TABLE_BYTES at toff, ubo-aligned), in place of the encoder's (an
 * execution of an ICB whose commands set their own buffers, M12 phase 2); NULL: the encoder's */
int nvg_args_dispatch_indirect_table(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3],
                                     const struct nvg_buffer *table, uint64_t toff)
{
    struct nvg_device *d = c->d;
    if (!c->in_compute || !c->kernel) { nvg_cmd_fail(c, -1, "indirect dispatch with no compute pipeline"); return -1; }
    if (!indirect_ok(c, b, off, 12, "dispatchThreadgroupsWithIndirectBuffer")) return -1;
    struct args_dev *a = dev_state(d);
    if (!a || !a->CmdDispatchIndirect) { nvg_cmd_fail(c, -1, "the device has no vkCmdDispatchIndirect"); return -1; }
    VkPipeline pipe;
    VkResult r = nvg_kernel_variant(c->kernel, tg, c->tg_len, &pipe);
    if (r) { nvg_cmd_fail(c, r, "kernel for threadgroup %ux%ux%u: %d", tg[0], tg[1], tg[2], r); return -1; }
    /* hazards: the bound buffers (read and written, as nvg_compute_dispatch_*), what the packages bound (with this
     * package's useResource/useHeap set) and the indirect arguments, read by the dispatch itself */
    struct nvg_hz_use *u = nvg_cmd_uses(c);
    if (!u) return -1;
    size_t nu = 0;
    int extra = nvg_cmd_args_bound(c, NVG_LAYOUT_COMPUTE);
    for (unsigned i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++)
        if (c->buf[i])
            u[nu++] = (struct nvg_hz_use){ c->buf[i]->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER,
                                           NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE, 0 };
    {
        int n2 = nvg_cmd_args_uses(c, NVG_LAYOUT_COMPUTE, u, nu, NVG_CMD_USES - 2);   /* left: the arguments and a table */
        if (n2 < 0) return -1;
        nu = (size_t)n2;
    }
    u[nu++] = nvg_args_indirect_use(b);
    if (table) u[nu++] = (struct nvg_hz_use){ table->rid, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_UNIFORM_READ, 0 };
    if (nvg_cmd_point(c, u, nu)) return -1;
    if (d->ubo_align > 256) { nvg_cmd_fail(c, -1, "uniform offset alignment %llu above 256", (unsigned long long)d->ubo_align); return -1; }
    VkBuffer tb; uint64_t to;
    VkCommandBuffer cb = nvg_cb_vk(c->cb);
    VkDescriptorSet set;
    if (table) {
        if (toff % d->ubo_align || toff > table->length || TABLE_BYTES > table->length - toff) {
            nvg_cmd_fail(c, -1, "indirect dispatch: address table at %llu outside its buffer", (unsigned long long)toff); return -1;
        }
        tb = table->buffer; to = toff;
        if (!(set = nvg_cmd_args_set(c, NVG_LAYOUT_COMPUTE, tb))) return -1;
    } else {
        void *cpu; VkDeviceAddress ta;
        int e;
        if ((e = nvg_cmd_upload(c, TABLE_BYTES, (uint32_t)d->ubo_align, &cpu, &tb, &to, &ta))) {
            nvg_cmd_fail(c, e, "upload memory for the address table: %d", e); return -1;
        }
        memcpy(cpu, c->addr, sizeof c->addr);
        nvg_table_fill_unbound(c, (uint64_t *)cpu, NULL);
        set = c->chunks->set;   /* the chunk nvg_cmd_upload just used: its set's binding 640 is that buffer */
        if (extra && !(set = nvg_cmd_args_set(c, NVG_LAYOUT_COMPUTE, tb))) return -1;
    }
    uint32_t dyn = (uint32_t)to;
    d->vk.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->layout, NVG_SET_ARGS, 1, &set, 1, &dyn);
    if (nvg_cmd_args_prepare(c, NVG_LAYOUT_COMPUTE, cb, d->layout, VK_PIPELINE_BIND_POINT_COMPUTE)) return -1;
    if (pipe != c->bound) { d->vk.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe); c->bound = pipe; }
    uint32_t w[12];
    nvg_args_indirect_push(tg, w);
    d->vk.CmdPushConstants(cb, d->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof w, w);
    a->CmdDispatchIndirect(cb, b->buffer, off);
    return 0;
}

static int draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, int indexed)
{
    const char *what = indexed ? "drawIndexedPrimitives:indirectBuffer:" : "drawPrimitives:indirectBuffer:";
    if (!indirect_ok(c, b, off, indexed ? 20 : 16, what)) return -1;
    if (!c->d->caps.draw_indirect_first_instance) {
        nvg_cmd_fail(c, -1, "%s: the device lacks drawIndirectFirstInstance (baseInstance of the arguments)", what);
        return -1;
    }
    struct args_dev *a = dev_state(c->d);
    if (!a || !a->CmdDrawIndirect || !a->CmdDrawIndexedIndirect) { nvg_cmd_fail(c, -1, "%s: no entry point", what); return -1; }
    if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off, 1, 20);
    else a->CmdDrawIndirect(cb, b->buffer, off, 1, 16);
    return 0;
}
/* count records of stride bytes (M12 phase 2: an ICB candidate's arguments); one draw at a time without multiDrawIndirect */
int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, uint32_t count,
                             uint32_t stride, int indexed)
{
    const char *what = "executeCommandsInBuffer (GPU-encoded)";
    if (!count) return 0;
    if (stride < 20 || (stride & 3) || !indirect_ok(c, b, off, (uint64_t)(count - 1) * stride + 20, what)) {
        if (!c->error) nvg_cmd_fail(c, -1, "%s: stride %u", what, stride);
        return -1;
    }
    if (!c->d->caps.draw_indirect_first_instance) { nvg_cmd_fail(c, -1, "%s: the device lacks drawIndirectFirstInstance", what); return -1; }
    struct args_dev *a = dev_state(c->d);
    if (!a || !a->CmdDrawIndirect || !a->CmdDrawIndexedIndirect) { nvg_cmd_fail(c, -1, "%s: no entry point", what); return -1; }
    if (c->d->caps.multi_draw_indirect) {
        if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off, count, stride);
        else a->CmdDrawIndirect(cb, b->buffer, off, count, stride);
        return 0;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (indexed) a->CmdDrawIndexedIndirect(cb, b->buffer, off + (uint64_t)i * stride, 1, 20);
        else a->CmdDrawIndirect(cb, b->buffer, off + (uint64_t)i * stride, 1, 16);
    }
    return 0;
}
int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 0);
}
int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off)
{
    return draw_indirect(c, cb, b, off, 1);
}

