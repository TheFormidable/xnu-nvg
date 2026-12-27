/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Host test of the NVGAccelerator core (phase A0). The backend here is a test double of the RM, the copy engine and
 * the display: it records calls and lets each test decide what the "hardware" answers. It exists only in this test;
 * the kext's backend is NVGRM's RM ops and NVGDisplay's NVKMS KAPI (NVGA-0 §4), and nothing here is shipped.
 */
#include "nvga_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define KCLIENT 0xc1d00001u
#define TASK_APP 0x1000u
#define TASK_WS 0x2000u
#define TASK_OTHER 0x3000u
#define APP_CLIENT 0xc1e00010u
#define WS_CLIENT 0xc1e00020u

struct fake {
    uint64_t t;
    uint32_t next_mem, allocs, frees, shares, revokes, copies_on, copies_off, flips;
    uint32_t refuse_alloc, refuse_alloc_n, refuse_flip, refuse_copy, last_flip_mem, last_flip_head;
    uint64_t sem[16];          /* semaphore values by sem_ref - 1 */
    uint32_t sem_refs, sem_unrefs, exports, exported6, sem_ref_fds;
    /* A5 */
    uint32_t plane_allocs, last_plane_w, flip_waits, refuse_flip_wait, last_wait_sem, unref_log[16], nunref;
    uint64_t last_wait_value;
    uint32_t stall_logs;
};
static struct fake F;

static uint32_t f_alloc(void *c, uint64_t b, uint32_t l, uint32_t *m, uint64_t *got)
{ (void)c; (void)l; if (F.refuse_alloc) return NVGA_ST_NO_VRAM; if (F.refuse_alloc_n) { F.refuse_alloc_n--; return NVGA_ST_NO_VRAM; } *m = 0xbeef0000u + ++F.next_mem; *got = (b + 0xffff) & ~0xffffull; F.allocs++; return 0; }
static void f_free(void *c, uint32_t m) { (void)c; (void)m; F.frees++; }
static uint32_t f_share(void *c, uint32_t m, uint32_t cl, int g) { (void)c; (void)m; (void)cl; if (g) F.shares++; else F.revokes++; return 0; }
static unsigned owner_calls;
static int f_owner(void *c, uint32_t cl, uint64_t task)
{ (void)c; owner_calls++; return (cl == APP_CLIENT && task == TASK_APP) || (cl == WS_CLIENT && task == TASK_WS) || ((cl >> 8) == (APP_CLIENT >> 8) + 1 && task == TASK_OTHER); }
static uint32_t f_copy(void *c, uint32_t m, uint64_t s, uint64_t b, int on) { (void)c; (void)m; (void)s; (void)b; if (F.refuse_copy) return NVGA_ST_RM; if (on) F.copies_on++; else F.copies_off++; return 0; }
static uint32_t f_sref(void *c, uint32_t cl, uint32_t o, uint32_t i, uint32_t *r) { (void)c; (void)cl; (void)o; if (i >= 16) return NVGA_ST_RM; *r = i + 1; F.sem_refs++; return 0; }
static uint32_t f_sref_fd(void *c, int32_t fd, uint32_t i, uint32_t *r)
{ (void)c; F.sem_ref_fds++; if (fd == 6) return NVGA_ST_UNSUPPORTED; if (i >= 16) return 0x65; *r = i + 1; F.sem_refs++; return 0; }
static uint32_t f_sread(void *c, uint32_t r, uint64_t *v) { (void)c; *v = F.sem[r - 1]; return 0; }
static void f_sunref(void *c, uint32_t r) { (void)c; F.sem_unrefs++; if (F.nunref < 16) F.unref_log[F.nunref++] = r; }
static uint32_t f_flip(void *c, uint32_t h, uint32_t m, const struct nvga_plane_desc *d)
{ (void)c; (void)d; if (F.refuse_flip) return NVGA_ST_RM; F.flips++; F.last_flip_head = h; F.last_flip_mem = m; return 0; }
static uint64_t f_now(void *c) { (void)c; return F.t; }
static void f_log(void *c, const char *w, uint32_t s, uint32_t p, uint64_t a, uint64_t b)
{ (void)c; if (strstr(w, "stall")) F.stall_logs++; if (getenv("NVGA_TEST_LOG")) fprintf(stderr, "  log: %s (surface %u plane %u, %llu, %llu)\n", w, s, p, (unsigned long long)a, (unsigned long long)b); }

static int f_fd_owner(void *c, int32_t fd, uint64_t task) { (void)c; return (fd == 5 || fd == 6) && task == TASK_APP; }
static uint32_t f_export(void *c, uint32_t m, int32_t fd)
{ (void)c; (void)m; if (fd == 6 && F.exported6) return NVGA_ST_RM; if (fd == 6) F.exported6 = 1; F.exports++; return 0; }

static const struct nvga_backend BE = {
    .ctx = 0, .client = KCLIENT, .vram_alloc = f_alloc, .vram_free = f_free, .share = f_share, .client_of_task = f_owner,
    .fd_of_task = f_fd_owner, .export_fd = f_export, .copy = f_copy, .sem_ref = f_sref, .sem_read = f_sread,
    .sem_unref = f_sunref, .sem_ref_fd = f_sref_fd, .flip = f_flip, .now_ns = f_now, .log = f_log };
/* A5: the optional display operations */
static uint32_t f_alloc_plane(void *c, const struct nvga_plane_desc *d, uint64_t b, uint32_t l, uint32_t *m, uint64_t *got)
{ F.plane_allocs++; F.last_plane_w = d->width; return f_alloc(c, b, l, m, got); }
static uint32_t f_flip_wait(void *c, uint32_t h, uint32_t m, const struct nvga_plane_desc *d, uint32_t sem, uint64_t v)
{ (void)c; (void)d; if (F.refuse_flip_wait) return NVGA_ST_RM; F.flip_waits++; F.last_flip_head = h; F.last_flip_mem = m; F.last_wait_sem = sem; F.last_wait_value = v; return 0; }
static const struct nvga_plane_desc D1080 = { 1920, 1080, 7680, 0x42475241u /* 'BGRA' */, 7680ull * 1080, NVGA_LAYOUT_PITCH, 0, 0, 0, 0 };

static struct nvga G;
static struct nvga_plane T[16];
static void reset(uint64_t budget) { memset(&F, 0, sizeof F); F.t = 1000; nvga_init(&G, &BE, T, 16, budget); }

static struct nvga_surf_share share_req(uint32_t surface, uint32_t plane, uint32_t client, uint64_t size)
{ return (struct nvga_surf_share){ .version = NVGA_SURF_SHARE_VERSION, .surface = surface, .plane = plane, .client = client, .size = size }; }

static void test_grant(void)
{
    reset(1ull << 30);
    CHECK(nvga_plane_add(&G, 7, 0, TASK_APP, &D1080, 0x5000) == NVGA_ST_OK);
    CHECK(nvga_plane_add(&G, 7, 0, TASK_APP, &D1080, 0x5000) == NVGA_ST_INVALID);   /* twice */
    struct nvga_surf_share r = share_req(7, 0, APP_CLIENT, D1080.bytes);
    nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.source_client == KCLIENT && r.source_memory && r.block);
    CHECK(r.size >= D1080.bytes && (r.size & 0xffff) == 0);
    CHECK(F.allocs == 1 && F.shares == 1 && F.copies_on == 1);
    const uint32_t block = r.block, mem = r.source_memory;
    const unsigned asked = owner_calls;
    r = share_req(7, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);   /* again: same memory, no new share */
    CHECK(r.status == NVGA_ST_OK && r.block == block && r.source_memory == mem && F.shares == 1 && F.allocs == 1 && F.copies_on == 1);
    CHECK(owner_calls == asked && G.stats.grant_owner_known == 1);   /* PA4: the owner was proven by the first grant */
    r = share_req(7, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r);     /* WindowServer reads it too */
    CHECK(r.status == NVGA_ST_OK && r.block == block && F.shares == 2);

    r = share_req(7, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 0, &r); CHECK(r.status == NVGA_ST_NO_SURFACE);
    r = share_req(8, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_NO_SURFACE);
    r = share_req(7, 0, WS_CLIENT, D1080.bytes);  nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_NOT_OWNER);
    r = share_req(7, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_OTHER, 1, &r); CHECK(r.status == NVGA_ST_NOT_OWNER);   /* the same client from another task is asked */
    r = share_req(7, 0, APP_CLIENT, D1080.bytes); r.version = 1; nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_INVALID);
    /* 0.5.9: a whole-plane request may exceed the plane (the importer's padding), not the memory already shared */
    r = share_req(7, 0, APP_CLIENT, 2 * D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_LIMIT);
    r = share_req(7, NVGA_PLANE_RANGED, APP_CLIENT, (4096ull << 32) | 4096); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    r = share_req(7, NVGA_PLANE_RANGED, APP_CLIENT, ((D1080.bytes - 10) << 32) | 4096); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_INVALID);
    CHECK(G.stats.grant_refused == 7);

    struct nvga_plane_desc bl = D1080; bl.layout = NVGA_LAYOUT_BLOCK_LINEAR;
    CHECK(nvga_plane_add(&G, 9, 0, TASK_APP, &bl, 0x6000) == NVGA_ST_OK);
    r = share_req(9, 0, APP_CLIENT, bl.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_UNSUPPORTED);

    CHECK(nvga_plane_add(&G, 10, 0, TASK_APP, &D1080, 0x7000) == NVGA_ST_OK);
    F.refuse_alloc = 1;
    r = share_req(10, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_NO_VRAM);
    F.refuse_alloc = 0;

    nvga_plane_remove(&G, 7, 0);
    CHECK(F.revokes == 2 && F.frees == 1 && G.vram_used == 0);
}

