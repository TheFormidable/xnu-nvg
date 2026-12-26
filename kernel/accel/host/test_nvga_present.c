/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Host test of NVGA's display side (kext/nvga_present_core.c, A5) on the real nvga core: format mapping, which planes
 * get scan-out memory, the free order (NVGA's duplicate, nvgfb_forget, KAPI freeMemory) and its retry, flips with and
 * without the writer's semaphore, semaphore imports and their release, the device going away.
 * The RM, NVGFramebuffer and NVKMS are doubles that exist only in this test.
 */
#include "nvga_present_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define TASK_WS 0x2000u
#define WS_CLIENT 0xc1e00020u
#define KCLIENT 0xc1d00001u
#define NVKMS_CLIENT 0xc1d00099u

/* ---- one log of every call, to check orders ---- */
static char LOG[4096];
static void say(const char *fmt, unsigned a)
{
    char b[64];
    snprintf(b, sizeof b, fmt, a);
    if (strlen(LOG) + strlen(b) + 2 < sizeof LOG) { strcat(LOG, b); strcat(LOG, " "); }
}

/* ---- the RM backend double ---- */
static struct {
    uint64_t t;
    uint32_t next, allocs, adopt_fail;
    uint64_t sem[32];
} R;
static uint32_t r_alloc(void *c, uint64_t b, uint32_t l, uint32_t *m, uint64_t *g)
{ (void) c; (void) l; *m = 0x4e470000u + ++R.next; *g = (b + 0xffff) & ~0xffffull; R.allocs++; say("rm_alloc", 0); return 0; }
static void r_free(void *c, uint32_t m) { (void) c; say("rm_free:%x", m & 0xffff); }
static uint32_t r_share(void *c, uint32_t m, uint32_t cl, int g) { (void) c; (void) m; (void) cl; (void) g; return 0; }
static int r_owner(void *c, uint32_t cl, uint64_t t) { (void) c; return cl == WS_CLIENT && t == TASK_WS; }
static int r_fd_owner(void *c, int32_t fd, uint64_t t) { (void) c; (void) fd; (void) t; return 0; }
static uint32_t r_export(void *c, uint32_t m, int32_t fd) { (void) c; (void) m; (void) fd; return 0; }
static uint32_t r_copy(void *c, uint32_t m, uint64_t s, uint64_t b, int on) { (void) c; (void) m; (void) s; (void) b; (void) on; return 0; }
static uint32_t r_sref(void *c, uint32_t cl, uint32_t o, uint32_t i, uint32_t *r) { (void) c; (void) cl; *r = 100 + o; (void) i; say("rm_sem_ref:%u", *r); return 0; }
static uint32_t r_sread(void *c, uint32_t r, uint64_t *v) { (void) c; *v = R.sem[r - 100]; return 0; }
static void r_sunref(void *c, uint32_t r) { (void) c; say("rm_sem_unref:%u", r); }
static uint32_t r_flip(void *c, uint32_t h, uint32_t m, const struct nvga_plane_desc *d) { (void) c; (void) h; (void) m; (void) d; return 0x56; }
static struct { uint32_t arms, disarms, bad_ctx, ref, refuse; uint64_t value; } W;
static uint32_t r_arm(void *c, uint32_t r, uint64_t v) { if (c != (void *) 0x1234) W.bad_ctx++; W.arms++; W.ref = r; W.value = v; return W.refuse; }
static void r_disarm(void *c, uint32_t r, uint64_t v) { if (c != (void *) 0x1234) W.bad_ctx++; W.disarms++; (void) r; (void) v; }
static uint64_t r_now(void *c) { (void) c; return R.t; }
static void r_log(void *c, const char *w, uint32_t s, uint32_t p, uint64_t a, uint64_t b)
{ (void) c; if (getenv("NVGA_TEST_LOG")) fprintf(stderr, "  log: %s (%u %u %llu %llu)\n", w, s, p, (unsigned long long) a, (unsigned long long) b); }

static const struct nvga_backend RMBE = {
    .ctx = (void *) 0x1234, .client = KCLIENT, .vram_alloc = r_alloc, .vram_free = r_free, .share = r_share,
    .client_of_task = r_owner, .fd_of_task = r_fd_owner, .export_fd = r_export, .copy = r_copy, .sem_ref = r_sref,
    .sem_read = r_sread, .sem_unref = r_sunref, .sem_ref_fd = 0, .flip = r_flip, .now_ns = r_now, .log = r_log,
    .sem_arm = r_arm, .sem_disarm = r_disarm };

/* ---- NVGFramebuffer + NVKMS double ---- */
struct kmem { int live; uint32_t h; uint64_t bytes; };
static struct {
    struct nvga_pres_head head;
    int dark, kalloc_fail, memrm_fail, adopt_fail, forget_busy;
    struct kmem km[64]; unsigned nkm;
    uint32_t kicks, flips, flip_status;
    void *last_kmem, *last_ss; uint32_t last_fmt, last_pitch, last_w; uint64_t last_index, last_value;
    int ss_live[8];
} K;
static int k_head(void *c, struct nvga_pres_head *o) { (void) c; if (K.dark) return 1; *o = K.head; return 0; }
static void *k_alloc(void *c, uint64_t b)
{ (void) c; if (K.kalloc_fail || K.nkm == 64) return 0; struct kmem *m = &K.km[K.nkm++]; m->live = 1; m->h = 0xbeef00u + K.nkm; m->bytes = b; say("kalloc", 0); return m; }
static void k_free(void *c, void *m) { (void) c; ((struct kmem *) m)->live = 0; say("kfree:%x", ((struct kmem *) m)->h & 0xff); }
static int k_memrm(void *c, void *m, uint32_t *hc, uint32_t *hm) { (void) c; if (K.memrm_fail) return 21; *hc = NVKMS_CLIENT; *hm = ((struct kmem *) m)->h; return 0; }
static uint32_t k_adopt(void *c, uint32_t hc, uint32_t hm, uint64_t b, uint32_t *h)
{ (void) c; (void) b; if (K.adopt_fail || hc != NVKMS_CLIENT) return 0x65; *h = 0x4e470000u + ++R.next; say("adopt:%x", hm & 0xff); return 0; }
static int k_forget(void *c, void *m) { (void) c; say("forget:%x", ((struct kmem *) m)->h & 0xff); return K.forget_busy ? 20 : 0; }
static int k_flip(void *c, uint32_t h, void *m, uint32_t w, uint32_t hh, uint32_t pitch, uint32_t f, void *ss, uint64_t idx, uint64_t v)
{
    (void) c; (void) h; (void) hh;
    if (K.flip_status) return (int) K.flip_status;
    K.flips++; K.last_kmem = m; K.last_w = w; K.last_pitch = pitch; K.last_fmt = f; K.last_ss = ss; K.last_index = idx; K.last_value = v;
    return 0;
}
static void k_ssfree(void *c, void *ss) { (void) c; *(int *) ss = 0; say("ss_free", 0); }
static void k_kick(void *c) { (void) c; K.kicks++; }
static const struct nvga_pres_ops OPS = { (void *) 0x99, k_head, k_alloc, k_free, k_memrm, k_adopt, k_forget, k_flip, k_ssfree, k_kick };

static const struct nvga_plane_desc D1080 = { 1920, 1080, 7680, NVGA_FOURCC_BGRA, 7680ull * 1080, NVGA_LAYOUT_PITCH, 0, 0, 0, 0 };
static const struct nvga_plane_desc D720 = { 1280, 720, 5120, NVGA_FOURCC_BGRA, 5120ull * 720, NVGA_LAYOUT_PITCH, 0, 0, 0, 0 };

static struct nvga G;
static struct nvga_plane T[16];
static struct nvga_pres P;
static struct nvga_backend BE;

static void reset(void)
{
    memset(&R, 0, sizeof R); memset(&W, 0, sizeof W); memset(&K, 0, sizeof K); memset(&P, 0, sizeof P); LOG[0] = 0;
    R.t = 1000;
    K.head = (struct nvga_pres_head){ 0, 1920, 1080, 256, (1ull << NVGA_NVKMS_X8R8G8B8) | (1ull << NVGA_NVKMS_A8R8G8B8) | (1ull << NVGA_NVKMS_RF16GF16BF16AF16) };
    BE = RMBE;
    nvga_pres_attach(&P, &OPS, &BE);
    P.enabled = 1;
    nvga_init(&G, &BE, T, 16, 1ull << 30);
}

static uint32_t grant(uint32_t surface)
{
    struct nvga_surf_share r = { .version = NVGA_SURF_SHARE_VERSION, .surface = surface, .client = WS_CLIENT, .size = 4096 };
    nvga_grant(&G, TASK_WS, 1, &r);
    CHECK(r.status == NVGA_ST_OK);
    return r.source_memory;
}

static void test_formats(void)
{
    uint32_t f = 0, bpp = 0;
    const uint64_t all = (1ull << NVGA_NVKMS_X8R8G8B8) | (1ull << NVGA_NVKMS_A8R8G8B8) | (1ull << NVGA_NVKMS_X8B8G8R8) |
                         (1ull << NVGA_NVKMS_RF16GF16BF16XF16) | (1ull << NVGA_NVKMS_X2B10G10R10);
    CHECK(nvga_pres_format(NVGA_FOURCC_BGRA, all, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_X8R8G8B8 && bpp == 4);
    CHECK(nvga_pres_format(NVGA_FOURCC_BGRA, 1ull << NVGA_NVKMS_A8R8G8B8, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_A8R8G8B8);
    CHECK(nvga_pres_format(NVGA_FOURCC_RGBA, all, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_X8B8G8R8 && bpp == 4);
    CHECK(nvga_pres_format(NVGA_FOURCC_RGHA, all, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_RF16GF16BF16XF16 && bpp == 8);
    CHECK(nvga_pres_format(NVGA_FOURCC_RGHA, 1ull << NVGA_NVKMS_RF16GF16BF16AF16, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_RF16GF16BF16AF16);
    CHECK(nvga_pres_format(NVGA_FOURCC_RGBA, 1ull << NVGA_NVKMS_X8R8G8B8, &f, &bpp) == NVGA_ST_UNSUPPORTED);   /* not offered */
    CHECK(nvga_pres_format(NVGA_FOURCC_L10R, ~0ull, &f, &bpp) == NVGA_ST_UNSUPPORTED);   /* red high: no NVKMS format */
    CHECK(nvga_pres_format(0x34323076u /* '420v' */, ~0ull, &f, &bpp) == NVGA_ST_UNSUPPORTED);
    /* P8: RGB10A2 once root names its FourCC (red in the low bits: NVKMS's B10G10R10 order) */
    const uint32_t R10 = 0x7231306bu;   /* any FourCC for the test, not a claim about CoreAnimation's */
    CHECK(nvga_pres_rgb10a2() == 0 && nvga_pres_format(R10, ~0ull, &f, &bpp) == NVGA_ST_UNSUPPORTED);
    CHECK(nvga_pres_set_rgb10a2(NVGA_FOURCC_L10R) == NVGA_ST_INVALID && nvga_pres_set_rgb10a2(NVGA_FOURCC_BGRA) == NVGA_ST_INVALID);
    CHECK(nvga_pres_set_rgb10a2(R10) == NVGA_ST_OK && nvga_pres_rgb10a2() == R10);
    CHECK(nvga_pres_format(R10, all, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_X2B10G10R10 && bpp == 4);
    CHECK(nvga_pres_format(R10, 1ull << NVGA_NVKMS_A2B10G10R10, &f, &bpp) == NVGA_ST_OK && f == NVGA_NVKMS_A2B10G10R10);
    CHECK(nvga_pres_format(R10, 1ull << NVGA_NVKMS_X8R8G8B8, &f, &bpp) == NVGA_ST_UNSUPPORTED);   /* head without 10-bit */
    CHECK(nvga_pres_format(NVGA_FOURCC_L10R, ~0ull, &f, &bpp) == NVGA_ST_UNSUPPORTED);
    uint32_t fc[4];
    CHECK(nvga_pres_fourccs((1ull << NVGA_NVKMS_X8R8G8B8) | (1ull << NVGA_NVKMS_X2B10G10R10) | (1ull << NVGA_NVKMS_RF16GF16BF16AF16), fc, 4) == 3
          && fc[0] == NVGA_FOURCC_BGRA && fc[1] == NVGA_FOURCC_RGHA && fc[2] == R10);
    struct nvga_pres_head hd10 = { 0, 1920, 1080, 256, 1ull << NVGA_NVKMS_X2B10G10R10 };
    struct nvga_plane_desc d10 = { 1920, 1080, 7680, R10, 7680ull * 1080, NVGA_LAYOUT_PITCH, 0, 0, 0, 0 };
    CHECK(nvga_pres_scanout_plane(&d10, &hd10, &f) == 1 && f == NVGA_NVKMS_X2B10G10R10);
    d10.bytes_per_row = 7000; CHECK(nvga_pres_scanout_plane(&d10, &hd10, &f) == 0);   /* < width x 4 */
    /* RGBA16F: 8 bytes a pixel, a pitch of the head's alignment */
    struct nvga_pres_head hdh = { 0, 1920, 1080, 256, 1ull << NVGA_NVKMS_RF16GF16BF16AF16 };
    struct nvga_plane_desc dh = { 1920, 1080, 15360, NVGA_FOURCC_RGHA, 15360ull * 1080, NVGA_LAYOUT_PITCH, 0, 0, 0, 0 };
    CHECK(nvga_pres_scanout_plane(&dh, &hdh, &f) == 1 && f == NVGA_NVKMS_RF16GF16BF16AF16);
    dh.bytes_per_row = 7680; CHECK(nvga_pres_scanout_plane(&dh, &hdh, &f) == 0);       /* a BGRA pitch */
    CHECK(nvga_pres_set_rgb10a2(0) == NVGA_ST_OK && nvga_pres_format(R10, ~0ull, &f, &bpp) == NVGA_ST_UNSUPPORTED);

    const struct nvga_pres_head hd = { 0, 1920, 1080, 256, all };
    struct nvga_plane_desc d = D1080;
    CHECK(nvga_pres_scanout_plane(&d, &hd, &f) && f == NVGA_NVKMS_X8R8G8B8);
    d.width = 1919; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));             /* not the mode */
    d = D1080; d.height = 1200; d.bytes = 7680ull * 1200; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));
    d = D1080; d.bytes_per_row = 7680 + 64; d.bytes = d.bytes_per_row * 1080ull; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));   /* pitch align */
    d = D1080; d.bytes_per_row = 4096; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));   /* pitch under width * 4 */
    d = D1080; d.bytes = 7680ull * 1079; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f)); /* allocation too small */
    d = D1080; d.layout = NVGA_LAYOUT_BLOCK_LINEAR; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));
    d = D1080; d.format = NVGA_FOURCC_L10R; CHECK(!nvga_pres_scanout_plane(&d, &hd, &f));
    d = D1080; d.format = NVGA_FOURCC_RGHA; d.bytes_per_row = 15360; d.bytes = 15360ull * 1080; CHECK(nvga_pres_scanout_plane(&d, &hd, &f));
}

