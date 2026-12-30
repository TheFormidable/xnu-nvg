/* nvg_texture_cpu.inc: trozo de nvg_texture.c, que lo incluye; no se compila solo. */
/* ---- CPU access ---------------------------------------------------------------------------------------------------- */
/* the bytes of a region in the texture's format: rows of blocks, block rows, depth */
static int region_ok(const struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3], const uint32_t s[3],
                     char *why, size_t n)
{
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    if (mip >= t->mips) { nvg_say(why, n, "mipmap level %u of %u", mip, t->mips); return -1; }
    uint32_t sl = t->desc.type == NVG_TEX_3D ? 1 : t->layers;
    if (slice >= sl) { nvg_say(why, n, "slice %u of %u", slice, sl); return -1; }
    uint32_t w = nvg_tex_dim(t->desc.width, mip), h = nvg_tex_dim(t->desc.height, mip);
    uint32_t dd = t->desc.type == NVG_TEX_3D ? nvg_tex_dim(t->desc.depth, mip) : 1;
    if (!s[0] || !s[1] || !s[2] || o[0] > w || s[0] > w - o[0] || o[1] > h || s[1] > h - o[1] || o[2] > dd || s[2] > dd - o[2]) {
        nvg_say(why, n, "region (%u,%u,%u)+(%u,%u,%u) outside level %u (%ux%ux%u)", o[0], o[1], o[2], s[0], s[1], s[2], mip, w, h, dd);
        return -1;
    }
    if (f->block_w > 1 && (o[0] % f->block_w || o[1] % f->block_h || ((o[0] + s[0]) % f->block_w && o[0] + s[0] != w) ||
                           ((o[1] + s[1]) % f->block_h && o[1] + s[1] != h))) {
        nvg_say(why, n, "a region of a block-compressed texture must be whole blocks (or reach the level's edge)");
        return -1;
    }
    return 0;
}

/* the GPU copy between a tightly packed staging buffer (from byte st_off) and the texture, on the package's own queue.
 * copy_submit commits it and hands back the command buffer (retained); copy_finish waits for it. */
static int copy_submit(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                       const uint32_t s[3], int upload, struct nvg_buffer *st, uint64_t st_off, uint64_t bpr, uint64_t bpi,
                       struct nvg_cb **out, char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);   /* the caller holds td->xmu */
    VkResult vr = VK_SUCCESS;
    *out = NULL;
    if (!td->cq) td->cq = nvg_cq_create(d->pq, 4, &vr);
    struct nvg_cq *cq = td->cq;
    if (!cq) { nvg_say(why, n, "queue for the copy: %d", vr); return vr ? vr : -1; }
    struct nvg_cmd *c = nvg_cmd_create(d, cq);
    if (!c) { nvg_say(why, n, "command buffer for the copy"); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    if (upload) nvg_blit_buffer_to_texture_opt(c, st, st_off, bpr, bpi, s, t, slice, mip, o,
                                               (tpkg(t)->fmt.flags & NVG_TEXFMT_Y422) ? NVG_BLIT_Y422_SAMPLES : 0);
    else nvg_blit_texture_to_buffer(c, t, slice, mip, o, s, st, st_off, bpr, bpi);
    if (nvg_cmd_error(c)) {
        nvg_say(why, n, "%s", nvg_cmd_error_text(c));
        int e = nvg_cmd_error(c);
        nvg_cmd_release(c);
        return e;
    }
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    /* Private texture-transfer submissions still need IOSurface grant/hold/dirty hooks. */
    int r = nvg_cmd_commit_hooks(c);
    if (!r) r = nvg_cb_commit(cb);
    nvg_cmd_release(c);
    if (r) { nvg_cb_release(cb); nvg_say(why, n, "the copy was refused by the queue (%d)", r); return -1; }
    *out = cb;
    return 0;
}
static int copy_finish(struct nvg_cb *cb, char *why, size_t n)
{
    nvg_cb_wait_completed(cb);
    enum nvg_cb_status stt = nvg_cb_status(cb);
    VkResult e = nvg_cb_error(cb);
    nvg_cb_release(cb);
    if (stt != NVG_CB_COMPLETED) { nvg_say(why, n, "the copy did not complete (%d)", e); return e ? e : -1; }
    return 0;
}
static int via_gpu(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                   const uint32_t s[3], int upload, struct nvg_buffer *st, uint64_t bpr, uint64_t bpi, char *why, size_t n)
{
    struct nvg_cb *cb;
    int r = copy_submit(d, t, mip, slice, o, s, upload, st, 0, bpr, bpi, &cb, why, n);
    return r ? r : copy_finish(cb, why, n);
}