static void test_export(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 11, 0, TASK_APP, &D1080, 0x5000);
    struct nvga_surf_export e = { .surface = 11, .fd = 6, .size = D1080.bytes };
    nvga_export(&G, TASK_APP, 1, &e);
    CHECK(e.status == NVGA_ST_OK && e.block && e.size >= D1080.bytes && F.exports == 1 && F.copies_on == 1 && F.shares == 0);
    e.size = D1080.bytes; nvga_export(&G, TASK_APP, 1, &e);   /* RM: one export per descriptor */
    CHECK(e.status == NVGA_ST_RM);
    e = (struct nvga_surf_export){ .surface = 11, .fd = 5, .size = D1080.bytes };
    nvga_export(&G, TASK_WS, 1, &e); CHECK(e.status == NVGA_ST_NOT_OWNER);    /* someone else's descriptor */
    nvga_export(&G, TASK_APP, 0, &e); CHECK(e.status == NVGA_ST_NO_SURFACE);
    e.fd = -1; nvga_export(&G, TASK_APP, 1, &e); CHECK(e.status == NVGA_ST_INVALID);
    e.fd = 5; e.size = D1080.bytes * 2; nvga_export(&G, TASK_APP, 1, &e); CHECK(e.status == NVGA_ST_LIMIT);   /* 0.5.9 */
    e.size = D1080.bytes * 3; nvga_export(&G, TASK_APP, 1, &e); CHECK(e.status == NVGA_ST_INVALID);
    CHECK(G.stats.exports == 1 && G.stats.export_refused == 6);
    /* an exported plane is pinned in video memory, and the exporter may mark it dirty and hold it */
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 11 };
    nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);
    CHECK(nvga_evict(&G, ~0ull) == 0);
    nvga_task_gone(&G, TASK_APP);
    CHECK(F.revokes == 0 && nvga_evict(&G, ~0ull) > 0 && F.copies_off == 1);   /* nothing to revoke; RM keeps imports alive */
}

static void test_grant_limit(void)
{
    reset(1ull << 30);
    CHECK(nvga_plane_add(&G, 1, 0, TASK_OTHER, &D1080, 1) == NVGA_ST_OK);
    for (uint32_t i = 0; i < NVGA_MAX_GRANTS + 1; i++) {
        struct nvga_surf_share r = share_req(1, 0, (((APP_CLIENT >> 8) + 1) << 8) | i, D1080.bytes);
        nvga_grant(&G, TASK_OTHER, 1, &r);
        CHECK(r.status == (i < NVGA_MAX_GRANTS ? NVGA_ST_OK : NVGA_ST_LIMIT));
    }
}

static void test_dirty_and_cpu(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 3, 0, TASK_APP, &D1080, 0x5000);
    struct nvga_surf_share r = share_req(3, 0, APP_CLIENT, D1080.bytes);
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 3 };
    nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_NOT_OWNER);   /* no grant yet */
    nvga_grant(&G, TASK_APP, 1, &r);
    d.block = r.block + 1; nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_MOVED);
    d.block = r.block;     nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);
    struct nvga_surf_state s = { .surface = 3 }; nvga_state(&G, &s);
    CHECK(s.status == NVGA_ST_OK && s.valid == NVGA_VALID_VRAM && s.ready && s.grants == 1);

    /* a capture reads it: page-off once, both copies valid, a second read lock copies nothing */
    CHECK(nvga_cpu_lock(&G, 3, 0, 0) == NVGA_ST_OK && F.copies_off == 1);
    CHECK(nvga_cpu_lock(&G, 3, 0, 0) == NVGA_ST_OK && F.copies_off == 1);
    CHECK(nvga_cpu_unlock(&G, 3, 0) == NVGA_ST_OK && nvga_cpu_unlock(&G, 3, 0) == NVGA_ST_OK);
    CHECK(nvga_cpu_unlock(&G, 3, 0) == NVGA_ST_INVALID);
    /* the CPU writes it: on unlock the video memory is brought up to date before anyone reads it there */
    const uint32_t on = F.copies_on;
    CHECK(nvga_cpu_lock(&G, 3, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_cpu_unlock(&G, 3, 0) == NVGA_ST_OK && F.copies_on == on + 1);
    s = (struct nvga_surf_state){ .surface = 3 }; nvga_state(&G, &s);
    CHECK(s.valid == (NVGA_VALID_VRAM | NVGA_VALID_SYS));
    /* ABI 1.5: the generation moved with the DIRTY and the write lock, not with the read locks; a page-off between
     * two reads (both copies valid again) still shows the GPU write a reader missed */
    CHECK(s.gen_valid == 1 && s.gen == 2);
    const uint32_t g0 = s.gen;
    nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);
    CHECK(nvga_cpu_lock(&G, 3, 0, 0) == NVGA_ST_OK && nvga_cpu_unlock(&G, 3, 0) == NVGA_ST_OK);   /* third party's page-off */
    s = (struct nvga_surf_state){ .surface = 3 }; nvga_state(&G, &s);
    CHECK(s.valid == (NVGA_VALID_VRAM | NVGA_VALID_SYS) && s.gen == g0 + 1);
}

/* The GPU drew into a plane whose system pages were never paged off (they are stale): a seed that moved (a CPU write
 * lock taken before that draw, seen late) must not put those pages over what the GPU drew. 900448ba did and reinicio23
 * showed black everywhere but the redrawn parts, the GPU probes all passing (23-dic). */
static void test_stale_sys_never_covers_gpu(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 3, 0, TASK_APP, &D1080, 0x5000);
    struct nvga_surf_share r = share_req(3, 0, APP_CLIENT, D1080.bytes);
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 3 };
    nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(nvga_cpu_wrote(&G, 3, 0) == 1);   /* the CPU filled it once: uploaded at the next grant */
    nvga_grant(&G, TASK_APP, 1, &r);
    d.block = r.block; nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);   /* now the GPU draws */
    const uint32_t on = F.copies_on;
    CHECK(nvga_cpu_wrote(&G, 3, 0) == 0);
    nvga_grant(&G, TASK_APP, 1, &r);
    struct nvga_surf_state s = { .surface = 3 }; nvga_state(&G, &s);
    CHECK(s.valid == NVGA_VALID_VRAM && F.copies_on == on);
}

/* seed_order: a CPU write after the GPU's DIRTY is the newest copy and is uploaded (black band in WebKit tiles,
 * 23-dic); one before it is not (900448ba). */
