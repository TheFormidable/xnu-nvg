/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
/* Host test of the VRAM pager (nvg_texture.c, "VRAM pager"; policy in nvg_pager.h) on a CPU Vulkan implementation.
 * Lavapipe has a single memory type that is device-local, so the test plays the card: images made while the type
 * carries DEVICE_LOCAL count as "in VRAM"; before asking for evictions the flag is taken off, which makes the same type
 * the "system memory" the pager moves to. Every move is a real copy on the device's queue, a real swap of image, views
 * and descriptor, and a real deferred free, under ASan/UBSan and the validation layers (test_pkg_pager.sh).
 *
 * What it checks: an idle image moves and keeps every defined level; a never-used image moves without a copy; an image
 * a command buffer holds (recorded, not yet submitted) stays until that buffer completes; an image with a view stays;
 * moved images work afterwards (copies, reads); destroying an image while or after it moves; many threads reading
 * images while another keeps evicting (nothing is lost, nothing is read half-moved); with NVG_PAGER unset nothing moves. */
#include "nvg_texture_pkg.h"
#include "nvg_heap.h"
#include "nvg_pager.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
enum { RGBA8 = 70 };
#define HUGE_WANT ((1ull << 40) | NVG_PG_FORCE)

static void vram_flag(struct nvg_device *d, int on)
{
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++) {
        if (on) d->mem.memoryTypes[i].propertyFlags |= VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        else d->mem.memoryTypes[i].propertyFlags &= ~(VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    }
}
static void nap(void) { struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }

#define W 512u
#define H 256u
static struct nvg_texture *mk(struct nvg_device *d, uint32_t mips)
{
    struct nvg_texture_desc desc = { NVG_TEX_2D, RGBA8, W, H, 1, mips, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE, NVG_STORAGE_SHARED, 0 };
    struct nvg_texture *t = NULL;
    char why[256];
    int r = nvg_texture_create(d, &desc, &t, why, sizeof why);
    if (r) fprintf(stderr, "  create: %s\n", why);
    CHECK(r == 0 && t);
    return t;
}
static uint32_t pat(uint32_t x, uint32_t y, uint32_t salt) { return x * 0x010101u + y * 0x1003u + salt * 0x01000193u; }
static int fill(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t salt)
{
    const uint32_t w = W >> mip, h = H >> mip, o[3] = { 0, 0, 0 }, s[3] = { w, h, 1 };
    uint32_t *a = malloc((size_t)w * h * 4);
    char why[256];
    for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) a[y * w + x] = pat(x, y, salt + mip);
    int r = nvg_texture_replace(d, t, mip, 0, o, s, a, (uint64_t)w * 4, (uint64_t)w * h * 4, why, sizeof why);
    free(a);
    return r;
}
static int same(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t salt)
{
    const uint32_t w = W >> mip, h = H >> mip, o[3] = { 0, 0, 0 }, s[3] = { w, h, 1 };
    uint32_t *a = calloc((size_t)w * h, 4);
    char why[256];
    int ok = nvg_texture_read(d, t, mip, 0, o, s, a, (uint64_t)w * 4, (uint64_t)w * h * 4, why, sizeof why) == 0;
    for (uint32_t y = 0; ok && y < h; y++) for (uint32_t x = 0; x < w; x++) if (a[y * w + x] != pat(x, y, salt + mip)) { ok = 0; break; }
    free(a);
    return ok;
}
static int run(struct nvg_cmd *c)
{
    CHECK(nvg_cmd_error(c) == 0);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    nvg_cb_release(cb);
    CHECK(ok);
    return ok;
}
static uint64_t moves(struct nvg_device *d)
{
    uint64_t m, b, r, f;
    nvg_texture_pager_stats(d, &m, &b, &r, &f);
    return m;
}
/* ask for evictions until t has left VRAM (or two seconds pass) */
static int evict_until_out(struct nvg_device *d, struct nvg_texture *t)
{
    for (int i = 0; i < 2000; i++) {
        if (!nvg_texture_in_vram(t)) return 1;
        (void)nvg_texture_pager_evict(d, HUGE_WANT);
        nap();
    }
    return !nvg_texture_in_vram(t);
}
/* wait until the device's queue has nothing in flight, so the deferred frees of the swaps have run */
static void quiet(struct nvg_device *d, struct nvg_cq *q)
{
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    run(c);
    nvg_device_collect(d);
}

