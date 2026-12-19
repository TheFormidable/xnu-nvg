/* SPDX-License-Identifier: Apache-2.0 */
/* Host tests of the nvg-core execution model (nvg_exec.h): resource ids, hazards, allocator. No GPU: these check the
 * barriers and ranges nvg-core will hand to the driver, against the Vulkan synchronization rules. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_exec.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void test_rid(void)
{
    struct nvg_rid_table *t = nvg_rid_table_create(4);
    int objs[5];
    nvg_rid a = nvg_rid_alloc(t, &objs[0]), b = nvg_rid_alloc(t, &objs[1]);
    CHECK(a && b && a != b, "alloc");
    CHECK(nvg_rid_lookup(t, a) == &objs[0] && nvg_rid_lookup(t, b) == &objs[1], "lookup");
    CHECK(!nvg_rid_lookup(t, 0) && !nvg_rid_lookup(t, 99), "invalid ids");
    CHECK(nvg_rid_free(t, a, 10) == 0 && nvg_rid_free(t, a, 10) == -1, "double free refused");
    CHECK(!nvg_rid_lookup(t, a), "freed id dead at once");
    CHECK(nvg_rid_live(t) == 1 && nvg_rid_parked(t) == 1, "counts");
    nvg_rid c = nvg_rid_alloc(t, &objs[2]), d = nvg_rid_alloc(t, &objs[3]), e = nvg_rid_alloc(t, &objs[4]);
    CHECK(c && d && !e, "parked slot is not reused before the GPU passes it");
    CHECK(nvg_rid_retire(t, 9) == 0, "not yet");
    CHECK(nvg_rid_retire(t, 10) == 1 && nvg_rid_parked(t) == 0, "retired");
    e = nvg_rid_alloc(t, &objs[4]);
    CHECK(e && (uint32_t)e == (uint32_t)a && e != a, "slot reused with a new epoch");
    CHECK(!nvg_rid_lookup(t, a) && nvg_rid_lookup(t, e) == &objs[4], "stale id stays dead");
    nvg_rid_table_destroy(t);
}

static struct nvg_hz_use buf(nvg_rid r, uint64_t stages, uint64_t access)
{
    struct nvg_hz_use u = { r, 0, 0, 0, 0, stages, access, 0 };
    return u;
}
static struct nvg_hz_use img(nvg_rid r, uint32_t m0, uint32_t mc, uint32_t l0, uint32_t lc, uint64_t stages,
                             uint64_t access, uint32_t layout)
{
    struct nvg_hz_use u = { r, m0, mc, l0, lc, stages, access, layout };
    return u;
}

static void test_hazards_buffers(void)
{
    struct nvg_hz *h = nvg_hz_create();
    struct nvg_hz_image_barrier ib[8];
    struct nvg_hz_barriers o = { .image = ib, .image_cap = 8 };
    CHECK(nvg_hz_add_buffer(h, 100) == 0 && nvg_hz_add_buffer(h, 101) == 0, "add");
    CHECK(nvg_hz_add_buffer(h, 100) == -1, "duplicate refused");

    /* first write: nothing before it */
    struct nvg_hz_use u1 = buf(100, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE);
    CHECK(nvg_hz_point(h, &u1, 1, &o) == 0 && o.src_stages == 0 && o.image_count == 0, "first write needs no barrier");
    /* RAW in the vertex stage */
    struct nvg_hz_use u2 = buf(100, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_VERTEX_ATTRIBUTE_READ);
    CHECK(nvg_hz_point(h, &u2, 1, &o) == 0, "raw");
    CHECK(o.src_stages == NVG_STAGE_COMPUTE_SHADER && o.src_access == NVG_ACCESS_SHADER_WRITE &&
          o.dst_stages == NVG_STAGE_VERTEX_INPUT && o.dst_access == NVG_ACCESS_VERTEX_ATTRIBUTE_READ, "raw barrier");
    /* the same read again: already visible */
    CHECK(nvg_hz_point(h, &u2, 1, &o) == 0 && o.src_stages == 0, "visible read needs nothing");
    /* a read in another stage: one more barrier from the write */
    struct nvg_hz_use u3 = buf(100, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ);
    CHECK(nvg_hz_point(h, &u3, 1, &o) == 0 && o.src_stages == NVG_STAGE_COMPUTE_SHADER &&
          o.dst_stages == NVG_STAGE_FRAGMENT_SHADER, "raw other stage");
    /* WAR: a write after both reads waits for the readers (execution only) and the old write */
    struct nvg_hz_use u4 = buf(100, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE);
    CHECK(nvg_hz_point(h, &u4, 1, &o) == 0, "war");
    CHECK(o.src_stages == (NVG_STAGE_COMPUTE_SHADER | NVG_STAGE_VERTEX_INPUT | NVG_STAGE_FRAGMENT_SHADER) &&
          o.src_access == NVG_ACCESS_SHADER_WRITE && o.dst_access == NVG_ACCESS_TRANSFER_WRITE, "war barrier");
    /* read-only resource never written: no barrier */
    struct nvg_hz_use u5 = buf(101, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ);
    CHECK(nvg_hz_point(h, &u5, 1, &o) == 0 && o.src_stages == 0, "rar is free");
    /* two resources in one point aggregate into one memory barrier */
    struct nvg_hz_use two[2] = { buf(100, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ),
                                 buf(101, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE) };
    CHECK(nvg_hz_point(h, two, 2, &o) == 0, "aggregate");
    CHECK(o.src_stages == (NVG_STAGE_TRANSFER | NVG_STAGE_COMPUTE_SHADER) &&
          o.src_access == NVG_ACCESS_TRANSFER_WRITE && o.dst_stages == NVG_STAGE_COMPUTE_SHADER, "aggregate barrier");
    /* read and write of one buffer in the same point merge into a write */
    struct nvg_hz_use rmw[2] = { buf(101, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ),
                                 buf(101, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE) };
    CHECK(nvg_hz_point(h, rmw, 2, &o) == 0 && o.src_access == NVG_ACCESS_SHADER_WRITE &&
          o.dst_access == (NVG_ACCESS_SHADER_READ | NVG_ACCESS_SHADER_WRITE), "rmw waw");
    struct nvg_hz_use unk = buf(555, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ);
    CHECK(nvg_hz_point(h, &unk, 1, &o) == -1, "unknown resource");
    nvg_hz_remove(h, 100);
    CHECK(nvg_hz_point(h, &u2, 1, &o) == -1, "removed resource");
    CHECK(nvg_hz_add_buffer(h, 100) == 0 && nvg_hz_point(h, &u2, 1, &o) == 0 && o.src_stages == 0, "re-added is fresh");
    nvg_hz_destroy(h);
}