static void test_seed_order(void)
{
    reset(1ull << 30);
    G.seed_order = 1;
    nvga_plane_add(&G, 3, 0, TASK_APP, &D1080, 0x5000);
    nvga_seed_note(&G, 3, 0, 1);
    struct nvga_surf_share r = share_req(3, 0, APP_CLIENT, D1080.bytes);
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 3 };
    nvga_grant(&G, TASK_APP, 1, &r);
    d.block = r.block; nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);
    nvga_seed_note(&G, 3, 0, 2);                 /* the CPU had written (seed 2) before this DIRTY */
    CHECK(nvga_cpu_seed(&G, 3, 0, 2) == 0);
    const uint32_t on = F.copies_on;
    CHECK(nvga_cpu_seed(&G, 3, 0, 3) == 1);      /* written after it */
    nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(F.copies_on == on + 1);
    /* off (reinicio22): the same CPU write after a DIRTY is refused */
    G.seed_order = 0;
    nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_OK);
    CHECK(nvga_cpu_seed(&G, 3, 0, 4) == 0);
}

static void test_holds(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 4, 0, TASK_APP, &D1080, 0x5000);
    struct nvga_surf_share r = share_req(4, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 4 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &h); CHECK(h.status == NVGA_ST_NOT_OWNER);   /* WindowServer holds no grant */
    nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK && h.hold);
    CHECK(!nvga_ready(&G, 4, 0));
    CHECK(nvga_cpu_lock(&G, 4, 0, 0) == NVGA_ST_BUSY);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 0x5e000001u, .sem_index = 2, .value = 10 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_NOT_OWNER);  /* someone else's semaphore */
    a.sem_client = APP_CLIENT; nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_INVALID);    /* armed twice */
    F.sem[2] = 9;  CHECK(!nvga_ready(&G, 4, 0));
    F.sem[2] = 10; CHECK(nvga_ready(&G, 4, 0));
    CHECK(F.sem_refs == 1 && F.sem_unrefs == 1);

    /* armed from an exported timeline (NVGA_HOLD_ARM_FD): the RMT connection must be the caller's, sem_object 0 */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    struct nvga_hold_req af = { .op = NVGA_HOLD_ARM_FD, .surface = 4, .hold = h.hold, .sem_client = 5, .sem_object = 1, .sem_index = 4, .value = 20 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_INVALID);       /* sem_object is reserved */
    af.sem_object = 0; af.sem_client = (uint32_t) -1;
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_INVALID);       /* negative index */
    af.sem_client = 9;
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_NOT_OWNER);     /* not the caller's connection */
    af.sem_client = 6;
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_UNSUPPORTED);   /* not a semaphore surface */
    af.sem_client = 5; af.sem_index = 20;
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_RM);            /* the RM refused */
    CHECK(F.sem_ref_fds == 2 && F.sem_refs == 1);   /* refused before the backend: never called */
    af.sem_index = 4;
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_OK && F.sem_refs == 2);
    nvga_hold(&G, TASK_APP, APP_CLIENT, &af); CHECK(af.status == NVGA_ST_INVALID);       /* armed twice */
    F.sem[4] = 19; CHECK(!nvga_ready(&G, 4, 0));
    F.sem[4] = 20; CHECK(nvga_ready(&G, 4, 0) && F.sem_unrefs == 2);

    /* An open hold remains owned after a deadline; the timeout is diagnostic, not completion proof. */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    struct nvga_hold_req timed_open = h;
    F.t += NVGA_HOLD_OPEN_TIMEOUT_NS; CHECK(!nvga_ready(&G, 4, 0));
    F.t += 1; CHECK(!nvga_ready(&G, 4, 0) && G.stats.holds_timed_out == 1);

    /* An armed timeout also retains the semaphore reference until its value is reached. */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 3, .value = 5 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    F.t += NVGA_HOLD_ARMED_TIMEOUT_NS; CHECK(!nvga_ready(&G, 4, 0));
    F.t += 1; CHECK(!nvga_ready(&G, 4, 0) && G.stats.holds_timed_out == 2);
    F.sem[3] = 5; CHECK(!nvga_ready(&G, 4, 0));  /* completed armed hold released; open hold remains */
    timed_open.op = NVGA_HOLD_CANCEL; nvga_hold(&G, TASK_APP, APP_CLIENT, &timed_open);
    CHECK(timed_open.status == NVGA_ST_OK && nvga_ready(&G, 4, 0));

    /* cancel, and the limit */
    for (int i = 0; i < NVGA_MAX_HOLDS; i++) { h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK); }
    struct nvga_hold_req x = { .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &x); CHECK(x.status == NVGA_ST_LIMIT);
    x = (struct nvga_hold_req){ .op = NVGA_HOLD_CANCEL, .surface = 4, .hold = h.hold }; nvga_hold(&G, TASK_APP, APP_CLIENT, &x); CHECK(x.status == NVGA_ST_OK);
    x = (struct nvga_hold_req){ .op = 9, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &x); CHECK(x.status == NVGA_ST_INVALID);

    /* Task teardown revokes grants but retains uncertain GPU writes. */
    const uint64_t given = G.stats.holds_given_up;
    nvga_task_gone(&G, TASK_APP);
    struct nvga_surf_state s = { .surface = 4 }; nvga_state(&G, &s);
    CHECK(!s.ready && s.grants == 0 && s.holds_open == NVGA_MAX_HOLDS - 1 && G.stats.holds_given_up == given && F.revokes == 1);
}

static void test_evict(void)
{
    const uint64_t one = (D1080.bytes + 0xffff) & ~0xffffull;
    reset(2 * one);   /* room for two planes */
    nvga_plane_add(&G, 1, 0, TASK_APP, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_APP, &D1080, 2);
    nvga_plane_add(&G, 3, 0, TASK_APP, &D1080, 3);
    struct nvga_surf_share r1 = share_req(1, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r1);
    struct nvga_surf_share r2 = share_req(2, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r2);
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 2, .block = r2.block }; nvga_dirty(&G, TASK_APP, 1, &d);
    struct nvga_surf_share r3 = share_req(3, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r3);
    CHECK(r3.status == NVGA_ST_NO_VRAM);   /* both pinned by grants */
    nvga_task_gone(&G, TASK_APP);          /* grants go; video memory stays until it is needed */
    CHECK(G.vram_used == 2 * one);
    nvga_grant(&G, TASK_APP, 1, &r3);
    CHECK(r3.status == NVGA_ST_OK && G.stats.evictions == 1 && F.copies_off == 0);   /* plane 1 was clean: no page-off */
    r3 = share_req(3, 0, APP_CLIENT, D1080.bytes);
    struct nvga_surf_share r1b = share_req(1, 0, APP_CLIENT, D1080.bytes);
    nvga_task_gone(&G, TASK_APP);
    nvga_grant(&G, TASK_APP, 1, &r1b);     /* plane 1 back: plane 2 is evicted, and it was dirty */
    CHECK(r1b.status == NVGA_ST_OK && G.stats.evictions == 2 && F.copies_off == 1 && r1b.block != r1.block);
    d = (struct nvga_surf_share){ .version = NVGA_SURF_SHARE_VERSION, .surface = 1, .block = r1.block };
    nvga_dirty(&G, TASK_APP, 1, &d); CHECK(d.status == NVGA_ST_MOVED);   /* the old name no longer means anything */
}