static void test_alloc_and_free(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D720, 2);
    uint32_t m1 = grant(1), m2 = grant(2);
    CHECK(P.stats.scan_allocs == 1 && P.stats.plain_allocs == 1 && R.allocs == 1);   /* the 720p plane is not the mode */
    CHECK(nvga_pres_is_scanout(&P, m1) && !nvga_pres_is_scanout(&P, m2));
    CHECK(strstr(LOG, "kalloc adopt:1 ") != NULL);

    /* free order: NVGA's duplicate, nvgfb_forget, KAPI freeMemory */
    LOG[0] = 0;
    nvga_plane_remove(&G, 1, 0);
    char want[64]; snprintf(want, sizeof want, "rm_free:%x forget:1 kfree:1 ", m1 & 0xffff);
    CHECK(strcmp(LOG, want) == 0);
    CHECK(!K.km[0].live && !nvga_pres_is_scanout(&P, m1));

    /* on screen: the free waits, retried from the work loop until nvgfb_forget agrees */
    nvga_plane_add(&G, 3, 0, TASK_WS, &D1080, 3);
    uint32_t m3 = grant(3);
    CHECK(nvga_pres_is_scanout(&P, m3));
    K.forget_busy = 1; LOG[0] = 0;
    uint32_t kicks = K.kicks;
    nvga_plane_remove(&G, 3, 0);
    CHECK(K.km[1].live && P.stats.forget_busy == 1 && K.kicks == kicks + 1);
    CHECK(strstr(LOG, "rm_free") == LOG);          /* NVGA's duplicate went first anyway */
    CHECK(nvga_pres_reap(&P) == 1 && K.km[1].live && P.stats.forget_busy == 1);
    /* 0.5.9: a retry that is still busy does not kick (15th K1: the work loop spun on it) */
    for (int i = 0; i < 5; i++) CHECK(nvga_pres_reap(&P) == 1);
    CHECK(K.kicks == kicks + 1 && P.stats.forget_busy == 1);
    K.forget_busy = 0;
    CHECK(nvga_pres_reap(&P) == 0 && !K.km[1].live && P.stats.forget_retried == 7);
    CHECK(nvga_pres_reap(&P) == 0);

    /* failures on the way: NVKMS's memory freed, the plane gets ordinary memory */
    K.memrm_fail = 1;
    nvga_plane_add(&G, 4, 0, TASK_WS, &D1080, 4); grant(4);
    CHECK(P.stats.scan_alloc_failed == 1 && !K.km[2].live && R.allocs == 2);
    K.memrm_fail = 0; K.adopt_fail = 1;
    nvga_plane_add(&G, 5, 0, TASK_WS, &D1080, 5); grant(5);
    CHECK(P.stats.scan_alloc_failed == 2 && !K.km[3].live && R.allocs == 3);
    K.adopt_fail = 0; K.kalloc_fail = 1;
    nvga_plane_add(&G, 6, 0, TASK_WS, &D1080, 6); grant(6);
    CHECK(P.stats.scan_alloc_failed == 3 && R.allocs == 4);
    K.kalloc_fail = 0; K.dark = 1;
    nvga_plane_add(&G, 7, 0, TASK_WS, &D1080, 7); grant(7);
    CHECK(P.stats.scan_alloc_failed == 3 && R.allocs == 5);   /* dark head: not even tried */
    K.dark = 0; P.enabled = 0;
    nvga_plane_add(&G, 8, 0, TASK_WS, &D1080, 8); grant(8);
    CHECK(R.allocs == 6 && P.stats.scan_allocs == 2);           /* no device: not tried */
}