/* A large replaceRegion of one slice, in chunks of whole block rows through the two halves of the staging buffer: the CPU
 * copies chunk i+1 in while the GPU copies chunk i out (the copy and the DMA are each about the app's memcpy speed, so
 * one after the other they cost both). K1 12-12: 4096x4096 RGBA8 replaceRegion 3.54 GB/s of CPU time before. Returns 1
 * when the region is not large enough for it (the caller does it in one piece). The caller holds td->xmu. */
#define UPLOAD_CHUNK (4u << 20)
static int upload_pipelined(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                            const uint32_t s[3], const uint8_t *app, uint64_t bpr, uint64_t row, uint64_t rows, char *why, size_t n)
{
    struct tdev *td = nvg_tex_dev(d);
    const struct nvg_texfmt *f = &tpkg(t)->fmt;
    if (s[2] != 1 || row * rows < 2u * UPLOAD_CHUNK || row > UPLOAD_CHUNK) return 1;
    uint64_t crows = UPLOAD_CHUNK / row;   /* block rows a half holds, >= 1 */
    if (!td->stage || td->stage->length < 2u * UPLOAD_CHUNK) {
        if (td->stage) nvg_buffer_destroy(d, td->stage);
        td->stage = NULL;
        int r = nvg_buffer_create_staging(d, 2u * UPLOAD_CHUNK, &td->stage);
        if (r) { nvg_say(why, n, "staging buffer of %u bytes: %d", 2u * UPLOAD_CHUNK, r); return r; }
    }
    uint8_t *sp = td->stage->contents;
    struct nvg_cb *cbs[2] = { NULL, NULL };
    int err = 0;
    for (uint64_t y = 0, i = 0; y < rows && !err; y += crows, i++) {
        uint64_t h = rows - y < crows ? rows - y : crows;
        unsigned half = (unsigned)(i & 1);
        if (cbs[half]) { err = copy_finish(cbs[half], why, n); cbs[half] = NULL; if (err) break; }   /* the GPU is done with this half */
        uint8_t *dst = sp + (uint64_t)half * UPLOAD_CHUNK;
        if (bpr == row) memcpy(dst, app + y * bpr, h * row);
        else for (uint64_t k = 0; k < h; k++) memcpy(dst + k * row, app + (y + k) * bpr, row);
        uint32_t oo[3] = { o[0], o[1] + (uint32_t)(y * f->block_h), o[2] };
        uint32_t py = (uint32_t)(h * f->block_h);
        uint32_t left = s[1] - (uint32_t)(y * f->block_h);
        uint32_t ss[3] = { s[0], py < left ? py : left, 1 };
        err = copy_submit(d, t, mip, slice, oo, ss, 1, td->stage, (uint64_t)half * UPLOAD_CHUNK, row, row * h, &cbs[half], why, n);
    }
    for (unsigned k = 0; k < 2; k++)
        if (cbs[k]) { int e = copy_finish(cbs[k], why, n); if (!err) err = e; }
    return err;
}