static void test_present(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_WS, &D1080, 2);
    nvga_plane_add(&G, 3, 0, TASK_WS, &D1080, 3);
    struct nvga_surf_share r;
    for (uint32_t s = 1; s <= 3; s++) { r = share_req(s, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); }

    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK && F.flips == 1);      /* nothing to wait for: flips */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && F.flips == 1);      /* one flip in flight */
    nvga_present_vblank(&G, 0);
    CHECK(F.flips == 2 && G.heads[0].stats.completed == 1);
    struct nvga_surf_state s1 = { .surface = 1 }; nvga_state(&G, &s1); CHECK(s1.scanout == 1);   /* on screen */
    nvga_present_vblank(&G, 0);
    s1 = (struct nvga_surf_state){ .surface = 1 }; nvga_state(&G, &s1); CHECK(s1.scanout == 0);  /* replaced on screen */

    /* a writer still busy on plane 3: the transaction waits, then flips when the semaphore gets there */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 3 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 3, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 0, .value = 4 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 3, 0, 1) == NVGA_ST_OK && F.flips == 2);
    F.t += 5000; F.sem[0] = 4; nvga_present_tick(&G, 0);
    CHECK(F.flips == 3 && G.heads[0].stats.waited_ns == 5000);
    nvga_present_vblank(&G, 0);

    /* no vsync: a newer frame supersedes the one still waiting */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 0) == NVGA_ST_OK && F.flips == 3);      /* waits for its writer */
    CHECK(nvga_present_submit(&G, 0, 2, 0, 0) == NVGA_ST_OK && F.flips == 4);      /* replaces it and flips */
    CHECK(G.heads[0].stats.replaced == 1 && F.last_flip_mem == r.source_memory - 1);
    s1 = (struct nvga_surf_state){ .surface = 1 }; nvga_state(&G, &s1); CHECK(s1.scanout == 0);

    /* the display refuses: dropped, counted nowhere as flipped, nothing left pinned */
    nvga_present_vblank(&G, 0);
    F.refuse_flip = 1;
    CHECK(nvga_present_submit(&G, 1, 3, 0, 1) == NVGA_ST_OK);
    struct nvga_surf_state s3 = { .surface = 3 }; nvga_state(&G, &s3);
    CHECK(G.heads[1].stats.flipped == 0 && s3.scanout == 0);   /* plane 2 replaced it on head 0; the refused flip pins nothing */
    F.refuse_flip = 0;

    /* a queued surface removed: it leaves the queue */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    CHECK(nvga_present_submit(&G, 2, 2, 0, 1) == NVGA_ST_OK);
    nvga_plane_remove(&G, 2, 0);
    CHECK(G.heads[2].q[0].state == NVGA_TX_FREE && G.heads[0].on_screen.state == NVGA_TX_FREE);
    CHECK(nvga_present_submit(&G, 9, 3, 0, 1) == NVGA_ST_INVALID && nvga_present_submit(&G, 0, 99, 0, 1) == NVGA_ST_NO_SURFACE);
}

/* The device cache's page-off (nvga_cpu_pageoff): force 0 is nvga_cpu_lock's page-off, force 1 copies past the
 * caller's wait but never under scan-out; neither takes a CPU lock. */
static void test_cpu_pageoff(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 5, 0, TASK_APP, &D1080, 0x5000);
    CHECK(nvga_cpu_pageoff(&G, 6, 0, 0) == NVGA_ST_NO_SURFACE && nvga_plane_vram(&G, 6, 0) == NVGA_ST_NO_SURFACE);
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_OK && F.copies_off == 0);       /* system memory only: nothing */
    CHECK(nvga_plane_vram(&G, 5, 0) == NVGA_ST_OK && F.allocs == 1 && F.copies_on == 1);
    CHECK(nvga_plane_vram(&G, 5, 0) == NVGA_ST_OK && F.allocs == 1 && F.copies_on == 1);   /* already there */
    struct nvga_surf_share r = share_req(5, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK && F.allocs == 1);
    struct nvga_surf_share d = { .version = NVGA_SURF_SHARE_VERSION, .surface = 5, .block = r.block }; nvga_dirty(&G, TASK_APP, 1, &d);
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_OK && F.copies_off == 1);
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_OK && F.copies_off == 1);       /* both valid: nothing */
    struct nvga_surf_state s = { .surface = 5 }; nvga_state(&G, &s);
    CHECK(s.valid == (NVGA_VALID_VRAM | NVGA_VALID_SYS));
    CHECK(nvga_cpu_unlock(&G, 5, 0) == NVGA_ST_INVALID);                            /* no CPU lock was taken */

    /* A writer outstanding blocks page-off even when the bounded wait expires. */
    nvga_dirty(&G, TASK_APP, 1, &d);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 5 }; nvga_hold(&G, TASK_APP, 4242, &h); CHECK(h.status == NVGA_ST_OK);
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_BUSY && F.copies_off == 1 && G.stats.pageoff_forced == 0);
    CHECK(nvga_cpu_lock(&G, 5, 0, 0) == NVGA_ST_BUSY);
    struct nvga_plane *p = 0;
    for (unsigned i = 0; i < 16; i++) if (T[i].surface == 5) p = &T[i];
    CHECK(p != 0);
    if (!p) return;
    p->scanout = 1;                                                                 /* never under scan-out */
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 1) == NVGA_ST_BUSY && F.copies_off == 1 && G.stats.pageoff_forced == 1);
    p->scanout = 0;
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 1) == NVGA_ST_BUSY && F.copies_off == 1 && G.stats.pageoff_forced == 2);
    CHECK(!nvga_ready(&G, 5, 0));                                                   /* the hold is still there */
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 1) == NVGA_ST_BUSY && F.copies_off == 1 && G.stats.pageoff_forced == 3);
    h.op = NVGA_HOLD_CANCEL; nvga_hold(&G, TASK_APP, 4242, &h); CHECK(h.status == NVGA_ST_OK);

    /* force 0 with no writer is the page-off nvga_cpu_lock does: the same copies and counters */
    nvga_dirty(&G, TASK_APP, 1, &d);
    const uint64_t po = G.stats.pageoff;
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_OK && G.stats.pageoff == po + 1 && F.copies_off == 2);
    nvga_dirty(&G, TASK_APP, 1, &d);
    CHECK(nvga_cpu_lock(&G, 5, 0, 0) == NVGA_ST_OK && G.stats.pageoff == po + 2 && F.copies_off == 3);
    CHECK(nvga_cpu_unlock(&G, 5, 0) == NVGA_ST_OK);

    /* the copy engine refuses: system memory stays stale and says so */
    nvga_dirty(&G, TASK_APP, 1, &d);
    F.refuse_copy = 1;
    CHECK(nvga_cpu_pageoff(&G, 5, 0, 0) == NVGA_ST_RM);
    F.refuse_copy = 0;
    s = (struct nvga_surf_state){ .surface = 5 }; nvga_state(&G, &s); CHECK(s.valid == NVGA_VALID_VRAM);

    /* the budget: nvga_plane_vram evicts what nobody holds and refuses when nothing can go */
    const uint64_t one = (D1080.bytes + 0xffff) & ~0xffffull;
    reset(one);
    nvga_plane_add(&G, 1, 0, TASK_APP, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_APP, &D1080, 2);
    CHECK(nvga_plane_vram(&G, 1, 0) == NVGA_ST_OK);
    CHECK(nvga_plane_vram(&G, 2, 0) == NVGA_ST_OK && G.stats.evictions == 1 && G.vram_used == one);
    r = share_req(2, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(nvga_plane_vram(&G, 1, 0) == NVGA_ST_NO_VRAM);                           /* plane 2 is granted */

    /* 0.6.45: the RM decides. Under the budget, an allocation the RM refuses evicts what nobody holds and is tried once
     * more (K1 17-dic, Angry Birds after Cmd+Tab: binds refused NO_VRAM); with nothing to evict it stays refused */
    reset(4 * one);
    nvga_plane_add(&G, 1, 0, TASK_APP, &D1080, 1);
    nvga_plane_add(&G, 2, 0, TASK_APP, &D1080, 2);
    CHECK(nvga_plane_vram(&G, 1, 0) == NVGA_ST_OK);
    F.refuse_alloc_n = 1;
    CHECK(nvga_plane_vram(&G, 2, 0) == NVGA_ST_OK && G.stats.evictions == 1 && G.stats.evict_retries == 1 && G.vram_used == one);
    r = share_req(2, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    F.refuse_alloc_n = 1;
    CHECK(nvga_plane_vram(&G, 1, 0) == NVGA_ST_NO_VRAM && G.stats.evict_retries == 1);   /* nothing to evict: no retry */
    F.refuse_alloc_n = 0;
}

/* A5 (2508c38b:docs/historico/diseno/NVGA-A5-pantalla.md): vram_alloc_plane, flip_wait with the hold's semaphore, flip_failed */
static int unrefd(uint32_t r) { for (uint32_t i = 0; i < F.nunref; i++) if (F.unref_log[i] == r) return 1; return 0; }
static void test_present_a5(void)
{
    struct nvga_backend be5 = BE;
    be5.vram_alloc_plane = f_alloc_plane; be5.flip_wait = f_flip_wait;
    memset(&F, 0, sizeof F); F.t = 1000; nvga_init(&G, &be5, T, 16, 1ull << 30);
    for (uint32_t s = 1; s <= 3; s++) nvga_plane_add(&G, s, 0, TASK_WS, &D1080, s);
    struct nvga_surf_share r;
    for (uint32_t s = 1; s <= 3; s++) { r = share_req(s, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); }
    CHECK(F.plane_allocs == 3 && F.allocs == 3 && F.last_plane_w == 1920);   /* the plane-aware allocator, with the plane */

    /* one armed writer: the flip goes out at once, the display waits on its semaphore */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 2, .value = 7 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(F.flip_waits == 1 && F.flips == 0 && F.last_wait_sem == 3 && F.last_wait_value == 7 && G.heads[0].stats.flipped == 1);
    CHECK(!nvga_ready(&G, 1, 0));                                    /* the hold still guards CPU readers           */
    CHECK(nvga_cpu_lock(&G, 1, 0, 0) == NVGA_ST_BUSY);
    F.sem[2] = 7; CHECK(nvga_ready(&G, 1, 0));                        /* the writer finished before the vblank...    */
    CHECK(!unrefd(3));                                               /* ...but the pending flip keeps the reference */
    nvga_present_vblank(&G, 0);
    CHECK(unrefd(3) && G.heads[0].stats.completed == 1 && F.sem_unrefs == 1);

    /* the vblank first: the reference goes back to the hold, which drops it when it retires */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 2, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 4, .value = 9 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && F.flip_waits == 2 && F.last_wait_sem == 5);
    nvga_present_vblank(&G, 0);
    CHECK(!unrefd(5) && G.heads[0].stats.completed == 2);
    F.sem[4] = 9; CHECK(nvga_ready(&G, 2, 0) && unrefd(5) && F.sem_unrefs == 2);

    /* two writers, or one never armed: no early flip, it waits for the plane to be ready */
    struct nvga_hold_req h1 = { .op = NVGA_HOLD_OPEN, .surface = 3 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h1);
    CHECK(nvga_present_submit(&G, 0, 3, 0, 1) == NVGA_ST_OK && F.flip_waits == 2 && F.flips == 0);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 3, .hold = h1.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 6, .value = 1 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    struct nvga_hold_req h2 = { .op = NVGA_HOLD_OPEN, .surface = 3 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h2);
    nvga_present_tick(&G, 0); CHECK(F.flip_waits == 2 && F.flips == 0);
    h2.op = NVGA_HOLD_CANCEL; nvga_hold(&G, TASK_WS, WS_CLIENT, &h2);
    F.refuse_flip_wait = 1; nvga_present_tick(&G, 0);                /* refused: still queued, waits for ready      */
    CHECK(F.flips == 0 && G.heads[0].q[0].state == NVGA_TX_WAITING);
    F.refuse_flip_wait = 0; F.sem[6] = 1; nvga_present_tick(&G, 0);
    CHECK(F.flips == 1 && F.flip_waits == 2 && G.heads[0].q[0].sem_ref == 0);

    /* the display abandons the flip: out of the queue, not completed, the next transaction goes */
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK && F.flips == 1);
    nvga_present_flip_failed(&G, 0);
    CHECK(G.heads[0].stats.completed == 2 && F.flips == 2 && G.heads[0].q[0].surface == 1);
    struct nvga_surf_state s3 = { .surface = 3 }; nvga_state(&G, &s3); CHECK(s3.scanout == 0);   /* never latched     */
    CHECK(G.heads[0].on_screen.surface == 2);                                                    /* the screen keeps 2 */

    /* the writer's process dies while its flip waits: the flip keeps the reference until it ends */
    nvga_present_vblank(&G, 0);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 2 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 2, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 8, .value = 3 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && F.last_wait_sem == 9);
    uint32_t before = F.sem_unrefs;
    nvga_task_gone(&G, TASK_WS);
    CHECK(F.sem_unrefs == before && G.heads[0].q[0].sem_owner == 0);
    nvga_present_flip_failed(&G, 0);
    CHECK(F.sem_unrefs == before && !unrefd(9));
    F.sem[8] = 3; CHECK(nvga_ready(&G, 2, 0));
    CHECK(F.sem_unrefs == before + 1 && unrefd(9));

    /* a plane removed while its flip waits on a lent semaphore: the hold drops it, once */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 1 };
    r = share_req(1, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r);
    nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 10, .value = 3 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    nvga_present_vblank(&G, 0);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK && F.last_wait_sem == 11);
    before = F.sem_unrefs;
    nvga_plane_remove(&G, 1, 0);
    CHECK(F.sem_unrefs == before + 1 && G.heads[0].q[0].state == NVGA_TX_FREE);
}