static void test_flips(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    nvga_plane_add(&G, 3, 0, TASK_WS, &D720, 3);
    grant(1); grant(2); grant(3);

    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(K.flips == 1 && K.last_kmem == &K.km[0] && K.last_fmt == NVGA_NVKMS_X8R8G8B8 && K.last_pitch == 7680 && K.last_w == 1920 && !K.last_ss);
    CHECK(nvga_pres_done(&P, 0, 0) == 1); nvga_present_vblank(&G, 0);
    CHECK(G.heads[0].stats.completed == 1 && P.stats.done_ok == 1);

    /* a plane that is not scan-out memory: refused, dropped, nothing pinned */
    CHECK(nvga_present_submit(&G, 0, 3, 0, 1) == NVGA_ST_OK);
    CHECK(K.flips == 1 && P.stats.flip_not_scanout == 1 && G.heads[0].q[0].state == NVGA_TX_FREE);
    /* NVGFramebuffer refuses (busy, size): counted, dropped */
    K.flip_status = 18;
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);
    CHECK(P.stats.flip_refused == 1 && P.stats.last_flip_status == 18 && G.heads[0].q[0].state == NVGA_TX_FREE);
    K.flip_status = 0;
    /* the mode changed since the allocation: refused before NVGFramebuffer */
    K.head.width = 2560; K.head.height = 1440;
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && P.stats.flip_wrong_size == 1 && K.flips == 1);
    K.head.width = 1920; K.head.height = 1080;
    /* another head than the one driven */
    CHECK(nvga_present_submit(&G, 1, 2, 0, 1) == NVGA_ST_OK && P.stats.flip_wrong_size == 2);

    /* abandoned by the display */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && K.flips == 2);
    CHECK(nvga_pres_done(&P, 0, -1) == 0); nvga_present_flip_failed(&G, 0);
    CHECK(P.stats.done_abandoned == 1 && G.heads[0].stats.completed == 1 && G.heads[0].on_screen.surface == 1);

    /* back to the framebuffer's own buffer: refused while a flip is in flight, then nothing of NVGA stays pinned */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && K.flips == 3);
    CHECK(nvga_present_off(&G, 0) == NVGA_ST_BUSY);
    nvga_present_vblank(&G, 0);
    CHECK(G.planes[1].scanout == 1 && G.planes[0].scanout == 0);
    CHECK(nvga_present_off(&G, 0) == NVGA_ST_OK && G.heads[0].on_screen.state == NVGA_TX_FREE && G.planes[1].scanout == 0);
}