static int cpu_access_f(struct nvg_device *d, struct nvg_texture *t, const struct nvg_texfmt *f, uint32_t mip, uint32_t slice,
                        const uint32_t o[3], const uint32_t s[3], void *bytes, uint64_t bpr, uint64_t bpi, int upload, char *why,
                        size_t n)
{
    nvg_say(why, n, "ok");
    struct tpkg *p = tpkg(t);
    if (t->desc.type == NVG_TEX_BUFFER) { nvg_say(why, n, "a texture buffer has no CPU access of its own: its texels are its buffer's contents"); return -1; }
    if (t->desc.storage == NVG_STORAGE_PRIVATE) {
        nvg_say(why, n, "%s on a Private texture: Metal allows it only on Shared and Managed ones", upload ? "replaceRegion" : "getBytes");
        return -1;
    }
    if (t->desc.sample_count > 1) { nvg_say(why, n, "a multisample texture has no CPU access"); return -1; }
    if (!t->image) {   /* C-105: an import its owner has not made again since a rebuild, or a lost device */
        nvg_say(why, n, "%s: %s has no image behind it (%ux%u, level %u, slice %u)", upload ? "replaceRegion" : "getBytes",
                tpkg(t)->fmt.name, t->desc.width, t->desc.height, mip, slice);
        return -1;
    }
    {
        struct nvg_texfmt xf;
        if (!nvg_texfmt_get(t->desc.pixel_format, &xf) && (xf.flags & NVG_TEXFMT_STORED_AS)) {
            nvg_say(why, n, "%s is kept as another format of its size: its bytes are not Apple's XR layout, so they are not "
                    "handed to or taken from the CPU", xf.name);
            return -1;
        }
    }
    if ((f->flags & NVG_TEXFMT_DEPTH) && (f->flags & NVG_TEXFMT_STENCIL)) {
        nvg_say(why, n, "a combined depth-stencil texture has no CPU access (copy each aspect with a blit)"); return -1;
    }
    if (region_ok(t, mip, slice, o, s, why, n)) return -1;
    uint64_t row = (uint64_t)((s[0] + f->block_w - 1) / f->block_w) * f->bytes_per_block;
    uint64_t rows = (s[1] + f->block_h - 1) / f->block_h;
    if (bpr < row) { nvg_say(why, n, "bytesPerRow %llu is less than a row (%llu)", (unsigned long long)bpr, (unsigned long long)row); return -1; }
    if (!bytes || !row || !rows || bpr > UINT64_MAX / rows ||
        bpr * rows > SIZE_MAX ||
        (s[2] > 1 && (bpi < bpr * rows || bpi > (SIZE_MAX - bpr * rows) / (s[2] - 1u)))) {
        nvg_say(why, n, "CPU texture copy layout is invalid or exceeds addressable memory"); return -1;
    }
    uint8_t *app = bytes;
    if (p->linear && p->cpu && mip == 0 && slice == 0) {   /* direct: the texture's own memory */
        uint8_t *base = (uint8_t *)p->cpu + (uint64_t)(o[1] / f->block_h) * p->row_pitch + (uint64_t)(o[0] / f->block_w) * f->bytes_per_block;
        for (uint64_t y = 0; y < rows; y++) {
            if (upload) memcpy(base + y * p->row_pitch, app + y * bpr, row);
            else memcpy(app + y * bpr, base + y * p->row_pitch, row);
        }
        return 0;
    }
    /* M28 (AUDITORIA-REFERENCIA; the reference's nvmtl_tex_upload.h): a replaceRegion outside WindowServer does not wait
     * for its copy. The app's bytes go to one of four staging slots (each one buffer, one resource id, reused: the queue's
     * hazards order its copies) and the copy is committed on the texture queue before returning, so every command buffer
     * committed after it, and every later getBytes (same queue), runs behind it. A slot is written again only after the
     * copy that read it completed (waited here then, as the pipelined path waits for its halves). Off with
     * /Users/Shared/xnu-nvg/live/NVG_TEX_UPLOAD_ASYNC=0 (nvg_live.h), and for WindowServer, as the reference. */
    if (upload && s[2] >= 1 && row * rows <= NVG_TEX_ASYNC_MAX / s[2]) {
        static struct nvg_live async_live;
        static int ws = -1;
#ifdef __APPLE__
        if (ws < 0) ws = !strcmp(getprogname(), "WindowServer");
#else
        if (ws < 0) ws = 0;
#endif
        struct tdev *ta = nvg_tex_dev(d);
        if (!ws && ta && !nvg_live_off(&async_live, "NVG_TEX_UPLOAD_ASYNC")) {
            const uint64_t total = row * rows * s[2];
            pthread_mutex_lock(&ta->xmu);
            const uint32_t k = ta->aring_next++ & 3u;
            int r = 0;
            if (ta->aring_cb[k]) { r = copy_finish(ta->aring_cb[k], why, n); ta->aring_cb[k] = NULL; r = 0; }   /* its error was the earlier upload's */
            atomic_store(&ta->ajob[k].t, NULL);
            if (!ta->aring[k] || ta->aring[k]->length < total) {
                uint64_t want = 1u << 16;
                while (want < total) want <<= 1;
                if (ta->aring[k]) nvg_buffer_destroy(d, ta->aring[k]);
                ta->aring[k] = NULL;
                if (nvg_buffer_create_staging(d, want, &ta->aring[k])) ta->aring[k] = NULL;
            }
            if (ta->aring[k]) {
                uint8_t *sp = ta->aring[k]->contents;
                if (bpr == row && (s[2] == 1 || bpi == row * rows)) memcpy(sp, app, total);
                else
                    for (uint32_t z = 0; z < s[2]; z++)
                        for (uint64_t y = 0; y < rows; y++) memcpy(sp + (z * rows + y) * row, app + z * bpi + y * bpr, row);
                r = copy_submit(d, t, mip, slice, o, s, 1, ta->aring[k], 0, row, row * rows, &ta->aring_cb[k], why, n);
                if (!r) {
                    struct aring_job *j = &ta->ajob[k];
                    j->mip = mip; j->slice = slice; j->row = row; j->rows = rows;
                    memcpy(j->o, o, sizeof j->o); memcpy(j->s, s, sizeof j->s);
                    atomic_store(&j->t, t);
                    ta->async_uploads++;
                }
                pthread_mutex_unlock(&ta->xmu);
                return r;
            }
            pthread_mutex_unlock(&ta->xmu);
            /* no memory for the slot: the shared staging buffer, waiting, as before */
        }
    }
    /* through the package's staging buffer (one resource id, so the queue's hazards order the copies that reuse it) */
    if (upload) {
        struct tdev *tp = nvg_tex_dev(d);
        if (tp) {
            pthread_mutex_lock(&tp->xmu);
            int pr = upload_pipelined(d, t, mip, slice, o, s, app, bpr, row, rows, why, n);
            pthread_mutex_unlock(&tp->xmu);
            if (pr != 1) return pr;
        }
    }
    if (row * rows > SIZE_MAX / s[2]) {
        nvg_say(why, n, "staging size overflow"); return -1;
    }
    uint64_t total = row * rows * s[2];
    struct tdev *td = nvg_tex_dev(d);
    if (!td) { nvg_say(why, n, "texture device unavailable"); return -1; }
    pthread_mutex_lock(&td->xmu);
    if (!td->stage || td->stage->length < total) {
        uint64_t want = 1u << 20;
        while (want < total && want <= UINT64_MAX / 2) want <<= 1;
        if (want < total) want = total;
        if (td->stage) nvg_buffer_destroy(d, td->stage);
        td->stage = NULL;
        int r = nvg_buffer_create_staging(d, want, &td->stage);
        if (r) {
            pthread_mutex_unlock(&td->xmu);
            nvg_say(why, n, "staging buffer of %llu bytes: %d", (unsigned long long)want, r);
            return r;
        }
    }
    struct nvg_buffer *st = td->stage;
    uint8_t *sp = st->contents;
    int packed = bpr == row && (s[2] == 1 || bpi == row * rows);   /* the app's rows are the staging layout: one copy */
    if (upload) {
        if (packed) memcpy(sp, app, total);
        else
            for (uint32_t z = 0; z < s[2]; z++)
                for (uint64_t y = 0; y < rows; y++) memcpy(sp + (z * rows + y) * row, app + z * bpi + y * bpr, row);
    }
    int r = via_gpu(d, t, mip, slice, o, s, upload, st, row, row * rows, why, n);
    if (!r && !upload) {
        if (packed) memcpy(app, sp, total);
        else
            for (uint32_t z = 0; z < s[2]; z++)
                for (uint64_t y = 0; y < rows; y++) memcpy(app + z * bpi + y * bpr, sp + (z * rows + y) * row, row);
    }
    pthread_mutex_unlock(&td->xmu);
    return r;
}