static void test_hazards_images(void)
{
    struct nvg_hz *h = nvg_hz_create();
    struct nvg_hz_image_barrier ib[8];
    struct nvg_hz_barriers o = { .image = ib, .image_cap = 8 };
    CHECK(nvg_hz_add_image(h, 200, 4, 6, NVG_LAYOUT_UNDEFINED) == 0, "add cube with 4 mips");
    /* render to mip 0 of all faces: one transition from UNDEFINED covering 6 layers */
    struct nvg_hz_use rt = img(200, 0, 1, 0, 6, NVG_STAGE_COLOR_ATTACHMENT_OUT,
                               NVG_ACCESS_COLOR_ATTACHMENT_WRITE, NVG_LAYOUT_COLOR_ATTACHMENT);
    CHECK(nvg_hz_point(h, &rt, 1, &o) == 0 && o.image_count == 1, "one transition");
    CHECK(ib[0].old_layout == NVG_LAYOUT_UNDEFINED && ib[0].new_layout == NVG_LAYOUT_COLOR_ATTACHMENT &&
          ib[0].base_layer == 0 && ib[0].layer_count == 6 && ib[0].mip_count == 1 && ib[0].src_stages == 0, "transition range");
    CHECK(nvg_hz_layout(h, 200, 0, 5) == NVG_LAYOUT_COLOR_ATTACHMENT && nvg_hz_layout(h, 200, 1, 0) == NVG_LAYOUT_UNDEFINED,
          "layouts after");
    CHECK(nvg_hz_written(h, 200) == 1 && nvg_hz_written(h, 4242) == -1 &&
          (nvg_hz_access(h, 200) & NVG_ACCESS_COLOR_ATTACHMENT_WRITE) && nvg_hz_access(h, 4242) == 0, "written/access query");
    /* sample everything: mip 0 goes COLOR->SHADER_READ with the write as source; mips 1-3 UNDEFINED->SHADER_READ */
    struct nvg_hz_use rd = img(200, 0, 4, 0, 6, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ,
                               NVG_LAYOUT_SHADER_READ_ONLY);
    CHECK(nvg_hz_point(h, &rd, 1, &o) == 0 && o.image_count == 2, "two coalesced barriers, got %zu", o.image_count);
    CHECK(ib[0].base_mip == 0 && ib[0].mip_count == 1 && ib[0].layer_count == 6 &&
          ib[0].src_stages == NVG_STAGE_COLOR_ATTACHMENT_OUT && ib[0].src_access == NVG_ACCESS_COLOR_ATTACHMENT_WRITE,
          "mip 0 barrier");
    CHECK(ib[1].base_mip == 1 && ib[1].mip_count == 3 && ib[1].layer_count == 6 && ib[1].src_stages == 0 &&
          ib[1].old_layout == NVG_LAYOUT_UNDEFINED, "mips 1-3 merged");
    /* sampling again in the same stage needs nothing; in compute it needs an execution dependency after the
     * transition (src = fragment, no access: the transition already made its writes available) */
    CHECK(nvg_hz_point(h, &rd, 1, &o) == 0 && o.image_count == 0 && o.src_stages == 0, "same read free");
    struct nvg_hz_use cs = img(200, 2, 1, 3, 1, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ,
                               NVG_LAYOUT_SHADER_READ_ONLY);
    CHECK(nvg_hz_point(h, &cs, 1, &o) == 0 && o.image_count == 0 && o.src_stages == NVG_STAGE_FRAGMENT_SHADER &&
          o.src_access == 0 && o.dst_stages == NVG_STAGE_COMPUTE_SHADER, "chained read");
    /* two layouts for one subresource in a point is an error and changes nothing */
    struct nvg_hz_use bad[2] = { img(200, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC),
                                 img(200, 0, 1, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST) };
    CHECK(nvg_hz_point(h, bad, 2, &o) == -1 && nvg_hz_layout(h, 200, 0, 0) == NVG_LAYOUT_SHADER_READ_ONLY, "conflict");
    struct nvg_hz_use oob = img(200, 3, 2, 0, 1, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    CHECK(nvg_hz_point(h, &oob, 1, &o) == -1, "range outside the image");
    /* too small an array: returns 1, commits nothing, says how many it needs */
    struct nvg_hz_barriers small = { .image = ib, .image_cap = 0 };
    struct nvg_hz_use cp = img(200, 0, 4, 0, 6, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    CHECK(nvg_hz_point(h, &cp, 1, &small) == 1 && small.image_needed >= 1 &&
          nvg_hz_layout(h, 200, 0, 0) == NVG_LAYOUT_SHADER_READ_ONLY, "grow and retry");
    /* WAR transition: each subresource waits for its own readers. Mip 2 layer 3 was also read by compute, so the
     * ranges are mips 0-1, mip 2 layers 0-2, mip 2 layer 3, mip 2 layers 4-5 and mip 3 */
    CHECK(nvg_hz_point(h, &cp, 1, &o) == 0 && o.image_count == 5, "WAR transition: %zu barriers", o.image_count);
    CHECK(ib[0].base_mip == 0 && ib[0].mip_count == 2 && ib[0].layer_count == 6 &&
          ib[0].src_stages == NVG_STAGE_FRAGMENT_SHADER && ib[0].src_access == 0, "mips 0-1");
    CHECK(ib[2].base_mip == 2 && ib[2].base_layer == 3 && ib[2].layer_count == 1 &&
          ib[2].src_stages == (NVG_STAGE_FRAGMENT_SHADER | NVG_STAGE_COMPUTE_SHADER), "the compute-read layer");
    CHECK(ib[4].base_mip == 3 && ib[4].mip_count == 1 && ib[4].layer_count == 6 &&
          ib[4].new_layout == NVG_LAYOUT_TRANSFER_SRC, "mip 3");
    nvg_hz_destroy(h);
}

static void test_hazards_many(void)
{
    /* the table grows past its first size and keeps every resource */
    struct nvg_hz *h = nvg_hz_create();
    struct nvg_hz_barriers o = { 0 };
    for (nvg_rid r = 2; r < 2002; r++) CHECK(nvg_hz_add_buffer(h, r) == 0, "add %llu", (unsigned long long)r);
    for (nvg_rid r = 2; r < 2002; r += 2) nvg_hz_remove(h, r);
    for (nvg_rid r = 3; r < 2002; r += 2) {
        struct nvg_hz_use w = buf(r, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE);
        CHECK(nvg_hz_point(h, &w, 1, &o) == 0 && o.src_stages == 0, "write %llu", (unsigned long long)r);
    }
    nvg_hz_destroy(h);
}

static void test_hazards_churn(void)
{
    /* C-079: 100 000 textures created and released one after another, a few alive: the table is sized by what is
     * alive, not by every resource it ever saw (removed entries are dropped when it fills, without growing it) */
    struct nvg_hz *h = nvg_hz_create();
    for (nvg_rid r = 2; r < 10; r++) CHECK(nvg_hz_add_image(h, r, 1, 1, NVG_LAYOUT_UNDEFINED) == 0, "live %llu", (unsigned long long)r);
    int ok = 1;
    for (nvg_rid r = 100; r < 100100; r++) {
        ok &= nvg_hz_add_image(h, r, 1, 1, NVG_LAYOUT_UNDEFINED) == 0;
        nvg_hz_remove(h, r);
    }
    CHECK(ok, "churn adds");
    CHECK(nvg_hz_capacity(h) <= 64, "capacity %zu after 100 000 short-lived images with 8 alive", nvg_hz_capacity(h));
    uint32_t mips, layers;
    for (nvg_rid r = 2; r < 10; r++) CHECK(nvg_hz_shape(h, r, &mips, &layers) == 0 && mips == 1, "kept %llu", (unsigned long long)r);
    CHECK(nvg_hz_shape(h, 500, &mips, &layers) == -1, "removed stays removed");
    nvg_hz_destroy(h);
}

/* ---- command-buffer trackers resolved at submit ---- */
static int shape_of(void *ctx, nvg_rid rid, uint32_t *mips, uint32_t *layers)
{
    (void)ctx;
    if (rid == 300) { *mips = 0; *layers = 0; return 0; }
    if (rid == 301) { *mips = 2; *layers = 1; return 0; }
    if (rid >= 1000 && rid < 1300) { *mips = 0; *layers = 0; return 0; }
    return -1;
}

static void test_hazards_local(void)
{
    struct nvg_hz *q = nvg_hz_create();
    struct nvg_hz_image_barrier ib[8];
    struct nvg_hz_barriers o = { .image = ib, .image_cap = 8 };
    nvg_hz_add_buffer(q, 300);
    nvg_hz_add_image(q, 301, 2, 1, NVG_LAYOUT_UNDEFINED);

    /* cb1 and cb2 recorded at the same time; cb2 is submitted after cb1 */
    struct nvg_hz *c1 = nvg_hz_create_local(shape_of, NULL), *c2 = nvg_hz_create_local(shape_of, NULL);
    /* cb1: compute writes the buffer and renders to mip 0 */
    struct nvg_hz_use w = buf(300, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE);
    CHECK(nvg_hz_point(c1, &w, 1, &o) == 0 && o.src_stages == 0 && o.image_count == 0, "first write: deferred");
    struct nvg_hz_use rt = img(301, 0, 1, 0, 1, NVG_STAGE_COLOR_ATTACHMENT_OUT, NVG_ACCESS_COLOR_ATTACHMENT_WRITE,
                               NVG_LAYOUT_COLOR_ATTACHMENT);
    CHECK(nvg_hz_point(c1, &rt, 1, &o) == 0 && o.image_count == 0, "first layout: deferred");
    /* inside cb1, a vertex read of the buffer needs a barrier from cb1's own write */
    struct nvg_hz_use vr = buf(300, NVG_STAGE_VERTEX_INPUT, NVG_ACCESS_VERTEX_ATTRIBUTE_READ);
    CHECK(nvg_hz_point(c1, &vr, 1, &o) == 0 && o.src_stages == NVG_STAGE_COMPUTE_SHADER &&
          o.dst_stages == NVG_STAGE_VERTEX_INPUT, "barrier inside the command buffer");
    /* cb2 (recorded meanwhile, knows nothing of cb1): samples mip 0, reads the buffer in two stages */
    struct nvg_hz_use s1 = img(301, 0, 1, 0, 1, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ,
                               NVG_LAYOUT_SHADER_READ_ONLY);
    struct nvg_hz_use b1 = buf(300, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ);
    struct nvg_hz_use b2 = buf(300, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ);
    CHECK(nvg_hz_point(c2, &s1, 1, &o) == 0 && o.image_count == 0, "cb2 first sample deferred");
    CHECK(nvg_hz_point(c2, &b1, 1, &o) == 0 && o.src_stages == 0, "cb2 first read deferred");
    CHECK(nvg_hz_point(c2, &b2, 1, &o) == 0 && o.src_stages == 0, "cb2 second read (no local write) deferred too");
    struct nvg_hz_use unknown = buf(999, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_READ);
    CHECK(nvg_hz_point(c2, &unknown, 1, &o) == -1, "unknown resource in a command buffer");
    CHECK(nvg_hz_written(c2, 301) == 0 && (nvg_hz_access(c2, 301) & NVG_ACCESS_SHADER_READ), "cb2 only read 301");

    /* submit cb1: prologue = the transition UNDEFINED -> COLOR of mip 0; the buffer had no write before */
    CHECK(nvg_hz_resolve(q, c1, &o) == 0 && o.image_count == 1 && o.src_stages == 0, "cb1 prologue");
    CHECK(ib[0].old_layout == NVG_LAYOUT_UNDEFINED && ib[0].new_layout == NVG_LAYOUT_COLOR_ATTACHMENT &&
          ib[0].base_mip == 0 && ib[0].mip_count == 1, "cb1 transition");
    CHECK(nvg_hz_layout(q, 301, 0, 0) == NVG_LAYOUT_COLOR_ATTACHMENT && nvg_hz_layout(q, 301, 1, 0) == NVG_LAYOUT_UNDEFINED,
          "queue state after cb1");
    /* submit cb2: prologue = COLOR -> SHADER_READ after cb1's render, and cb1's compute write made visible to both
     * reading stages (the vertex read in cb1 does not cover them) */
    CHECK(nvg_hz_resolve(q, c2, &o) == 0 && o.image_count == 1, "cb2 prologue");
    CHECK(ib[0].src_stages == NVG_STAGE_COLOR_ATTACHMENT_OUT && ib[0].src_access == NVG_ACCESS_COLOR_ATTACHMENT_WRITE &&
          ib[0].old_layout == NVG_LAYOUT_COLOR_ATTACHMENT && ib[0].new_layout == NVG_LAYOUT_SHADER_READ_ONLY, "cb2 image");
    CHECK(o.src_stages == NVG_STAGE_COMPUTE_SHADER && o.src_access == NVG_ACCESS_SHADER_WRITE &&
          o.dst_stages == (NVG_STAGE_FRAGMENT_SHADER | NVG_STAGE_COMPUTE_SHADER) && o.dst_access == NVG_ACCESS_SHADER_READ,
          "cb2 buffer");
    /* a third command buffer writing the buffer must wait for cb1's vertex read and cb2's two reads (WAR) */
    struct nvg_hz *c3 = nvg_hz_create_local(shape_of, NULL);
    struct nvg_hz_use w3 = buf(300, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE);
    CHECK(nvg_hz_point(c3, &w3, 1, &o) == 0 && o.src_stages == 0, "cb3 deferred");
    CHECK(nvg_hz_resolve(q, c3, &o) == 0 &&
          o.src_stages == (NVG_STAGE_COMPUTE_SHADER | NVG_STAGE_VERTEX_INPUT | NVG_STAGE_FRAGMENT_SHADER) &&
          o.dst_stages == NVG_STAGE_TRANSFER, "cb3 WAR against both earlier command buffers: src 0x%llx",
          (unsigned long long)o.src_stages);
    CHECK(nvg_hz_resolve(c1, c2, &o) == -1, "resolve needs a queue tracker and a local one");
    nvg_hz_destroy(c1); nvg_hz_destroy(c2); nvg_hz_destroy(c3); nvg_hz_destroy(q);
}

/* One point whose first uses make the local table grow: the rows gathered before the growth moved (K1 24H241 13:18,
 * 13:21: WindowServer died opening Launchpad, a command buffer with hundreds of new resources). */
static void test_hazards_local_grow(void)
{
    struct nvg_hz *q = nvg_hz_create();
    struct nvg_hz_image_barrier ib[8];
    struct nvg_hz_barriers o = { .image = ib, .image_cap = 8 };
    struct nvg_hz_use u[250];
    for (int i = 0; i < 250; i++) {
        nvg_hz_add_buffer(q, 1000 + (nvg_rid)i);
        u[i] = buf(1000 + (nvg_rid)i, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ);
    }
    struct nvg_hz *c = nvg_hz_create_local(shape_of, NULL);
    CHECK(nvg_hz_point(c, u, 250, &o) == 0, "250 first uses in one point");
    CHECK(nvg_hz_resolve(q, c, &o) == 0, "resolved");
    nvg_hz_destroy(c); nvg_hz_destroy(q);
}

/* ---- allocator ---- */
struct fake_mem { int blocks, frees, fail_next; uint64_t next; };
static int fm_alloc(void *ctx, uint32_t type, uint64_t size, uint64_t *out)
{
    struct fake_mem *m = ctx;
    (void)type; (void)size;
    if (m->fail_next) { m->fail_next = 0; return -12; }
    m->blocks++;
    *out = ++m->next;
    return 0;
}
static void fm_free(void *ctx, uint32_t type, uint64_t handle) { struct fake_mem *m = ctx; (void)type; (void)handle; m->frees++; }

static void test_allocator(void)
{
    struct fake_mem fm = { 0 };
    struct nvg_allocator *a = nvg_allocator_create(fm_alloc, fm_free, &fm);
    struct nvg_allocation x, y, z, d, big[16];
    CHECK(nvg_alloc(a, 4, 100, 3, &x) == -1, "align must be a power of two");
    CHECK(nvg_alloc(a, 4, 100, 16, &x) == 0 && x.offset == 0 && !x.dedicated && fm.blocks == 1, "first");
    CHECK(nvg_alloc(a, 4, 300, 256, &y) == 0 && y.memory == x.memory && y.offset == 512, "300 B takes 512 at 512");
    CHECK(nvg_alloc(a, 4, 64 << 10, 64 << 10, &z) == 0 && z.offset % (64 << 10) == 0 && z.offset != 0, "64 KiB aligned");
    CHECK(nvg_alloc(a, 2, 100, 16, &d) == 0 && d.memory != x.memory && fm.blocks == 2, "another type, another block");
    nvg_free(a, &d);
    CHECK(fm.frees == 1, "empty block given back");
    CHECK(nvg_alloc(a, 4, 5 << 20, 4096, &d) == 0 && d.dedicated && d.offset == 0, "dedicated above 4 MiB");
    struct nvg_alloc_stats s = nvg_alloc_stats(a);
    CHECK(s.blocks == 1 && s.dedicated == 1 && s.allocations == 4, "stats");
    nvg_free(a, &d); nvg_free(a, &x); nvg_free(a, &y);
    CHECK(fm.frees == 2 && nvg_alloc_stats(a).blocks == 1, "block kept while z lives");
    nvg_free(a, &z);
    CHECK(fm.frees == 3 && nvg_alloc_stats(a).blocks == 0 && nvg_alloc_stats(a).used_bytes == 0, "all back");
    /* 16 x 4 MiB = one full block; the 17th opens a second one; no overlap */
    for (int i = 0; i < 16; i++) CHECK(nvg_alloc(a, 1, 4 << 20, 256, &big[i]) == 0 && !big[i].dedicated, "big %d", i);
    for (int i = 0; i < 16; i++)
        for (int j = i + 1; j < 16; j++)
            CHECK(big[i].offset != big[j].offset, "overlap %d %d", i, j);
    CHECK(nvg_alloc_stats(a).blocks == 1, "one full block");
    CHECK(nvg_alloc(a, 1, 256, 256, &x) == 0 && x.memory != big[0].memory, "full block, new one");
    /* buddies merge back: free all 16 and a 64 MiB-sized span becomes free again (the block is returned) */
    for (int i = 0; i < 16; i++) nvg_free(a, &big[i]);
    CHECK(nvg_alloc_stats(a).blocks == 1, "first block returned");
    fm.fail_next = 1;
    CHECK(nvg_alloc(a, 9, 256, 256, &y) == -12, "driver error passes through");
    CHECK(nvg_allocator_destroy(a) == 1, "one leak reported (x)");
}

/* the pool of empty blocks (unified memory manager): kept up to the maximum, reused first, trimmed on demand and when the
 * driver refuses a new block */
static void test_pool(void)
{
    struct fake_mem fm = { 0 };
    struct nvg_allocator *a = nvg_allocator_create(fm_alloc, fm_free, &fm);
    struct nvg_allocation x, y, z, w, big_keep[12];
    nvg_alloc_set_pool(a, 1);
    CHECK(nvg_alloc(a, 1, 100, 16, &x) == 0 && nvg_alloc(a, 2, 100, 16, &y) == 0 && fm.blocks == 2, "pool: two blocks");
    nvg_free(a, &x);
    CHECK(fm.frees == 0 && nvg_alloc_stats(a).pooled == 1 && nvg_alloc_stats(a).blocks == 2, "pool: first empty block kept");
    nvg_free(a, &y);
    CHECK(fm.frees == 1 && nvg_alloc_stats(a).pooled == 1 && nvg_alloc_stats(a).blocks == 1, "pool: second one is over the maximum");
    CHECK(nvg_alloc(a, 1, 100, 16, &z) == 0 && fm.blocks == 2 && nvg_alloc_stats(a).pooled == 0 && z.offset == 0,
          "pool: the kept block is reused, no new one from the driver");
    nvg_free(a, &z);
    CHECK(nvg_alloc_stats(a).pooled == 1 && nvg_alloc_stats(a).pooled_bytes == NVG_ALLOC_BLOCK, "pool: kept again");
    /* another type does not take the kept block of the first: a new one, the pool is trimmed when the driver refuses */
    fm.fail_next = 1;
    CHECK(nvg_alloc(a, 7, 100, 16, &w) == 0 && nvg_alloc_stats(a).pooled == 0 && fm.frees == 2,
          "pool: the driver refused, the kept block went back and the request was retried");
    nvg_free(a, &w);
    CHECK(nvg_alloc_stats(a).pooled == 1, "pool: kept");
    nvg_alloc_set_pool(a, 0);
    CHECK(nvg_alloc_stats(a).pooled == 0 && nvg_alloc_stats(a).blocks == 0 && fm.frees == 3, "pool: lowering the maximum gives it back");
    nvg_alloc_set_pool(a, 2);
    CHECK(nvg_alloc(a, 1, 100, 16, &x) == 0 && nvg_alloc(a, 1, 5 << 20, 4096, &y) == 0 && y.dedicated, "pool: dedicated");
    fm.fail_next = 1;
    nvg_free(a, &x);
    CHECK(nvg_alloc(a, 3, 6 << 20, 4096, &z) == 0 && fm.frees == 4, "pool: a refused dedicated request trims and retries");
    nvg_free(a, &y); nvg_free(a, &z);
    CHECK(fm.frees == 4 && nvg_alloc_stats(a).kept_dedicated == 2 && nvg_alloc_stats(a).kept_dedicated_bytes == (11u << 20),
          "pool: freed dedicated memory is kept");
    /* a request it fits with at most a quarter to spare takes it; the rounded size (whole MiB) is what is matched */
    const int b0 = fm.blocks;
    CHECK(nvg_alloc(a, 1, (5u << 20) - 100, 4096, &x) == 0 && x.dedicated && x.memory == y.memory && fm.blocks == b0,
          "pool: same type and size: the kept memory, nothing from the driver");
    CHECK(nvg_alloc(a, 1, 6u << 20, 4096, &w) == 0 && w.memory != z.memory && fm.blocks == b0 + 1,
          "pool: the 6 MiB one is of another type: a new one");
    nvg_free(a, &w);
    CHECK(nvg_alloc(a, 3, 5u << 20, 4096, &w) == 0 && w.memory == z.memory && w.dsize == (6u << 20) && fm.blocks == b0 + 1,
          "pool: 6 MiB serves 5 MiB (a fifth to spare)");
    nvg_free(a, &w);
    CHECK(nvg_alloc(a, 3, 4200u << 10, 4096, &w) == 0 && w.memory == z.memory && fm.blocks == b0 + 1,
          "pool: 4.1 MiB rounds to 5 MiB, which the kept 6 MiB serves");
    nvg_free(a, &w); nvg_free(a, &x);
    CHECK(nvg_alloc_stats(a).kept_dedicated == 3, "pool: three kept");
    nvg_alloc_set_pool(a, 0);
    CHECK(nvg_alloc_stats(a).kept_dedicated == 0 && fm.frees == 7, "pool: no pool, nothing kept");
    CHECK(nvg_alloc(a, 1, 5u << 20, 4096, &x) == 0 && fm.blocks == b0 + 2, "pool: from the driver again");
    nvg_free(a, &x);
    CHECK(fm.frees == 8 && nvg_alloc_stats(a).kept_dedicated == 0, "pool: given back at once without a pool");
    nvg_alloc_set_pool(a, 1);
    for (int i = 0; i < 12; i++) { struct nvg_allocation t; CHECK(nvg_alloc(a, 5, 9u << 20, 4096, &t) == 0, "t%d", i); big_keep[i] = t; }
    for (int i = 0; i < 12; i++) nvg_free(a, &big_keep[i]);
    CHECK(nvg_alloc_stats(a).kept_dedicated == 7 && nvg_alloc_stats(a).kept_dedicated_bytes == 63u << 20,
          "pool: no more bytes than one 64 MiB block");
    CHECK(nvg_alloc_trim(a) == 7 && nvg_allocator_destroy(a) == 0, "pool: trim gives the kept memory back, no leaks");
}

/* slim (nvg_memmgr.h): growing blocks and the idle return */
static void test_slim(void)
{
    struct fake_mem fm = { 0 };
    struct nvg_allocator *a = nvg_allocator_create(fm_alloc, fm_free, &fm);
    struct nvg_allocation x, y, z, big[5], d;
    nvg_alloc_set_pool(a, 2);
    nvg_alloc_set_first_block(a, 8u << 20);
    CHECK(nvg_alloc(a, 1, 100, 16, &x) == 0 && nvg_alloc_stats(a).block_bytes == (8u << 20), "slim: the first block is 8 MiB");
    CHECK(nvg_alloc(a, 2, 100, 16, &y) == 0 && nvg_alloc_stats(a).block_bytes == (16u << 20), "slim: each type starts at 8 MiB");
    /* 8 MiB holds two 4 MiB requests minus what x takes: one more fits, the next opens a 16 MiB block */
    CHECK(nvg_alloc(a, 1, 4u << 20, 256, &big[0]) == 0 && big[0].memory == x.memory && big[0].offset + (4u << 20) <= (8u << 20),
          "slim: 4 MiB inside the 8 MiB block");
    CHECK(nvg_alloc(a, 1, 4u << 20, 256, &big[1]) == 0 && big[1].memory != x.memory &&
          nvg_alloc_stats(a).block_bytes == (32u << 20), "slim: the second block of the type is 16 MiB");
    for (int i = 2; i < 5; i++) CHECK(nvg_alloc(a, 1, 4u << 20, 256, &big[i]) == 0 && big[i].memory == big[1].memory, "slim: 16 MiB holds %d", i);
    CHECK(nvg_alloc(a, 1, 4u << 20, 256, &z) == 0 && z.memory != big[1].memory && nvg_alloc_stats(a).block_bytes == (64u << 20),
          "slim: the third is 32 MiB");
    for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++)
        CHECK(big[i].memory != big[j].memory || big[i].offset + (4u << 20) <= big[j].offset || big[j].offset + (4u << 20) <= big[i].offset,
              "slim: no overlap %d %d", i, j);
    /* idle return: empty blocks kept by the pool go after idle_ms unused, stamped at the first call that sees them */
    for (int i = 1; i < 5; i++) nvg_free(a, &big[i]);
    CHECK(nvg_alloc_stats(a).pooled == 1 && nvg_alloc_stats(a).pooled_bytes == (16u << 20), "slim: the 16 MiB block kept empty");
    CHECK(nvg_alloc(a, 3, 5u << 20, 4096, &d) == 0 && d.dedicated, "slim: dedicated");
    nvg_free(a, &d);
    CHECK(nvg_alloc_stats(a).kept_dedicated == 1, "slim: dedicated kept");
    const int f0 = fm.frees;
    CHECK(nvg_alloc_age(a, 1000, 3000) == 0 && fm.frees == f0, "slim: first sight stamps, frees nothing");
    CHECK(nvg_alloc_age(a, 3999, 3000) == 0 && fm.frees == f0, "slim: not yet idle long enough");
    CHECK(nvg_alloc_age(a, 4000, 3000) == (16u << 20) + (5u << 20) && fm.frees == f0 + 2 &&
          nvg_alloc_stats(a).pooled == 0 && nvg_alloc_stats(a).pooled_bytes == 0 && nvg_alloc_stats(a).kept_dedicated == 0,
          "slim: block and dedicated memory given back");
    /* a block reused before its age is not given back, and is stamped again once it is empty again */
    nvg_free(a, &z);
    CHECK(nvg_alloc_age(a, 5000, 3000) == 0, "slim: stamped");
    CHECK(nvg_alloc(a, 1, 4u << 20, 256, &z) == 0 && nvg_alloc_stats(a).pooled == 0, "slim: reused before the age");
    nvg_free(a, &z);
    CHECK(nvg_alloc_age(a, 8500, 3000) == 0 && nvg_alloc_stats(a).pooled == 1, "slim: emptied again: a new stamp");
    CHECK(nvg_alloc_age(a, 11500, 3000) == (32u << 20) && nvg_alloc_stats(a).pooled == 0, "slim: then it goes");
    /* blocks in use are never aged; the 64 MiB ceiling is reached and kept */
    CHECK(nvg_alloc_age(a, 99999, 0) == 0 && nvg_alloc_stats(a).blocks == 2, "slim: live blocks stay");
    struct nvg_allocation w[3];
    for (int i = 0; i < 3; i++) CHECK(nvg_alloc(a, 4, 4u << 20, 256, &w[i]) == 0, "slim: w%d", i);
    nvg_alloc_set_first_block(a, 0);   /* back to 64 MiB for the types that make blocks from now on */
    struct nvg_allocation q;
    CHECK(nvg_alloc(a, 6, 100, 16, &q) == 0 && nvg_alloc_stats(a).block_bytes == (8u << 20) + (8u << 20) + (8u << 20) + (16u << 20) + (64u << 20),
          "slim: off: a 64 MiB block");
    nvg_free(a, &x); nvg_free(a, &y); nvg_free(a, &big[0]); nvg_free(a, &q);
    for (int i = 0; i < 3; i++) nvg_free(a, &w[i]);
    CHECK(nvg_allocator_destroy(a) == 0, "slim: no leaks");
}

int main(void)
{
    test_rid();
    test_hazards_buffers();
    test_hazards_images();
    test_hazards_many();
    test_hazards_churn();
    test_hazards_local();
    test_hazards_local_grow();
    test_allocator();
    test_pool();
    test_slim();
    printf("nvg_exec: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