static void test_flip_wait(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    grant(1); grant(2);

    /* frame 1: the writer's semaphore is not imported into NVKMS yet: the core waits for ready, an import is asked */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 3, .value = 5 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    uint32_t kicks = K.kicks;
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(K.flips == 0 && P.stats.flip_wait_not_ready == 1 && K.kicks == kicks + 1);
    uint32_t refs[4], idx[4];
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 4) == 1 && refs[0] == 107 && idx[0] == 3);
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 4) == 0);   /* one import at a time per reference */
    K.ss_live[0] = 1;
    nvga_pres_imported(&P, 107, &K.ss_live[0]);
    R.sem[7] = 5; nvga_present_tick(&G, 0);
    CHECK(K.flips == 1 && !K.last_ss);                       /* frame 1 went when ready, without semaphore */
    nvga_present_vblank(&G, 0);

    /* frame 2 on the same timeline: flipped at once, the display waits on the imported semaphore */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 2, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 9, .sem_index = 4, .value = 6 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    uint32_t n = nvga_pres_imports_to_do(&P, refs, idx, 4);
    CHECK(n == 0);   /* nobody asked yet for 109 */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && K.flips == 1);
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 4) == 1 && refs[0] == 109 && idx[0] == 4);
    K.ss_live[1] = 1; nvga_pres_imported(&P, 109, &K.ss_live[1]);
    nvga_present_tick(&G, 0);
    CHECK(K.flips == 2 && K.last_ss == &K.ss_live[1] && K.last_index == 4 && K.last_value == 6 && P.stats.flip_waits == 1);

    /* release: NVKMS's import before NVGA's RM reference, once, when both the hold and the flip are done */
    LOG[0] = 0;
    R.sem[9] = 6; CHECK(nvga_ready(&G, 2, 0));
    CHECK(strstr(LOG, "rm_sem_unref:109") == NULL && K.ss_live[1] == 1);   /* the pending flip keeps it */
    nvga_present_vblank(&G, 0);
    CHECK(strcmp(LOG, "ss_free rm_sem_unref:109 ") == 0 && K.ss_live[1] == 0);

    /* an import that arrives after its reference went is freed at once */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 11, .sem_index = 0, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 4) == 1 && refs[0] == 111);
    R.sem[11] = 1; nvga_present_tick(&G, 0);                 /* writer done: the hold goes, and its reference */
    CHECK(K.flips == 3);
    K.ss_live[2] = 1; LOG[0] = 0;
    nvga_pres_imported(&P, 111, &K.ss_live[2]);
    CHECK(K.ss_live[2] == 0 && strcmp(LOG, "ss_free ") == 0);
    nvga_present_vblank(&G, 0);

    /* an import that fails: flip_wait keeps falling back, no more imports asked for that reference */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 2, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 12, .sem_index = 0, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 4) == 1);
    nvga_pres_imported(&P, 112, 0);
    nvga_present_tick(&G, 0);
    CHECK(P.stats.sem_import_failed == 1 && nvga_pres_imports_to_do(&P, refs, idx, 4) == 0 && K.flips == 3);
    R.sem[12] = 1; nvga_present_tick(&G, 0);
    CHECK(K.flips == 4);
}