/* GBGR422 / BGRG422 (nvg_y422.h): the packed bytes go to (or come from) the copy kept beside the image; on a write the rows
 * it touched are turned into RGBA8 samples whole (a pixel's chroma reads its neighbour pair) and uploaded as RGBA8. */
static int y422_access(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                       const uint32_t s[3], uint8_t *app, uint64_t bpr, int upload, char *why, size_t n)
{
    struct tpkg *p = tpkg(t);
    if (p->root != t) { nvg_say(why, n, "a view of a 4:2:2 texture has no CPU access of its own"); return -1; }
    if (t->desc.storage == NVG_STORAGE_PRIVATE) {
        nvg_say(why, n, "%s on a Private texture: Metal allows it only on Shared and Managed ones", upload ? "replaceRegion" : "getBytes");
        return -1;
    }
    if (region_ok(t, mip, slice, o, s, why, n)) return -1;
    const uint32_t w = t->desc.width, h = t->desc.height;
    const uint64_t prow = nvg_y422_row(w), row = nvg_y422_row(s[0]), x0 = (uint64_t)(o[0] / 2u) * 4u;
    if (!app || bpr < row) { nvg_say(why, n, "bytesPerRow %llu is less than a row (%llu)", (unsigned long long)bpr, (unsigned long long)row); return -1; }
    if (!p->y422) {
        if (prow * h > SIZE_MAX / t->layers || !(p->y422 = calloc((size_t)(prow * h * t->layers), 1))) { nvg_say(why, n, "out of memory"); return -1; }
    }
    uint8_t *plane = p->y422 + (uint64_t)slice * prow * h;
    if (!upload) {
        for (uint32_t y = 0; y < s[1]; y++) memcpy(app + y * bpr, plane + (uint64_t)(o[1] + y) * prow + x0, (size_t)row);
        return 0;
    }
    for (uint32_t y = 0; y < s[1]; y++) memcpy(plane + (uint64_t)(o[1] + y) * prow + x0, app + y * bpr, (size_t)row);
    uint8_t *rgba = malloc((size_t)w * 4u * s[1]);
    if (!rgba) { nvg_say(why, n, "out of memory"); return -1; }
    for (uint32_t y = 0; y < s[1]; y++) nvg_y422_decode_row(t->desc.pixel_format, plane + (uint64_t)(o[1] + y) * prow, w, rgba + (size_t)y * w * 4u);
    struct nvg_texfmt f8 = p->fmt;
    f8.block_w = f8.block_h = 1; f8.bytes_per_block = 4; f8.flags &= ~(uint32_t)NVG_TEXFMT_Y422;
    const uint32_t ro[3] = { 0, o[1], 0 }, rs[3] = { w, s[1], 1 };
    int r = cpu_access_f(d, t, &f8, mip, slice, ro, rs, rgba, (uint64_t)w * 4u, 0, 1, why, n);
    free(rgba);
    return r;
}

