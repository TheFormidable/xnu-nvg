/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_device.c, part: buffers. Included by nvg_device.c only, in this place: it shares that file's static helpers. */
/* ---- buffers ------------------------------------------------------------------------------------------------------- */
static uint32_t args_null_writes(struct nvg_device *d, VkDescriptorSet set, VkWriteDescriptorSet w[3],
                                 VkDescriptorImageInfo tex[NVG_BIND_TEXTURE_COUNT], VkDescriptorImageInfo smp[NVG_BIND_SAMPLER_COUNT]);
/* B5: a buffer of the recover mode can be bound to exported memory and made again at its address (capture: 0 for a new
 * one, its opaque capture address to make it again) */
struct buf_ci { VkBufferCreateInfo bi; VkExternalMemoryBufferCreateInfo ext; VkBufferOpaqueCaptureAddressCreateInfo cap; };
static void buffer_info(const struct nvg_device *d, uint64_t length, VkBufferUsageFlags usage, uint64_t capture, struct buf_ci *c)
{
    c->bi = (VkBufferCreateInfo){ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, length, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (!d->recover) return;
    c->cap = (VkBufferOpaqueCaptureAddressCreateInfo){ VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO, NULL, capture };
    c->ext = (VkExternalMemoryBufferCreateInfo){ VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, capture ? &c->cap : NULL,
                                                 VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    c->bi.pNext = &c->ext;
    if (d->recover == 1) c->bi.flags |= VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT;
}
static uint64_t buffer_capture(const struct nvg_device *d, VkBuffer b)
{
    if (d->recover != 1) return 0;
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b };
    return d->buf_capture(d->dev, &ai);
}
struct buf_bind { struct nvg_device *d; VkBuffer buf; };
static int buf_bind(void *x, VkDeviceMemory m, uint64_t off)
{
    struct buf_bind *c = x;
    return c->d->vk.BindBufferMemory(c->d->dev, c->buf, m, off);
}
/* the memory goes where nvg_dev_place puts it (nvg_place.h: the soft gate, video memory, room, system memory, the bind
 * and its retry): with the card full the buffer is slower but there, instead of newBuffer returning nil (No Man's Sky,
 * reinicio12: 290 refusals and its own GPU-hang loop, frozen) */
static VkResult make_buffer(struct nvg_device *d, uint64_t length, uint32_t type, VkBufferUsageFlags usage, VkBuffer *buf,
                            struct nvg_allocation *al, void **map, VkDeviceAddress *addr)
{
    struct buf_ci ci; buffer_info(d, length, usage, 0, &ci);
    VkResult r = d->vk.CreateBuffer(d->dev, &ci.bi, NULL, buf);
    if (r) return r;
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, *buf, &mr);
    if (!(mr.memoryTypeBits >> type & 1)) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return VK_ERROR_FEATURE_NOT_PRESENT; }
    struct buf_bind bc = { d, *buf };
    const struct nvg_dev_place_req q = { type, mr.memoryTypeBits, mr.size, mr.alignment, buf_bind, NULL, &bc, "buffer" };
    void *base = NULL;
    const int e = nvg_dev_place(d, &q, al, &base, NULL);
    if (e) { d->vk.DestroyBuffer(d->dev, *buf, NULL); return e < 0 ? (VkResult)e : VK_ERROR_OUT_OF_DEVICE_MEMORY; }
    *map = base;
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, *buf };
    *addr = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    return VK_SUCCESS;
}

#define BUFFER_USAGE (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | \
                      VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | \
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT)

static int buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, int zero, struct nvg_buffer **out);

int nvg_buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, struct nvg_buffer **out)
{
    return buffer_create(d, length, storage, 1, out);
}

/* A shared buffer whose every byte the caller writes before anything reads it (a staging copy): no zero fill, which in
 * WindowServer cost a tenth of its CPU when the P3 route staged every plane. Bytes of an earlier buffer of this process
 * may be there until the caller writes them. */
int nvg_buffer_create_staging(struct nvg_device *d, uint64_t length, struct nvg_buffer **out)
{
    return buffer_create(d, length, NVG_STORAGE_SHARED, 0, out);
}