static void basic(struct nvg_device *d, struct nvg_cq *q)
{
    vram_flag(d, 1);
    struct nvg_texture *a = mk(d, 3);
    if (!a) return;
    CHECK(fill(d, a, 0, 11) == 0 && fill(d, a, 1, 11) == 0);   /* level 2 stays undefined */
    CHECK(nvg_texture_in_vram(a));
    vram_flag(d, 0);
    const uint64_t m0 = moves(d);
    CHECK(evict_until_out(d, a));
    CHECK(moves(d) == m0 + 1);
    CHECK(same(d, a, 0, 11) && same(d, a, 1, 11));
    /* it works as a copy source and a destination afterwards */
    struct nvg_texture *b = mk(d, 3);
    if (b) {
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_copy_texture_all(c, a, b);
        run(c);
        CHECK(same(d, b, 0, 11) && same(d, b, 1, 11));
        CHECK(fill(d, a, 0, 77) == 0 && same(d, a, 0, 77));
        nvg_texture_destroy(d, b);
    }
    /* once out, it is not a candidate again */
    (void)nvg_texture_pager_evict(d, HUGE_WANT);
    CHECK(moves(d) == m0 + 1);
    /* never used: no copy is needed */
    vram_flag(d, 1);
    struct nvg_texture *e = mk(d, 1);
    vram_flag(d, 0);
    if (e) {
        CHECK(nvg_texture_in_vram(e) && evict_until_out(d, e));
        CHECK(fill(d, e, 0, 5) == 0 && same(d, e, 0, 5));
        nvg_texture_destroy(d, e);
    }
    nvg_texture_destroy(d, a);
    quiet(d, q);
}

static void held(struct nvg_device *d, struct nvg_cq *q)
{
    vram_flag(d, 1);
    struct nvg_texture *a = mk(d, 1), *b = mk(d, 1);
    vram_flag(d, 0);
    if (!a || !b) return;
    CHECK(fill(d, a, 0, 21) == 0);
    /* a command buffer that recorded a use of a and b holds them until it completes, even before it is submitted */
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    nvg_blit_copy_texture_all(c, a, b);
    const uint64_t m0 = moves(d);
    for (int i = 0; i < 50; i++) { (void)nvg_texture_pager_evict(d, HUGE_WANT); nap(); }
    CHECK(moves(d) == m0 && nvg_texture_in_vram(a) && nvg_texture_in_vram(b));
    run(c);
    CHECK(evict_until_out(d, a) && evict_until_out(d, b));
    CHECK(same(d, b, 0, 21) && same(d, a, 0, 21));
    nvg_texture_destroy(d, a); nvg_texture_destroy(d, b);

    /* a view keeps its parent where it is */
    vram_flag(d, 1);
    struct nvg_texture *g = mk(d, 2), *v = NULL;
    vram_flag(d, 0);
    char why[256];
    if (g) {
        CHECK(nvg_texture_create_view(d, g, RGBA8, NVG_TEX_2D, 0, 1, 0, 1, 0, &v, why, sizeof why) == 0 && v);
        const uint64_t m1 = moves(d);
        for (int i = 0; i < 50; i++) { (void)nvg_texture_pager_evict(d, HUGE_WANT); nap(); }
        CHECK(moves(d) == m1 && nvg_texture_in_vram(g));
        if (v) nvg_texture_destroy(d, v);
        quiet(d, q);
        CHECK(evict_until_out(d, g));
        nvg_texture_destroy(d, g);
    }
    quiet(d, q);
}

static void destroy_races(struct nvg_device *d, struct nvg_cq *q)
{
    for (int k = 0; k < 20; k++) {
        vram_flag(d, 1);
        struct nvg_texture *a = mk(d, 2);
        vram_flag(d, 0);
        if (!a) return;
        CHECK(fill(d, a, 0, 31 + (uint32_t)k) == 0);
        (void)nvg_texture_pager_evict(d, HUGE_WANT);   /* a move may be in flight right now */
        nvg_texture_destroy(d, a);                       /* the move's own reference keeps the image alive until it ends */
    }
    quiet(d, q);
    uint64_t m, b, r, f;
    nvg_texture_pager_stats(d, &m, &b, &r, &f);
    CHECK(f == 0);
}