static int cpu_access(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t o[3],
                      const uint32_t s[3], void *bytes, uint64_t bpr, uint64_t bpi, int upload, char *why, size_t n)
{
    if (tpkg(t)->fmt.flags & NVG_TEXFMT_Y422) {
        nvg_say(why, n, "ok");
        if (s[2] != 1) { nvg_say(why, n, "a 4:2:2 region is one slice deep"); return -1; }
        return y422_access(d, t, mip, slice, o, s, bytes, bpr, upload, why, n);
    }
    return cpu_access_f(d, t, &tpkg(t)->fmt, mip, slice, o, s, bytes, bpr, bpi, upload, why, n);
}

int nvg_texture_replace(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                        const uint32_t size[3], const void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image,
                        char *why, size_t why_len)
{
    NVG_GATE(d);   /* the whole copy: its staging memory is written between the calls that make it and use it */
    return cpu_access(d, t, mip, slice, origin, size, (void *)(uintptr_t)bytes, bytes_per_row, bytes_per_image, 1, why, why_len);
}
int nvg_texture_read(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t slice, const uint32_t origin[3],
                     const uint32_t size[3], void *bytes, uint64_t bytes_per_row, uint64_t bytes_per_image, char *why, size_t why_len)
{
    NVG_GATE(d);
    return cpu_access(d, t, mip, slice, origin, size, bytes, bytes_per_row, bytes_per_image, 0, why, why_len);
}