/* The RM may hand the same reference back for the same timeline (one slot per writer semaphore): NVKMS's import is
 * made once and kept while any holder of the reference lives. */
static void test_sem_shared(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    grant(1); grant(2);
    struct nvga_hold_req h1 = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h1);
    struct nvga_hold_req a1 = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h1.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 2, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a1);
    struct nvga_hold_req h2 = { .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h2);
    struct nvga_hold_req a2 = { .op = NVGA_HOLD_ARM, .surface = 2, .hold = h2.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 2, .value = 2 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a2);
    CHECK(a1.status == NVGA_ST_OK && a2.status == NVGA_ST_OK);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    uint32_t refs[2], idx[2];
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 2) == 1 && refs[0] == 107 && idx[0] == 2);
    K.ss_live[0] = 1; nvga_pres_imported(&P, 107, &K.ss_live[0]);
    nvga_present_tick(&G, 0);
    CHECK(K.flips == 1 && K.last_ss == &K.ss_live[0] && K.last_value == 1);
    LOG[0] = 0;
    R.sem[7] = 1; nvga_ready(&G, 1, 0); nvga_present_vblank(&G, 0);   /* frame 1 done: one holder left */
    CHECK(K.ss_live[0] == 1 && strstr(LOG, "ss_free") == NULL && strstr(LOG, "rm_sem_unref:107") != NULL);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);   /* frame 2, same timeline: no new import */
    CHECK(K.flips == 2 && K.last_ss == &K.ss_live[0] && K.last_value == 2 && nvga_pres_imports_to_do(&P, refs, idx, 2) == 0);
    LOG[0] = 0;
    R.sem[7] = 2; nvga_ready(&G, 2, 0); nvga_present_vblank(&G, 0);
    CHECK(K.ss_live[0] == 0 && strcmp(LOG, "ss_free rm_sem_unref:107 ") == 0);
}