static int buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, int zero, struct nvg_buffer **out)
{
    if (!d) { *out = NULL; return -1; }   /* a lazy device that did not open */
    NVG_GATE(d);
    *out = NULL;
    if (!length || storage > NVG_STORAGE_PRIVATE) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = storage;
    uint32_t type = storage == NVG_STORAGE_PRIVATE ? d->type_private : d->type_shared;
    VkResult r = make_buffer(d, length, type, BUFFER_USAGE | d->extra_usage, &b->buffer, &b->al, &b->contents, &b->address);
    if (r) { free(b); return r; }
    b->capture = buffer_capture(d, b->buffer);
    if (storage == NVG_STORAGE_PRIVATE) b->contents = NULL;   /* mapped on a unified-memory device; Metal gives none */
    if (zero && b->contents) memset(b->contents, 0, length);   /* suballocated: an earlier buffer's bytes may be there */
    if ((r = nvg_dev_buffer_register(d, b))) return r;
    /* Private memory is not mapped: a range reused from an earlier buffer of this process keeps its bytes. Metal does
     * not promise zeroed Private buffers, and nothing of another process can be there (new driver memory is zero). */
    *out = b;
    return 0;
}

/* the rid and hazard entry of a new buffer; on failure the buffer and (unless foreign) its memory are released */
int nvg_dev_buffer_register(struct nvg_device *d, struct nvg_buffer *b)
{
    uint64_t length = b->length;
    pthread_mutex_lock(&d->mu);
    b->rid = nvg_rid_alloc(d->rids, b);
    if (b->rid && nvg_grow((void **)&d->bufs, &d->capbufs, d->nbufs + 1, sizeof *d->bufs)) { nvg_rid_free(d->rids, b->rid, 0); b->rid = 0; }
    if (b->rid) { d->live_buffers++; d->live_bytes += length; b->reg = (uint32_t)d->nbufs; d->bufs[d->nbufs++] = b; }
    pthread_mutex_unlock(&d->mu);
    int hz = -1;
    if (b->rid) {
        struct nvg_hz *h = nvg_pq_hazards_lock(d->pq);
        hz = nvg_hz_add_buffer(h, b->rid);
        nvg_pq_hazards_unlock(d->pq);
    }
    if (hz) {
        pthread_mutex_lock(&d->mu);
        if (b->rid) { nvg_rid_free(d->rids, b->rid, 0); d->live_buffers--; d->live_bytes -= length; buf_unlist(d, b); }
        if (!b->foreign) nvg_free(d->alloc, &b->al);
        pthread_mutex_unlock(&d->mu);
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL);
        free(b);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    return 0;
}

/* A Private buffer without memory: its 64 KiB tiles are mapped onto placement heaps (nvg_psparse.c). */
int nvg_buffer_create_sparse(struct nvg_device *d, uint64_t length, struct nvg_buffer **out)
{
    *out = NULL;
    if (!d) return -1;
    NVG_GATE(d);
    if (!length || !d->caps.sparse) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = NVG_STORAGE_PRIVATE; b->foreign = NVG_BUF_PLACED;
    const uint64_t size = (length + NVG_PSPARSE_TILE - 1) / NVG_PSPARSE_TILE * NVG_PSPARSE_TILE;
    if (!(b->sp = nvg_psparse_new(size / NVG_PSPARSE_TILE))) { free(b); return VK_ERROR_OUT_OF_HOST_MEMORY; }
    struct buf_ci ci; buffer_info(d, size, BUFFER_USAGE | d->extra_usage, 0, &ci);
    ci.bi.flags |= NVG_SPARSE_BUFFER_FLAGS;
    VkResult r = d->vk.CreateBuffer(d->dev, &ci.bi, NULL, &b->buffer);
    if (r) { nvg_psparse_free(b->sp); free(b); return r; }
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    b->capture = ci.bi.flags & VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT ? buffer_capture(d, b->buffer) : 0;
    struct nvg_psparse *sp = b->sp;
    if ((r = nvg_dev_buffer_register(d, b))) { nvg_psparse_free(sp); return r; }
    *out = b;
    return 0;
}