/* ---- command buffer references ------------------------------------------------------------------------------- */
static void tex_keep_drop(void *dv, void *tv) { nvg_tex_unref(dv, tv); }
/* C-140: the command buffer holds a reference on every texture it learns of until it completes, fails or is dropped,
 * so a texture (or view) the app releases while it is bound (an unretained command buffer, an app that lets it go
 * early) is not freed under the encoder or the GPU */
static void tex_keep(struct nvg_cmd *c, struct nvg_texture *t)
{
    atomic_fetch_add(&tpkg(t)->refs, 1);
    int r = nvg_tex_dev(c->d) ? nvg_cb_pin(nvg_cmd_cb(c), c->d, t, tex_keep_drop) : -1;
    if (r) {   /* already held by this command buffer, or no memory */
        atomic_fetch_sub(&tpkg(t)->refs, 1);
        if (r < 0) nvg_cmd_fail(c, VK_ERROR_OUT_OF_HOST_MEMORY, "keep a texture");
    }
}
void nvg_tex_pin(struct nvg_cmd *c, struct nvg_texture *t)
{
    if (!c || !t) return;
    struct nvg_texture *root = tpkg(t)->root;
    tex_keep(c, t);
    if (root != t) tex_keep(c, root);
}
void nvg_texture_pin(struct nvg_cmd *c, struct nvg_texture *t) { nvg_tex_pin(c, t); }
int nvg_texture_in_vram(const struct nvg_texture *t) { return atomic_load(&tpkg(tpkg(t)->root)->vram); }