#define NT 12
struct stress { struct nvg_device *d; struct nvg_texture **t; atomic_int stop; atomic_int bad; atomic_int reads; };
static void *reader(void *arg)
{
    struct stress *s = arg;
    unsigned k = 0;
    while (!atomic_load(&s->stop)) {
        const unsigned i = (k++ * 7) % NT;
        if (!same(s->d, s->t[i], 0, 100 + i)) atomic_fetch_add(&s->bad, 1);
        atomic_fetch_add(&s->reads, 1);
    }
    return NULL;
}
static void *evictor(void *arg)
{
    struct stress *s = arg;
    for (int i = 0; i < 3000 && !atomic_load(&s->stop); i++) { (void)nvg_texture_pager_evict(s->d, HUGE_WANT); nap(); }
    return NULL;
}
static void stress(struct nvg_device *d, struct nvg_cq *q)
{
    struct nvg_texture *t[NT];
    vram_flag(d, 1);
    for (int i = 0; i < NT; i++) { t[i] = mk(d, 1); if (!t[i]) return; CHECK(fill(d, t[i], 0, 100 + (uint32_t)i) == 0); }
    vram_flag(d, 0);
    struct stress s = { d, t, 0, 0, 0 };
    pthread_t r1, r2, ev;
    pthread_create(&r1, NULL, reader, &s); pthread_create(&r2, NULL, reader, &s); pthread_create(&ev, NULL, evictor, &s);
    for (int i = 0; i < 4000; i++) {   /* until every image has left (the evictor stops itself after its rounds) */
        int out = 0;
        for (int j = 0; j < NT; j++) out += !nvg_texture_in_vram(t[j]);
        if (out == NT) break;
        nap();
    }
    for (int i = 0; i < 50; i++) nap();   /* a few more reads of the moved ones */
    atomic_store(&s.stop, 1);
    pthread_join(r1, NULL); pthread_join(r2, NULL); pthread_join(ev, NULL);
    int out = 0;
    for (int j = 0; j < NT; j++) out += !nvg_texture_in_vram(t[j]);
    CHECK(atomic_load(&s.bad) == 0);
    CHECK(atomic_load(&s.reads) > 0);
    CHECK(out == NT);
    for (int j = 0; j < NT; j++) { CHECK(same(d, t[j], 0, 100 + (uint32_t)j)); nvg_texture_destroy(d, t[j]); }
    quiet(d, q);
    uint64_t m, b, r, f;
    nvg_texture_pager_stats(d, &m, &b, &r, &f);
    CHECK(f == 0 && m >= NT);
    printf("test_texture_pager: stress %d reads, %llu moves, %llu refused\n", atomic_load(&s.reads), (unsigned long long)m,
           (unsigned long long)r);
}

int main(void)
{
    char why[256];
    void *lvp = dlopen("libvulkan_lvp.so", RTLD_NOW | RTLD_NODELETE);
    (void)lvp;
    const int off = getenv("NVG_PAGER") == NULL;
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_texture_pager", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) { printf("test_texture_pager: no Vulkan 1.3 device here (%s): skipped\n", why); return 0; }
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (q && off) {   /* default: the hook is off and nothing moves */
        CHECK(!nvg_texture_pager_enabled(d));
        struct nvg_texture *a = mk(d, 1);
        if (a) {
            CHECK(fill(d, a, 0, 3) == 0);
            vram_flag(d, 0);
            CHECK(nvg_texture_pager_evict(d, HUGE_WANT) == 0 && moves(d) == 0 && nvg_texture_in_vram(a));
            nvg_texture_destroy(d, a);
        }
    } else if (q) {
        CHECK(nvg_texture_pager_enabled(d));
        basic(d, q); held(d, q); destroy_races(d, q); stress(d, q);
    }
    if (q) { quiet(d, q); nvg_cq_destroy(q); }
    nvg_device_destroy(d);
    printf("test_texture_pager: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