/* A4 (D-A12): holds ask the backend for a wake-up (sem_arm) and take it back (sem_disarm) before the reference goes,
 * also when the reference is lent to a flip. Events: 'A' arm, 'D' disarm, 'U' unref, with the sem_ref. */
static struct { uint32_t ev[64], n, refuse_arm; uint64_t val[64]; } W;
static void w_ev(uint32_t kind, uint32_t r, uint64_t v) { if (W.n < 64) { W.val[W.n] = v; W.ev[W.n++] = kind << 24 | r; } }
static uint32_t w_arm(void *c, uint32_t r, uint64_t v) { (void)c; if (W.refuse_arm) return 0x56; w_ev('A', r, v); return 0; }
static void w_disarm(void *c, uint32_t r, uint64_t v) { (void)c; w_ev('D', r, v); }
static void w_unref(void *c, uint32_t r) { f_sunref(c, r); w_ev('U', r, 0); }
static int w_seq(const char *kinds, const uint32_t *refs)
{
    uint32_t i = 0;
    for (; kinds[i]; i++) if (i >= W.n || W.ev[i] != ((uint32_t) kinds[i] << 24 | refs[i])) return 0;
    return i == W.n;
}
static void test_hold_wakeups(void)
{
    /* no sem_arm in the backend: holds are polled, as before */
    reset(1ull << 30);
    nvga_plane_add(&G, 4, 0, TASK_APP, &D1080, 0x5000);
    struct nvga_surf_share r = share_req(4, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 2, .value = 10 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a);
    CHECK(a.status == NVGA_ST_OK && G.stats.holds_polled == 1 && G.stats.holds_armed_callback == 0);
    F.sem[2] = 10; CHECK(nvga_ready(&G, 4, 0) && F.sem_unrefs == 1);

    struct nvga_backend bw = BE;
    bw.sem_arm = w_arm; bw.sem_disarm = w_disarm; bw.sem_unref = w_unref;
    bw.vram_alloc_plane = f_alloc_plane; bw.flip_wait = f_flip_wait;
    memset(&W, 0, sizeof W); memset(&F, 0, sizeof F); F.t = 1000; nvga_init(&G, &bw, T, 16, 1ull << 30);
    nvga_plane_add(&G, 4, 0, TASK_APP, &D1080, 0x5000);
    r = share_req(4, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);

    /* ARM: armed at its value; reached: disarmed, then unreferenced */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 2, .value = 10 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a);
    CHECK(a.status == NVGA_ST_OK && W.n == 1 && W.val[0] == 10 && G.stats.holds_armed_callback == 1);
    F.sem[2] = 9; CHECK(!nvga_ready(&G, 4, 0) && W.n == 1);          /* the wake-up says when to look, not more   */
    F.sem[2] = 10; CHECK(nvga_ready(&G, 4, 0));
    { static const uint32_t s[] = { 3, 3, 3 }; CHECK(w_seq("ADU", s) && W.val[1] == 10); }

    /* ARM_FD: cancellation refuses an incomplete GPU write, then releases after completion. */
    memset(&W, 0, sizeof W);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM_FD, .surface = 4, .hold = h.hold, .sem_client = 5, .sem_index = 4, .value = 20 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    h.op = NVGA_HOLD_CANCEL; nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_BUSY);
    F.sem[4] = 20; nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK);
    { static const uint32_t s[] = { 5, 5, 5 }; CHECK(w_seq("ADU", s) && W.val[0] == 20 && W.val[1] == 20); }

    /* the backend cannot arm (reached already, no free waiter): polled, and nothing to disarm */
    memset(&W, 0, sizeof W); W.refuse_arm = 1;
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 6, .value = 1 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a); CHECK(a.status == NVGA_ST_OK && G.stats.holds_polled == 1);
    F.sem[6] = 1; CHECK(nvga_ready(&G, 4, 0));
    { static const uint32_t s[] = { 7 }; CHECK(w_seq("U", s)); }
    W.refuse_arm = 0;

    /* An armed timeout and task teardown retain both waits until each timeline reaches its value. */
    memset(&W, 0, sizeof W);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 8, .value = 4 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a);
    F.t += NVGA_HOLD_ARMED_TIMEOUT_NS + 1; CHECK(!nvga_ready(&G, 4, 0) && G.stats.holds_timed_out == 1);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a.hold = h.hold; a.sem_index = 9; nvga_hold(&G, TASK_APP, APP_CLIENT, &a);
    nvga_task_gone(&G, TASK_APP);
    { static const uint32_t s[] = { 9, 10 }; CHECK(w_seq("AA", s)); }
    CHECK(G.stats.holds_armed_callback == 4);
    F.sem[8] = 4; F.sem[9] = 4; CHECK(nvga_ready(&G, 4, 0));
    { static const uint32_t s[] = { 9, 10, 9, 9, 10, 10 }; CHECK(w_seq("AADUDU", s)); }

    /* lent to a flip_wait flip: the hold's waiter goes when the hold ends, the flip drops the reference later */
    memset(&W, 0, sizeof W);
    nvga_plane_add(&G, 1, 0, TASK_WS, &D1080, 1);
    r = share_req(1, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 1, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 11, .value = 7 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK && F.flip_waits == 1 && F.last_wait_sem == 12);
    CHECK(W.n == 1);                                                 /* lending does not disarm: the hold lives    */
    F.sem[11] = 7; CHECK(nvga_ready(&G, 1, 0));
    { static const uint32_t s[] = { 12, 12 }; CHECK(w_seq("AD", s)); }   /* disarmed, the flip keeps the reference */
    nvga_present_vblank(&G, 0);
    { static const uint32_t s[] = { 12, 12, 12 }; CHECK(w_seq("ADU", s)); }

    /* the writer dies while its flip waits: disarmed at once, unreferenced when the flip ends */
    memset(&W, 0, sizeof W);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    a.hold = h.hold; a.sem_index = 13; a.value = 2; nvga_hold(&G, TASK_WS, WS_CLIENT, &a);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK && F.last_wait_sem == 14);
    nvga_task_gone(&G, TASK_WS);
    { static const uint32_t s[] = { 14 }; CHECK(w_seq("A", s)); }
    nvga_present_flip_failed(&G, 0);
    { static const uint32_t s[] = { 14 }; CHECK(w_seq("A", s)); }
    F.sem[13] = 2; CHECK(nvga_ready(&G, 1, 0));
    { static const uint32_t s[] = { 14, 14, 14 }; CHECK(w_seq("ADU", s)); }

    /* a plane removed with an armed hold: disarmed, then unreferenced */
    memset(&W, 0, sizeof W);
    r = share_req(4, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 4 }; nvga_hold(&G, TASK_APP, APP_CLIENT, &h);
    a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM, .surface = 4, .hold = h.hold, .sem_client = APP_CLIENT, .sem_object = 1, .sem_index = 15, .value = 3 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &a);
    nvga_plane_remove(&G, 4, 0);
    { static const uint32_t s[] = { 16, 16, 16 }; CHECK(w_seq("ADU", s)); }
}