/* the same semaphore at another index while the first holder is alive: the entry is reused, its holders still count */
static void test_sem_reindexed(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    grant(1); grant(2);
    struct nvga_hold_req h1 = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h1);
    struct nvga_hold_req a1 = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h1.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 2, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a1);
    struct nvga_hold_req h2 = { .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h2);
    struct nvga_hold_req a2 = { .op = NVGA_HOLD_ARM, .surface = 2, .hold = h2.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 3, .value = 2 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a2);
    CHECK(a1.status == NVGA_ST_OK && a2.status == NVGA_ST_OK);
    R.sem[7] = 1; nvga_ready(&G, 1, 0);   /* the first holder lets go; the second still needs its import */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);
    uint32_t refs[2], idx[2];
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 2) == 1 && refs[0] == 107 && idx[0] == 3);
}

static void test_invalidate(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    uint32_t m1 = grant(1); grant(2);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 2, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 3, .sem_index = 0, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);
    uint32_t refs[2], idx[2];
    CHECK(nvga_pres_imports_to_do(&P, refs, idx, 2) == 1);   /* in flight when the device goes */

    nvga_pres_invalidate(&P);
    CHECK(!P.enabled && !nvga_pres_is_scanout(&P, m1) && P.stats.invalidated == 1);
    K.ss_live[0] = 1; LOG[0] = 0;
    nvga_pres_imported(&P, 103, &K.ss_live[0]);
    CHECK(strcmp(LOG, "") == 0);                              /* the device took it: nothing freed on it */
    /* the planes keep NVGA's duplicate; freeing them does not touch NVKMS any more */
    nvga_plane_remove(&G, 1, 0);
    char want[32]; snprintf(want, sizeof want, "rm_free:%x ", m1 & 0xffff);
    CHECK(strcmp(LOG, want) == 0);
    /* flips refuse; the queued frame is dropped once ready */
    R.sem[3] = 1; nvga_present_tick(&G, 0);
    CHECK(K.flips == 0 && P.stats.flip_not_scanout == 1 && G.heads[0].q[0].state == NVGA_TX_FREE);
    /* new planes get ordinary memory */
    nvga_plane_add(&G, 3, 0, TASK_WS, &D1080, 3); grant(3);
    CHECK(P.stats.scan_allocs == 2 && R.allocs == 1);
}