/* ---- B5: rebuild (nvg_device_rebuild) -------------------------------------------------------------------------------- */
void nvg_sampler_rebuild_detach(struct nvg_device *d, struct tdev *td);
int nvg_sampler_rebuild_attach(struct nvg_device *d, struct tdev *td);
static int tex_can(struct nvg_device *d, void *p, char *why, size_t n)
{
    (void)d; (void)p; (void)why; (void)n;
    return 1;
}
static void views_destroy(struct nvg_device *d, struct tdev *td, struct nvg_texture *t)
{
    struct tpkg *p = tpkg(t);
    for (size_t i = 0; i < p->natt; i++) td->vk.DestroyImageView(d->dev, p->att[i].view, NULL);
    p->natt = 0;
    if (p->storage_own) td->vk.DestroyImageView(d->dev, p->storage, NULL);
    for (uint32_t k = 0; k < p->nslv; k++) if (p->slv[k]) td->vk.DestroyImageView(d->dev, p->slv[k], NULL);
    free(p->slv); p->slv = NULL; p->nslv = 0;
    if (t->view) td->vk.DestroyImageView(d->dev, t->view, NULL);
    t->view = p->storage = VK_NULL_HANDLE; p->storage_own = 0;
    if (p->bview) td->vk.DestroyBufferView(d->dev, p->bview, NULL);
    p->bview = VK_NULL_HANDLE;
}
static void tex_detach(struct nvg_device *d, void *arg)
{
    struct tdev *td = arg;
    rc_give_back(d, td);             /* parked images go with their memory */
    nvg_sampler_rebuild_detach(d, td);
    pthread_mutex_lock(&td->mu);
    struct nvg_texture *all = td->all;
    pthread_mutex_unlock(&td->mu);
    for (struct nvg_texture *t = all; t; t = tpkg(t)->tnext) {
        views_destroy(d, td, t);
        if (tpkg(t)->rb_kind == 1 && t->image) td->vk.DestroyImage(d->dev, t->image, NULL);
        t->image = VK_NULL_HANDLE;
        tpkg(t)->rc_ok = 0;          /* its image is not the one it was made with any more */
    }
}
static void heap_rewrite(struct nvg_device *d, struct nvg_texture *t)
{
#ifdef NVG_TEX_HAVE_ARGS
    struct tpkg *p = tpkg(t);
    if (!p->heap_index) return;
    if (p->rb_kind == 3) {
        nvg_args_heap_update_texel(d, p->heap_index, (t->desc.usage & NVG_TEX_USAGE_READ) ? p->bview : VK_NULL_HANDLE,
                                   (t->desc.usage & NVG_TEX_USAGE_WRITE) ? p->bview : VK_NULL_HANDLE);
        return;
    }
    VkImageView sv = (p->usage & VK_IMAGE_USAGE_SAMPLED_BIT) ? t->view : VK_NULL_HANDLE;
    nvg_args_heap_update_texture(d, p->heap_index, sv, p->storage);
    if (p->nslv) nvg_args_heap_update_levels(d, p->heap_index, p->slv, p->nslv);
#else
    (void)d; (void)t;
#endif
}
/* a root's image again, on memory (the device's: nvg_dev_memory of its key, or an import's new handle) */
static int root_remake(struct nvg_device *d, struct tdev *td, struct nvg_texture *t, VkDeviceMemory memory)
{
    struct tpkg *p = tpkg(t);
    struct image_ci ic;
    char why[200];
    if (build(d, td, &t->desc, p->rb_row, p->rb_ht, &ic, why, sizeof why)) return -1;
    if (td->vk.CreateImage(d->dev, &ic.ci, NULL, &t->image)) { t->image = VK_NULL_HANDLE; return -1; }
    if (p->sp) nvg_psparse_forget(p->sp);   /* made again unmapped */
    else if (td->vk.BindImageMemory(d->dev, t->image, memory, p->rb_off)) return -1;
    if (make_views(d, td, t, t->image, p->rb_type, p->rb_mip, p->rb_mips, p->rb_layer, p->rb_layers, p->rb_swz)) return -1;
    pthread_mutex_lock(&td->mu);
    struct imap_e *m = map_find(td, t->rid);
    if (m) m->image = t->image;
    pthread_mutex_unlock(&td->mu);
    struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);   /* a new image: nothing written to it on this device */
    nvg_hz_remove(h, t->rid);
    int e = nvg_hz_add_image(h, t->rid, t->mips, t->layers, NVG_LAYOUT_UNDEFINED);
    nvg_pq_hazards_unlock(d->pq);
    if (e) return -1;
    heap_rewrite(d, t);
    p->rb_pending = 0;
    return 0;
}
static int view_remake(struct nvg_device *d, struct tdev *td, struct nvg_texture *t)
{
    struct tpkg *p = tpkg(t);
    t->image = p->root->image;
    if (make_views(d, td, t, t->image, p->rb_type, p->rb_mip, p->rb_mips, p->rb_layer, p->rb_layers, p->rb_swz)) return -1;
    heap_rewrite(d, t);
    p->rb_pending = 0;
    return 0;
}
static int tex_attach(struct nvg_device *d, void *arg)
{
    struct tdev *td = arg;
    if (tvk_load(d, td) || nvg_sampler_rebuild_attach(d, td)) return -1;
    pthread_mutex_lock(&td->mu);
    struct nvg_texture *all = td->all;
    pthread_mutex_unlock(&td->mu);
    unsigned imports = 0, again = 0;
    for (struct nvg_texture *t = all; t; t = tpkg(t)->tnext) {   /* roots, then texel buffers */
        struct tpkg *p = tpkg(t);
        if (p->rb_kind == 1) {
            /* an import: its owner's. By what was said when it was made, never by rb_mem's value: that is a handle of the
             * device that is gone, and the driver gives those values to the new device's memories (RTX 5050, reinicio34:
             * one texture of eight taken for the core's and made on a block of its, and presentation left without it) */
            if (!p->rb_dev && !p->sp) { p->rb_pending = 1; imports++; again += (unsigned)nvg_dev_memory_live(d, p->rb_mem); continue; }
            if (root_remake(d, td, t, nvg_dev_memory(d, p->rb_mem))) return -1;
        } else if (p->rb_kind == 3) {
            VkBufferViewCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, p->rb_buf->buffer, t->format, p->rb_boff, p->rb_range };
            if (td->vk.CreateBufferView(d->dev, &bi, NULL, &p->bview)) { p->bview = VK_NULL_HANDLE; return -1; }
            heap_rewrite(d, t);
        }
    }
    for (struct nvg_texture *t = all; t; t = tpkg(t)->tnext)    /* views of roots made again */
        if (tpkg(t)->rb_kind == 2) {
            if (tpkg(tpkg(t)->root)->rb_pending) { tpkg(t)->rb_pending = 1; continue; }
            if (view_remake(d, td, t)) return -1;
        }
    if (again)   /* said, not acted on */
        fprintf(stderr, "nvg: rebuild: %u of %u textures on imports had a handle whose value is a memory of the new device now\n", again, imports);
    return 0;
}
int nvg_tex_rebind(struct nvg_device *d, struct nvg_texture *t, VkDeviceMemory memory)
{
    struct tdev *td = nvg_tex_dev(d);
    struct tpkg *p = tpkg(t);
    if (!td || p->rb_kind != 1 || !p->rb_pending) return -1;
    if (root_remake(d, td, t, memory)) return -1;
    p->rb_mem = (uint64_t)memory;
    pthread_mutex_lock(&td->mu);
    struct nvg_texture *all = td->all;
    pthread_mutex_unlock(&td->mu);
    for (struct nvg_texture *v = all; v; v = tpkg(v)->tnext)
        if (tpkg(v)->rb_kind == 2 && tpkg(v)->root == t && tpkg(v)->rb_pending && view_remake(d, td, v)) return -1;
    return 0;
}
/* an import its owner made again under a new handle (a no-copy buffer's host pages, nvg_args.c): every root that was
 * bound to the old one is made again on it, with its views */