/* F4: only the compositor holds the planes it first took to the GPU; any task with a grant holds its own planes */
static void test_compositor(void)
{
    reset(1ull << 30);
    CHECK(nvga_compositor(&G, 0, 1) == NVGA_ST_INVALID);
    CHECK(nvga_compositor(&G, TASK_WS, 1) == NVGA_ST_OK && nvga_compositor(&G, TASK_WS, 1) == NVGA_ST_OK);   /* once */
    /* WindowServer's own buffer: WindowServer takes it to the GPU first; an app that also holds it cannot hold it */
    nvga_plane_add(&G, 5, 0, TASK_WS, &D1080, 0x5000);
    struct nvga_surf_share r = share_req(5, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); CHECK(r.status == NVGA_ST_OK);
    r = share_req(5, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 5 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &h); CHECK(h.status == NVGA_ST_OK);   /* WindowServer writes it first */
    struct nvga_hold_req c0 = { .op = NVGA_HOLD_CANCEL, .surface = 5, .hold = h.hold };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &c0); CHECK(c0.status == NVGA_ST_OK);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 5 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_COMPOSITOR && G.stats.holds_refused_compositor == 1);
    CHECK(nvga_ready(&G, 5, 0));                                  /* nothing held: the compositor is not stalled */
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 5 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &h); CHECK(h.status == NVGA_ST_OK && h.hold);
    struct nvga_hold_req c = { .op = NVGA_HOLD_CANCEL, .surface = 5, .hold = h.hold };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &c); CHECK(c.status == NVGA_ST_OK);
    /* an app's drawable (also when WindowServer flips it straight to the display): the app took it to the GPU first,
     * so its hold stands, and WindowServer, holding a grant too, may hold it as well */
    nvga_plane_add(&G, 6, 0, TASK_APP, &D1080, 0x6000);
    r = share_req(6, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    r = share_req(6, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); CHECK(r.status == NVGA_ST_OK);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 6 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK && !nvga_ready(&G, 6, 0));
    struct nvga_hold_req w = { .op = NVGA_HOLD_OPEN, .surface = 6 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &w); CHECK(w.status == NVGA_ST_BUSY);
    CHECK(G.stats.holds_refused_compositor == 1);
    /* WindowServer takes an app's surface to the GPU to read it before the app draws: a grant is not a write */
    nvga_plane_add(&G, 7, 0, TASK_APP, &D1080, 0x7000);
    r = share_req(7, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); CHECK(r.status == NVGA_ST_OK);
    r = share_req(7, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 7 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK && G.stats.holds_refused_compositor == 1);
    /* the plane goes and its slot is reused: ownership goes with it */
    nvga_plane_remove(&G, 5, 0);
    nvga_plane_add(&G, 5, 0, TASK_APP, &D1080, 0x5000);
    r = share_req(5, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = 5 };
    nvga_hold(&G, TASK_APP, APP_CLIENT, &h); CHECK(h.status == NVGA_ST_OK);
    /* the compositor's task goes (WindowServer restarted): forgotten; the table holds NVGA_MAX_COMPOSITORS */
    nvga_task_gone(&G, TASK_WS);
    CHECK(G.compositors[0] == 0);
    for (unsigned k = 0; k < NVGA_MAX_COMPOSITORS; k++) CHECK(nvga_compositor(&G, 0x9000u + k, 1) == NVGA_ST_OK);
    CHECK(nvga_compositor(&G, 0x9100u, 1) == NVGA_ST_LIMIT);
    CHECK(nvga_compositor(&G, 0x9000u, 0) == NVGA_ST_OK && nvga_compositor(&G, 0x9100u, 1) == NVGA_ST_OK);
}