/* The core's hold wake-ups (sem_arm/sem_disarm) reach the RM backend with the RM's ctx, not this layer's. */
static void test_sem_arm_forwarded(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    grant(1);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 3, .value = 5 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(a.status == NVGA_ST_OK);
    CHECK(W.arms == 1 && W.ref == 107 && W.value == 5 && W.bad_ctx == 0);
    CHECK(G.stats.holds_armed_callback == 1 && G.stats.holds_polled == 0);
    R.sem[7] = 5; CHECK(nvga_ready(&G, 1, 0));
    CHECK(W.disarms == 1 && W.bad_ctx == 0);
    /* a backend without wake-ups keeps none: the core polls */
    struct nvga_backend rm = RMBE; rm.sem_arm = 0; rm.sem_disarm = 0;
    struct nvga_pres p2; memset(&p2, 0, sizeof p2);
    nvga_pres_attach(&p2, &OPS, &rm);
    CHECK(rm.sem_arm == 0 && rm.sem_disarm == 0);
}

/* P8: the present worker sleeps until a wake-up only while every waiting frame waits for woken holds alone. */
static void test_waits_woken(void)
{
    reset();
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    grant(1); grant(2);
    CHECK(nvga_pres_waits_woken(&G) == 1);                    /* nothing waits */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(G.heads[0].q[0].state == NVGA_TX_WAITING && nvga_pres_waits_woken(&G) == 0);   /* opened, not armed */
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 7, .sem_index = 3, .value = 5 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_pres_waits_woken(&G) == 1);                    /* armed with a waiter */
    struct nvga_hold_req h2 = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h2);
    W.refuse = 0x55;                                          /* the RM took no waiter: polled */
    struct nvga_hold_req a2 = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h2.hold, .sem_client = WS_CLIENT, .sem_object = 8, .sem_index = 0, .value = 2 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a2);
    CHECK(a2.status == NVGA_ST_OK && G.stats.holds_polled == 1 && nvga_pres_waits_woken(&G) == 0);
    R.sem[8] = 2; nvga_present_tick(&G, 0);                   /* the polled one is reached and goes */
    CHECK(G.heads[0].q[0].state == NVGA_TX_WAITING && nvga_pres_waits_woken(&G) == 1);
}