int nvg_buffer_create_on_memory(struct nvg_device *d, VkDeviceMemory memory, uint64_t offset, uint64_t length,
                                uint32_t storage, void *map, struct nvg_buffer **out)
{
    NVG_GATE(d);
    *out = NULL;
    if (!length || !memory || storage > NVG_STORAGE_PRIVATE) return -1;
    struct nvg_buffer *b = calloc(1, sizeof *b);
    if (!b) return VK_ERROR_OUT_OF_HOST_MEMORY;
    b->length = length; b->storage = storage; b->foreign = NVG_BUF_PLACED;
    b->al.memory = (uint64_t)memory; b->al.offset = offset; b->al.size = length;
    /* B5: made again at its address only on memory the core makes again (not the plain memory of a full card) */
    struct buf_ci ci; buffer_info(d, length, BUFFER_USAGE | d->extra_usage, 0, &ci);
    if (d->recover && !rmem_has(d, (uint64_t)memory)) { ci.bi.pNext = NULL; ci.bi.flags = 0; }
    VkResult r = d->vk.CreateBuffer(d->dev, &ci.bi, NULL, &b->buffer);
    if (r) { free(b); return r; }
    VkMemoryRequirements mr;
    d->vk.GetBufferMemoryRequirements(d->dev, b->buffer, &mr);
    if ((mr.alignment && offset % mr.alignment) || (r = d->vk.BindBufferMemory(d->dev, b->buffer, nvg_dev_memory(d, (uint64_t)memory), offset))) {
        d->vk.DestroyBuffer(d->dev, b->buffer, NULL); free(b);
        return r ? r : -1;
    }
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b->buffer };
    b->address = d->vk.GetBufferDeviceAddress(d->dev, &ai);
    b->contents = storage == NVG_STORAGE_PRIVATE ? NULL : map;
    b->capture = ci.bi.flags ? buffer_capture(d, b->buffer) : 0;
    if ((r = nvg_dev_buffer_register(d, b))) return r;
    *out = b;
    return 0;
}

void nvg_buffer_destroy(struct nvg_device *d, struct nvg_buffer *b)
{
    NVG_GATE(d);
    if (!b) return;
    if (defer(d, (struct deferred){ .kind = DEFER_BUFFER, .buffer = b })) {
        d->vk.DeviceWaitIdle(d->dev);   /* no memory to park it: release it once the GPU is idle */
        pthread_mutex_lock(&d->mu); buffer_release(d, b); pthread_mutex_unlock(&d->mu);
    }
}

uint64_t nvg_dev_zero_address(struct nvg_device *d)
{
    struct nvg_buffer *z = atomic_load(&d->zero_buf);
    if (z) return z->address;
    if (__atomic_load_n(&d->zero_failed, __ATOMIC_RELAXED)) return 0;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;   /* one maker at a time; nvg_buffer_create takes d->mu */
    pthread_mutex_lock(&mu);
    if (!(z = atomic_load(&d->zero_buf)) && !d->zero_failed) {
        if (nvg_buffer_create(d, NVG_ZERO_BUFFER_BYTES, NVG_STORAGE_SHARED, &z) || !z || !z->address) {
            if (z) nvg_buffer_destroy(d, z);
            z = NULL;
            __atomic_store_n(&d->zero_failed, 1, __ATOMIC_RELAXED);
        } else {
            memset(z->contents, 0, NVG_ZERO_BUFFER_BYTES);   /* Shared starts zeroed; said again, it is what the table relies on */
            atomic_store(&d->zero_buf, z);
        }
    }
    pthread_mutex_unlock(&mu);
    return z ? z->address : 0;
}

void nvg_table_fill_unbound(struct nvg_cmd *c, uint64_t *table, uint64_t *count)
{
    uint64_t z = 0, n = 0;
    for (uint32_t i = 0; i < NVG_ADDRESS_TABLE_ENTRIES; i++) {
        if (table[i]) continue;
        if (!z && !(z = nvg_dev_zero_address(c->d))) return;   /* none: the entries stay 0, as before */
        table[i] = z; n++;
    }
    if (count) *count += n;
}

int nvg_buffer_requirements(struct nvg_device *d, uint64_t length, uint64_t *size, uint64_t *align)
{
    if (!length) return -1;
    struct buf_ci ci; buffer_info(d, length, BUFFER_USAGE | d->extra_usage, 0, &ci);
    VkDeviceBufferMemoryRequirements q = { VK_STRUCTURE_TYPE_DEVICE_BUFFER_MEMORY_REQUIREMENTS, NULL, &ci.bi };
    VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, NULL, { 0, 0, 0 } };
    d->vk.GetDeviceBufferMemoryRequirements(d->dev, &q, &r);
    *size = r.memoryRequirements.size; *align = r.memoryRequirements.alignment;
    return 0;
}

struct nvg_buffer_stats nvg_buffer_stats(struct nvg_device *d)
{
    pthread_mutex_lock(&d->mu);
    struct nvg_buffer_stats s = { d->live_buffers, 0, d->live_bytes };
    for (size_t i = 0; i < d->ndef; i++) s.parked += d->def[i].kind == DEFER_BUFFER;
    pthread_mutex_unlock(&d->mu);
    return s;
}