/* P7: the kext's own access to a plane's video memory (WindowServer's legacy blits) */
static void test_kernel_access(void)
{
    reset(1ull << 30);
    nvga_plane_add(&G, 7, 0, TASK_WS, &D1080, 0x7000);
    uint32_t mem = 0; struct nvga_plane_desc d = { 0 };
    CHECK(nvga_kernel_access(&G, 8, 0, 0, &mem, &d) == NVGA_ST_NO_SURFACE);
    /* a source: video memory allocated and paged on, its handle and geometry given back, the validity both copies */
    CHECK(nvga_kernel_access(&G, 7, 0, 0, &mem, &d) == NVGA_ST_OK && F.allocs == 1 && F.copies_on == 1);
    CHECK(mem == 0xbeef0001u && d.width == 1920 && d.bytes_per_row == 7680 && d.format == 0x42475241u);
    struct nvga_surf_state s = { .surface = 7 }; nvga_state(&G, &s);
    CHECK(s.valid == (NVGA_VALID_VRAM | NVGA_VALID_SYS));
    /* an access without nvga_kernel_wrote leaves the validity as it was, and pages on nothing more */
    CHECK(nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_OK && F.copies_on == 1);
    s = (struct nvga_surf_state){ .surface = 7 }; nvga_state(&G, &s);
    CHECK(s.valid == (NVGA_VALID_VRAM | NVGA_VALID_SYS) && G.stats.kernel_writes == 0);
    /* the mark: video memory only; the next CPU lock pages off */
    nvga_kernel_wrote(&G, 7, 0);
    s = (struct nvga_surf_state){ .surface = 7 }; nvga_state(&G, &s);
    CHECK(s.valid == NVGA_VALID_VRAM && G.stats.kernel_writes == 1);
    CHECK(nvga_cpu_lock(&G, 7, 0, 0) == NVGA_ST_OK && F.copies_off == 1);
    /* a CPU read lock: a source is fine, a destination is busy */
    CHECK(nvga_kernel_access(&G, 7, 0, 0, &mem, 0) == NVGA_ST_OK);
    CHECK(nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_BUSY);
    CHECK(nvga_cpu_unlock(&G, 7, 0) == NVGA_ST_OK);
    /* a CPU write lock: both busy; after it, the plane is paged on again for the kext */
    CHECK(nvga_cpu_lock(&G, 7, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_kernel_access(&G, 7, 0, 0, &mem, 0) == NVGA_ST_BUSY && nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_BUSY);
    CHECK(nvga_cpu_unlock(&G, 7, 0) == NVGA_ST_OK);
    const uint32_t on = F.copies_on;
    CHECK(nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_OK && F.copies_on == on);   /* the unlock paged it on */
    /* an outstanding writer: busy both ways, until its semaphore gets there */
    struct nvga_surf_share r = share_req(7, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r);
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 7 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = 7, .hold = h.hold, .sem_client = WS_CLIENT, .sem_object = 1, .sem_index = 5, .value = 3 };
    nvga_hold(&G, TASK_WS, WS_CLIENT, &a); CHECK(a.status == NVGA_ST_OK);
    CHECK(nvga_kernel_access(&G, 7, 0, 0, &mem, 0) == NVGA_ST_BUSY && nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_BUSY);
    F.sem[5] = 3;
    CHECK(nvga_kernel_access(&G, 7, 0, 1, &mem, 0) == NVGA_ST_OK);
    /* no video memory to be had: the refusal, nothing marked */
    nvga_plane_add(&G, 9, 0, TASK_WS, &D1080, 0x9000);
    F.refuse_alloc = 1;
    CHECK(nvga_kernel_access(&G, 9, 0, 1, &mem, 0) == NVGA_ST_NO_VRAM);
    nvga_kernel_wrote(&G, 9, 0);   /* without video memory the mark does nothing */
    s = (struct nvga_surf_state){ .surface = 9 }; nvga_state(&G, &s);
    CHECK(s.valid == NVGA_VALID_SYS && G.stats.kernel_writes == 1);
    F.refuse_alloc = 0;
    /* a page-on that fails: the RM's refusal, the system memory still the newest */
    F.refuse_copy = 1;
    CHECK(nvga_kernel_access(&G, 9, 0, 0, &mem, 0) == NVGA_ST_RM);
    s = (struct nvga_surf_state){ .surface = 9 }; nvga_state(&G, &s);
    CHECK(s.valid == NVGA_VALID_SYS);
    F.refuse_copy = 0;
}

/* 0.5.9: the ICD's padded layout (15th K1, G4): rows to 128 B, height to 128 rows; the grant covers it, copies don't */
static void test_vram_min(void)
{
    CHECK(nvga_vram_min(7680, 1080) == 8847360ull && nvga_vram_min(15360, 1080) == 17694720ull);
    CHECK(nvga_vram_min(832, 200) == ((896ull * 256 + 0xffff) & ~0xffffull));
    reset(1ull << 30);
    struct nvga_plane_desc d = D1080; d.vram_min = nvga_vram_min(d.bytes_per_row, d.height);
    CHECK(nvga_plane_add(&G, 9, 0, TASK_APP, &d, 0x5000) == NVGA_ST_OK);
    struct nvga_surf_share r = share_req(9, 0, APP_CLIENT, d.bytes);
    nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.size >= 8847360ull && F.copies_on == 1);
    /* the importer asks for its padded size itself (NVGMetal #136): first grant sets it, later ones cannot grow it */
    reset(1ull << 30);
    CHECK(nvga_plane_add(&G, 10, 0, TASK_APP, &D1080, 0x5000) == NVGA_ST_OK);
    r = share_req(10, 0, APP_CLIENT, 3 * D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_INVALID);                                   /* more than twice the plane */
    r = share_req(10, 0, APP_CLIENT, 8847360ull); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.size >= 8847360ull);
    const uint64_t got = r.size;
    r = share_req(10, 0, WS_CLIENT, got + 0x10000); nvga_grant(&G, TASK_WS, 1, &r);
    CHECK(r.status == NVGA_ST_LIMIT);
    r = share_req(10, 0, WS_CLIENT, got); nvga_grant(&G, TASK_WS, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.size == got);
    r = share_req(10, 0 | NVGA_PLANE_RANGED, WS_CLIENT, D1080.bytes + 1); nvga_grant(&G, TASK_WS, 1, &r);
    CHECK(r.status == NVGA_ST_INVALID);                                   /* a range stays inside the plane */
}


/* 0.6.43: a plane of 64-byte-aligned rows gets video memory of the driver's 128-byte rows; every copy converts them */
static struct { uint32_t calls, on, sys_pitch, vram_pitch, row_bytes, rows; } R;
static uint32_t f_copy_rows(void *c, uint32_t m, uint64_t s, uint32_t sp, uint32_t vp, uint32_t rb, uint32_t rows, int on)
{ (void)c; (void)m; (void)s; R.calls++; R.on = (uint32_t)on; R.sys_pitch = sp; R.vram_pitch = vp; R.row_bytes = rb; R.rows = rows;
  if (on) F.copies_on++; else F.copies_off++; return 0; }
/* A1: page-off in two phases, the copy without the lock (docs/A1-pageoff-sin-cerrojo.md) */
static void test_pageoff_unlocked(void)
{
    reset(1ull << 30);
    CHECK(nvga_plane_add(&G, 30, 0, TASK_APP, &D1080, 0x30) == NVGA_ST_OK);
    struct nvga_surf_share r = share_req(30, 0, APP_CLIENT, D1080.bytes); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK);
    struct nvga_po_ticket t; int copy = 0;
    /* system memory current: nothing to copy */
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t, &copy) == NVGA_ST_OK && copy == 0);
    /* the GPU wrote it: one copy, in flight; a second page-off, a CPU lock and eviction wait for it */
    r = share_req(30, 0, APP_CLIENT, 0); nvga_dirty(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t, &copy) == NVGA_ST_OK && copy == 1 && nvga_pageoff_inflight(&G, 30, 0));
    int copy2 = 0; struct nvga_po_ticket t2;
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t2, &copy2) == NVGA_ST_BUSY && copy2 == 0);
    CHECK(nvga_cpu_lock(&G, 30, 0, 0) == NVGA_ST_BUSY);
    CHECK(nvga_cpu_pageoff(&G, 30, 0, 0) == NVGA_ST_BUSY);
    const uint32_t off0 = F.copies_off;
    CHECK(nvga_pageoff_copy(&BE, &t) == 0 && F.copies_off == off0 + 1);
    CHECK(nvga_pageoff_end(&G, &t, 0) == NVGA_ST_OK && G.stats.po_unlocked == 1 && !nvga_pageoff_inflight(&G, 30, 0));
    struct nvga_surf_state s = { .surface = 30 }; nvga_state(&G, &s); CHECK(s.valid & NVGA_VALID_SYS);
    /* a GPU write overtakes the copy: not marked current, copied again */
    r = share_req(30, 0, APP_CLIENT, 0); nvga_dirty(&G, TASK_APP, 1, &r);
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t, &copy) == NVGA_ST_OK && copy == 1);
    r = share_req(30, 0, APP_CLIENT, 0); nvga_dirty(&G, TASK_APP, 1, &r);
    CHECK(nvga_pageoff_end(&G, &t, 0) == NVGA_ST_BUSY && G.stats.po_unlocked_raced == 1);
    s = (struct nvga_surf_state){ .surface = 30 }; nvga_state(&G, &s); CHECK(!(s.valid & NVGA_VALID_SYS));
    /* a failed copy is said, nothing marked */
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t, &copy) == NVGA_ST_OK && copy == 1);
    CHECK(nvga_pageoff_end(&G, &t, NVGA_ST_RM) == NVGA_ST_RM);
    /* a removal while the copy runs waits for its end */
    CHECK(nvga_pageoff_begin(&G, 30, 0, &t, &copy) == NVGA_ST_OK && copy == 1);
    const uint32_t frees0 = F.frees;
    nvga_plane_remove(&G, 30, 0);
    s = (struct nvga_surf_state){ .surface = 30 }; nvga_state(&G, &s); CHECK(s.status == NVGA_ST_OK && F.frees == frees0);
    CHECK(nvga_pageoff_end(&G, &t, 0) == NVGA_ST_NO_SURFACE && F.frees == frees0 + 1);
    s = (struct nvga_surf_state){ .surface = 30 }; nvga_state(&G, &s); CHECK(s.status == NVGA_ST_NO_SURFACE);
}