/* P8: arming persists until changed; the record names who changed it */
static void test_arming(void)
{
    struct nvga_pres_arming s; memset(&s, 0, sizeof s);
    CHECK(nvga_pres_set_armed(&s, 1, 412, "nvga_ctl") == 1 && s.armed == 1 && s.pid == 412 && !strcmp(s.by, "nvga_ctl") && s.arms == 1);
    CHECK(nvga_pres_set_armed(&s, 1, 900, "nvga_ctl") == 0 && s.pid == 412 && s.arms == 1);   /* already armed: kept */
    CHECK(nvga_pres_set_armed(&s, 0, -1, "stop") == 1 && s.armed == 0 && s.pid == -1 && !strcmp(s.by, "stop") && s.disarms == 1);
    CHECK(nvga_pres_set_armed(&s, 0, 5, "x") == 0 && s.disarms == 1);
    CHECK(nvga_pres_set_armed(&s, 1, 7, "a-process-name-much-longer-than-thirty-two-bytes") == 1 && strlen(s.by) == sizeof s.by - 1);
}

/* K1 13-dic: every slot taken, a plane of the mode's size gets ordinary memory, counted and logged */
static void test_table_full(void)
{
    reset();
    for (unsigned i = 0; i < NVGA_PRES_SCANS; i++) { P.scans[i].state = NVGA_PRES_LIVE; P.scans[i].rm_memory = 0x7000u + i; }
    uint32_t m = 0; uint64_t g = 0;
    CHECK(BE.vram_alloc_plane(BE.ctx, &D1080, D1080.bytes, NVGA_LAYOUT_PITCH, &m, &g) == NVGA_ST_OK);
    CHECK(P.stats.scan_table_full == 1 && P.stats.plain_allocs == 1 && P.stats.scan_allocs == 0 && K.nkm == 0);
    CHECK(!nvga_pres_is_scanout(&P, m));
    CHECK(BE.vram_alloc_plane(BE.ctx, &D720, D720.bytes, NVGA_LAYOUT_PITCH, &m, &g) == NVGA_ST_OK);
    CHECK(P.stats.scan_table_full == 1);   /* not the mode: never a scan-out candidate */
}

int main(void)
{
    test_table_full();
    test_formats(); test_arming(); test_sem_arm_forwarded(); test_waits_woken(); test_alloc_and_free(); test_flips(); test_flip_wait(); test_sem_shared(); test_sem_reindexed(); test_invalidate();
    printf("nvga present: %d/%d checks passed\n", checks - fails, checks);
    /* present_finish frees what is still imported, before the next attach wipes the table */
    P.sems[0].state = NVGA_PRES_SEM_READY; P.sems[0].ss = &K.ss_live[2]; K.ss_live[2] = 1;
    nvga_pres_release_all(&P);
    CHECK(K.ss_live[2] == 0 && P.sems[0].state == NVGA_PRES_SEM_FREE);
    return fails != 0;
}