int nvg_tex_rebind_memory(struct nvg_device *d, uint64_t was, VkDeviceMemory memory)
{
    struct tdev *td = nvg_dev_ext(d, NVG_EXT_TEXTURE, NULL, NULL);
    if (!td) return 0;
    pthread_mutex_lock(&td->mu);
    struct nvg_texture *all = td->all;
    pthread_mutex_unlock(&td->mu);
    for (struct nvg_texture *t = all; t; t = tpkg(t)->tnext) {
        struct tpkg *p = tpkg(t);
        if (p->rb_kind != 1 || !p->rb_pending || t->owns_memory || p->rb_mem != was) continue;
        if (root_remake(d, td, t, memory)) return -1;
        p->rb_mem = (uint64_t)memory;
        for (struct nvg_texture *v = all; v; v = tpkg(v)->tnext)
            if (tpkg(v)->rb_kind == 2 && tpkg(v)->root == t && tpkg(v)->rb_pending && view_remake(d, td, v)) return -1;
    }
    return 0;
}
static int tex_finish(struct nvg_device *d, void *arg)
{
    (void)d;
    struct tdev *td = arg;
    int left = 0;
    pthread_mutex_lock(&td->mu);
    for (struct nvg_texture *t = td->all; t; t = tpkg(t)->tnext) left += tpkg(t)->rb_pending;
    pthread_mutex_unlock(&td->mu);
    if (left) fprintf(stderr, "nvg: rebuild: %d textures on imports nobody made again\n", left);
    /* M28: replaceRegion copies the loss dropped are made again from their slots, oldest first (the app's bytes are
     * still there: a slot is written again only after its copy completed) */
    pthread_mutex_lock(&td->xmu);
    for (unsigned i = 0; i < 4; i++) {
        const unsigned k = (td->aring_next + i) & 3u;
        struct aring_job *j = &td->ajob[k];
        struct nvg_texture *t = atomic_load(&j->t);
        if (!td->aring_cb[k] || !td->aring[k]) continue;
        nvg_cb_wait_completed(td->aring_cb[k]);
        const int done = nvg_cb_status(td->aring_cb[k]) == NVG_CB_COMPLETED;
        nvg_cb_release(td->aring_cb[k]);
        td->aring_cb[k] = NULL;
        if (done || !t || !t->image) { atomic_store(&j->t, NULL); continue; }
        char why[128];
        if (copy_submit(d, t, j->mip, j->slice, j->o, j->s, 1, td->aring[k], 0, j->row, j->row * j->rows, &td->aring_cb[k],
                        why, sizeof why)) {
            fprintf(stderr, "nvg: rebuild: replaceRegion copy not made again: %s\n", why);
            td->aring_cb[k] = NULL; atomic_store(&j->t, NULL);
        }
    }
    pthread_mutex_unlock(&td->xmu);
    return left ? -1 : 0;
}