static void test_pitch_rows(void)
{
    struct nvga_backend be = BE; be.copy_rows = f_copy_rows;
    memset(&F, 0, sizeof F); memset(&R, 0, sizeof R); F.t = 1000;
    nvga_init(&G, &be, T, 16, 1ull << 30);
    CHECK(G.pitch_rows == 1);
    /* 200x96 BGRA: IOSurface rows of 832 bytes (64-aligned), the driver's 896 */
    const struct nvga_plane_desc d = { 200, 96, 832, 0x42475241u, 832ull * 96, NVGA_LAYOUT_PITCH, 0, nvga_vram_min(832, 96), 0, 0 };
    CHECK(nvga_plane_add(&G, 20, 0, TASK_APP, &d, 0x8000) == NVGA_ST_OK);
    CHECK(G.pitched_planes == 1);
    struct nvga_surf_state st = { .surface = 20, .plane = 0 };
    nvga_state(&G, &st);
    CHECK(st.status == NVGA_ST_OK && st.pitch_valid == 1 && st.pitch == 896);
    struct nvga_surf_share r = share_req(20, 0, APP_CLIENT, 896ull * 128);   /* the driver's image: 896 x 128 rows */
    nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.size >= 896ull * 96);
    CHECK(R.calls == 1 && R.on == 1 && R.sys_pitch == 832 && R.vram_pitch == 896 && R.row_bytes == 832 && R.rows == 96);
    /* a range of the plane's bytes has no meaning in such video memory */
    r = share_req(20, NVGA_PLANE_RANGED, APP_CLIENT, (0ull << 32) | 4096); nvga_grant(&G, TASK_APP, 1, &r);
    CHECK(r.status == NVGA_ST_UNSUPPORTED);
    /* page-off for eviction converts back (the app's GPU wrote it: only the video memory is current) */
    r = share_req(20, 0, APP_CLIENT, 0); r.block = 0; nvga_dirty(&G, TASK_APP, 1, &r); CHECK(r.status == NVGA_ST_OK);
    CHECK(nvga_cpu_lock(&G, 20, 0, 0) == NVGA_ST_OK && R.calls == 2 && R.on == 0 && R.vram_pitch == 896 && R.rows == 96);
    CHECK(nvga_cpu_unlock(&G, 20, 0) == NVGA_ST_OK);
    /* 128-byte rows stay as they are; and nvgapitch=0 turns it off for later planes */
    const struct nvga_plane_desc e = { 224, 96, 896, 0x42475241u, 896ull * 96, NVGA_LAYOUT_PITCH, 0, nvga_vram_min(896, 96), 0, 0 };
    CHECK(nvga_plane_add(&G, 21, 0, TASK_APP, &e, 0x9000) == NVGA_ST_OK);
    st = (struct nvga_surf_state){ .surface = 21, .plane = 0 }; nvga_state(&G, &st); CHECK(st.pitch == 896 && G.pitched_planes == 1);
    nvga_set_pitch_rows(&G, 0);
    CHECK(nvga_plane_add(&G, 22, 0, TASK_APP, &d, 0xa000) == NVGA_ST_OK);
    st = (struct nvga_surf_state){ .surface = 22, .plane = 0 }; nvga_state(&G, &st); CHECK(st.pitch == 832 && G.pitched_planes == 1);
    /* without copy_rows in the backend it never turns on */
    nvga_init(&G, &BE, T, 16, 1ull << 30); nvga_set_pitch_rows(&G, 1); CHECK(G.pitch_rows == 0);
}

/* 26-dic: the display pipe waited for ever on a queued frame and the Mac froze. A frame that does not reach the display
 * within NVGA_PRESENT_STALL_NS is said and, if the display never got it, dropped: nothing behind it waits for it. */
static void test_present_stall(void)
{
    reset(1ull << 30);
    for (uint32_t s = 1; s <= 3; s++) nvga_plane_add(&G, s, 0, TASK_WS, &D1080, s);
    struct nvga_surf_share r;
    for (uint32_t s = 1; s <= 3; s++) { r = share_req(s, 0, WS_CLIENT, D1080.bytes); nvga_grant(&G, TASK_WS, 1, &r); }

    /* a writer that never reports: the frame waits, the one behind it too */
    struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = 1 }; nvga_hold(&G, TASK_WS, WS_CLIENT, &h);
    CHECK(nvga_present_submit(&G, 0, 1, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && F.flips == 0);
    F.t += NVGA_PRESENT_STALL_NS - 1; nvga_present_tick(&G, 0);
    CHECK(F.flips == 0 && G.heads[0].q[0].surface == 1 && F.stall_logs == 0);
    F.t += 1; nvga_present_tick(&G, 0);
    CHECK(F.stall_logs == 1 && G.stats.present_stalled == 1);
    CHECK(F.flips == 1 && G.heads[0].q[0].surface == 2 && G.heads[0].q[0].state == NVGA_TX_FLIPPED);
    struct nvga_surf_state st = { .surface = 1 }; nvga_state(&G, &st);
    CHECK(st.scanout == 0 && st.holds_open == 1);                  /* out of the queue; the write is still guarded */

    /* a flip the display took and never answered: said once, kept (the display may be reading it) */
    F.t += 2 * NVGA_PRESENT_STALL_NS; nvga_present_tick(&G, 0); nvga_present_tick(&G, 0);
    CHECK(F.stall_logs == 2 && G.heads[0].q[0].state == NVGA_TX_FLIPPED && G.heads[0].q[0].surface == 2);
    nvga_present_vblank(&G, 0);

    /* a CPU write lock never released (its process is gone) */
    CHECK(nvga_present_submit(&G, 0, 3, 0, 1) == NVGA_ST_OK && F.flips == 2);
    CHECK(nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK);
    CHECK(nvga_cpu_lock(&G, 2, 0, 1) == NVGA_ST_OK);
    nvga_present_vblank(&G, 0);
    CHECK(F.flips == 2 && G.heads[0].q[0].state == NVGA_TX_WAITING);
    F.t += NVGA_PRESENT_STALL_NS; nvga_present_tick(&G, 0);
    CHECK(F.flips == 2 && G.heads[0].q[0].state == NVGA_TX_FREE && G.stats.present_stalled == 2);
    CHECK(G.heads[0].on_screen.surface == 3);                       /* the screen keeps what it shows */

    /* a frame that is ready is never dropped for its age */
    CHECK(nvga_cpu_unlock(&G, 2, 0) == NVGA_ST_OK);
    CHECK(nvga_present_submit(&G, 0, 3, 0, 1) == NVGA_ST_OK && nvga_present_submit(&G, 0, 2, 0, 1) == NVGA_ST_OK && F.flips == 3);
    F.t += 2 * NVGA_PRESENT_STALL_NS; nvga_present_vblank(&G, 0);
    CHECK(F.flips == 4 && G.heads[0].q[0].surface == 2 && G.stats.present_stalled == 2);
}

int main(void)
{
    test_vram_min();
    test_grant(); test_export(); test_grant_limit(); test_dirty_and_cpu(); test_stale_sys_never_covers_gpu();
    test_seed_order(); test_holds(); test_evict(); test_cpu_pageoff(); test_present();
    test_present_a5();
    test_hold_wakeups();
    test_compositor();
    test_kernel_access();
    test_pitch_rows();
    test_pageoff_unlocked();
    test_present_stall();
    printf("nvga core: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
