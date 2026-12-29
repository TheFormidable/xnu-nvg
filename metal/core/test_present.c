/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvg_present (NVGMetal package 4) on a CPU Vulkan implementation (lavapipe through the Khronos loader:
 * the test's choice; NVGMetal takes the driver's vkGetInstanceProcAddr). Run by test_pkg_present.sh, with the validation
 * layer and synchronization validation when installed.
 *
 * The kernel side is a double of NVGAccelerator's rules that presentation relies on, and nothing more: a plane has one
 * video memory (here: memory of the test device itself, exported as an opaque fd, which is what the runtime's surface
 * token becomes in NVGMetal), a block name that changes when the plane moves, grants, DIRTY that answers MOVED for an
 * old block, and holds (OPEN, CANCEL, a per-plane limit). It records every request with the command buffer's status at
 * that moment, so the test proves the order: hold and DIRTY before the submission, release after completion. The GPU
 * is never simulated: the writes and reads go through the imported memory on the device. */
#include <errno.h>
#include "nvg_present.h"
#include "nvg_device_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the rules (no device) ---------------------------------------------------------------------------------------- */
enum { A8 = 1, BGRA8 = 80, BGRA8_SRGB = 81, BGR10A2 = 94, RGBA16F = 115, R8 = 10, RG8 = 30, DEPTH32F = 252 };
/* the double's IOSurface: surface and plane in a pointer (the frontal passes the IOSurfaceRef) */
#define OWNER(s, p) ((void *)(uintptr_t)(((uintptr_t)(s) << 8) | (p)))
static struct nvg_texture_desc tdesc(uint32_t fmt, uint32_t w, uint32_t h)
{
    struct nvg_texture_desc t = { NVG_TEX_2D, fmt, w, h, 1, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET,
                                  NVG_STORAGE_SHARED, 0, 0 };
    return t;
}
static struct nvg_surface_plane one_plane(uint32_t id, uint32_t w, uint32_t h, uint32_t row, uint32_t bpe)
{
    struct nvg_surface_plane p = { 0 };
    p.owner = OWNER(id, 0);
    p.surface = id; p.plane = 0; p.planes = 0; p.width = w; p.height = h; p.bytes_per_row = row; p.bytes_per_element = bpe;
    p.element_w = p.element_h = 1; p.offset = 0; p.alloc = (uint64_t)row * h;
    return p;
}
static struct nvg_surface_plane nv12(uint32_t id, uint32_t plane)
{
    /* 128 x 64 '420v' as IOSurface lays it out: luma at 0, chroma after it, rows of 128 bytes */
    struct nvg_surface_plane p = { 0 };
    const uint32_t yw = 128, yh = 64, row = 128;
    p.owner = OWNER(id, plane);
    p.surface = id; p.planes = 2; p.plane = plane; p.alloc = (uint64_t)row * yh + (uint64_t)row * (yh / 2);
    p.element_w = p.element_h = 1;
    if (plane == 0) {
        p.width = yw; p.height = yh; p.bytes_per_row = row; p.bytes_per_element = 1; p.offset = 0;
        p.other_width = yw / 2; p.other_height = yh / 2; p.other_bytes_per_row = row; p.other_bytes_per_element = 2;
        p.other_offset = (uint64_t)row * yh;
    } else {
        p.width = yw / 2; p.height = yh / 2; p.bytes_per_row = row; p.bytes_per_element = 2; p.offset = (uint64_t)row * yh;
        p.other_width = yw; p.other_height = yh; p.other_bytes_per_row = row; p.other_bytes_per_element = 1; p.other_offset = 0;
    }
    return p;
}
static void rules(void)
{
    char why[256];
    struct nvg_texture_desc t = tdesc(BGRA8, 1920, 1080);
    struct nvg_surface_plane p = one_plane(5, 1920, 1080, 7680, 4);
    CHECK(nvg_present_check(&t, &p, why, sizeof why) == 0);
    struct nvg_texture_desc small = tdesc(BGRA8, 800, 600);
    CHECK(nvg_present_check(&small, &p, why, sizeof why) == 0);            /* a texture inside the plane */
    struct nvg_texture_desc big = tdesc(BGRA8, 1921, 1080);
    CHECK(nvg_present_check(&big, &p, why, sizeof why) == -1 && strstr(why, "differs from plane geometry"));
    struct nvg_surface_plane odd = one_plane(5, 1920, 1080, 7690, 4);
    CHECK(nvg_present_check(&t, &odd, why, sizeof why) == -1 && strstr(why, "32-byte aligned"));
    struct nvg_texture_desc f16 = tdesc(RGBA16F, 1920, 1080);
    CHECK(nvg_present_check(&f16, &p, why, sizeof why) == -1 && strstr(why, "pixel size differs"));
    struct nvg_texture_desc depth = tdesc(DEPTH32F, 1920, 1080);
    CHECK(nvg_present_check(&depth, &p, why, sizeof why) == -1 && strstr(why, "cannot be placed"));
    struct nvg_texture_desc vol = tdesc(BGRA8, 1920, 1080); vol.type = NVG_TEX_3D;
    CHECK(nvg_present_check(&vol, &p, why, sizeof why) == -1 && strstr(why, "2D"));
    struct nvg_texture_desc mips = tdesc(BGRA8, 1920, 1080); mips.mip_levels = 2;
    CHECK(nvg_present_check(&mips, &p, why, sizeof why) == -1 && strstr(why, "one mip"));
    struct nvg_texture_desc ml = tdesc(BGRA8, 1920, 1080); ml.storage = 3;
    CHECK(nvg_present_check(&ml, &p, why, sizeof why) == -1 && strstr(why, "memoryless"));
    struct nvg_surface_plane past = p; past.alloc = 7680ull * 1000;
    CHECK(nvg_present_check(&t, &past, why, sizeof why) == -1 && strstr(why, "exceeds grant or allocation bounds"));
    struct nvg_surface_plane noid = p; noid.surface = 0;
    CHECK(nvg_present_check(&t, &noid, why, sizeof why) == -1);
    /* two planes: each texture is exactly its plane, the planes do not overlap */
    struct nvg_texture_desc y = tdesc(R8, 128, 64), c = tdesc(RG8, 64, 32);
    struct nvg_surface_plane p0 = nv12(6, 0), p1 = nv12(6, 1);
    CHECK(nvg_present_check(&y, &p0, why, sizeof why) == 0);
    CHECK(nvg_present_check(&c, &p1, why, sizeof why) == 0);
    /* another texel over exactly the plane's bytes a row, as Metal allows (Unity reads the 420v luma plane as RGBA8 a
     * quarter as wide, K1 14-dic) */
    struct nvg_texture_desc yq = tdesc(BGRA8, 32, 64), cr = tdesc(R8, 64, 32), cr8 = tdesc(R8, 128, 32), yq_short = tdesc(BGRA8, 32, 32);
    CHECK(nvg_present_check(&yq, &p0, why, sizeof why) == 0);
    CHECK(nvg_present_check(&cr8, &p1, why, sizeof why) == 0);                /* the RG8 chroma plane read as R8 */
    CHECK(nvg_present_check(&y, &p1, why, sizeof why) == -1 && strstr(why, "differs from plane geometry"));
    CHECK(nvg_present_check(&cr, &p1, why, sizeof why) == -1 && strstr(why, "pixel size differs"));
    CHECK(nvg_present_check(&yq_short, &p0, why, sizeof why) == -1 && strstr(why, "differs from plane geometry"));
    struct nvg_texture_desc ysmall = tdesc(R8, 64, 64);
    CHECK(nvg_present_check(&ysmall, &p0, why, sizeof why) == -1 && strstr(why, "differs from plane geometry"));
    /* V9: a protected surface (no CPU mapping) gives no plane offsets: NVGA's grant checks the range and overlap */
    struct nvg_surface_plane q0 = p0, q1 = p1;
    q0.offset = q0.other_offset = q1.offset = q1.other_offset = UINT64_MAX;
    CHECK(nvg_present_check(&y, &q0, why, sizeof why) == -1 && strstr(why, "exceeds grant or allocation bounds"));
    q0.no_cpu = q1.no_cpu = 1;
    CHECK(nvg_present_check(&y, &q0, why, sizeof why) == 0);
    CHECK(nvg_present_check(&c, &q1, why, sizeof why) == 0);
    CHECK(nvg_present_check(&cr, &q1, why, sizeof why) == -1 && strstr(why, "pixel size differs"));
    struct nvg_surface_plane over = p1; over.offset = 128ull * 32;
    CHECK(nvg_present_check(&c, &over, why, sizeof why) == -1 && strstr(why, "overlap"));
    struct nvg_surface_plane three = p0; three.planes = 3;
    CHECK(nvg_present_check(&y, &three, why, sizeof why) == -1 && strstr(why, "3 planes"));
    struct nvg_surface_plane idx = p0; idx.plane = 2;
    CHECK(nvg_present_check(&y, &idx, why, sizeof why) == -1);
    /* the formats CoreAnimation and WindowServer put on IOSurfaces (D1): 'BGRA' as BGRA8 and its sRGB twin, 'RGhA' as
     * RGBA16Float, 'l10r' as BGR10A2, 'L008' / '2C08' as R8 / RG8 (the planes of '420v' and '420f' are above) */
    struct nvg_texture_desc srgb = tdesc(BGRA8_SRGB, 1920, 1080);
    CHECK(nvg_present_check(&srgb, &p, why, sizeof why) == 0);
    struct nvg_surface_plane rgha = one_plane(10, 1920, 1080, 15360, 8);
    CHECK(nvg_present_check(&f16, &rgha, why, sizeof why) == 0);
    struct nvg_texture_desc l10r = tdesc(BGR10A2, 1920, 1080);
    CHECK(nvg_present_check(&l10r, &p, why, sizeof why) == 0);
    CHECK(nvg_present_check(&l10r, &rgha, why, sizeof why) == -1 && strstr(why, "pixel size differs"));
    struct nvg_texture_desc r8q = tdesc(R8, 7680, 1080), r8short = tdesc(R8, 4000, 1080);
    CHECK(nvg_present_check(&r8q, &p, why, sizeof why) == 0);                 /* one plane: BGRA8 read as R8 four times as wide */
    CHECK(nvg_present_check(&r8short, &p, why, sizeof why) == -1 && strstr(why, "pixel size differs"));
    struct nvg_surface_plane l008 = one_plane(11, 100, 50, 128, 1), c08 = one_plane(12, 100, 50, 224, 2);
    struct nvg_texture_desc r8 = tdesc(R8, 100, 50), rg8 = tdesc(RG8, 100, 50);
    CHECK(nvg_present_check(&r8, &l008, why, sizeof why) == 0);
    CHECK(nvg_present_check(&rg8, &c08, why, sizeof why) == 0);
    CHECK(nvg_present_check(&rg8, &l008, why, sizeof why) == -1);
}

/* ---- the kernel double -------------------------------------------------------------------------------------------- */
enum { EV_GRANT = 1, EV_STATE, EV_DIRTY, EV_OPEN, EV_CANCEL, EV_REFRESH };
struct event { int kind; uint32_t surface, plane, status; enum nvg_cb_status cb_status; };
struct plane_k {
    uint32_t surface, plane;
    VkDeviceMemory memory;       /* the plane's video memory (the device's own, exported) */
    uint64_t size; uint32_t type;
    uint64_t state_bytes;        /* SURF_STATE's bytes when not the reservation (NVGA 0.6.43 says the IOSurface's) */
    uint64_t reserved;           /* a reservation another grant made before this process (0: none): SURF_STATE says it,
                                  * and a grant of any other size is refused (NVGA does not grow or shrink one) */
    uint32_t block, granted, dirty, holds[8], valid_vram, refuse_grant;   /* refuse_grant: every grant of the plane fails (the CPU route's last rung) */
    uint32_t seed, refreshed;    /* IOSurfaceGetSeed (a CPU write moves it); grants again */
    uint32_t pitch;              /* NVGA 0.6.43 (ABI 1.6): the row pitch of its video memory, 0 = not said (an older kext) */
    uint32_t compositor;         /* WindowServer took it first (NVGA F4): holds from anyone else are refused, 1: COMPOSITOR (ABI 1.3), 2: NOT_OWNER (older) */
};
static struct {
    struct nvg_device *d;
    struct nvg_device *kd;       /* when set, the device the planes' memory is made on (NVGA's VRAM outlives d: B5) */
    struct plane_k planes[24]; unsigned nplanes;
    struct event ev[256]; unsigned nev;
    struct nvg_cb *watch;        /* the command buffer whose status each event records */
    unsigned hold_limit;         /* holds a plane takes (NVGA_MAX_HOLDS; lowered by a test) */
    int fail_cancel;             /* CANCEL answers BUSY */
    uint32_t next_block, next_hold;
    uint32_t refresh_status;     /* what a refresh answers (a test sets a refusal) */
    unsigned closed_fds, logs;
    char last_log[512];          /* the last line logged */
    uint64_t last_grant;         /* the bytes the last grant asked for */
    pthread_mutex_t mu;
} K = { .hold_limit = 8, .mu = PTHREAD_MUTEX_INITIALIZER };

static void note(int kind, uint32_t s, uint32_t p, uint32_t st)
{
    if (K.nev < 256) K.ev[K.nev++] = (struct event){ kind, s, p, st, K.watch ? nvg_cb_status(K.watch) : NVG_CB_NOT_ENQUEUED };
}
static struct plane_k *find(uint32_t s, uint32_t p)
{
    for (unsigned i = 0; i < K.nplanes; i++) if (K.planes[i].surface == s && K.planes[i].plane == p) return &K.planes[i];
    return NULL;
}
/* a surface the double knows (IOSurface's lookup: an unknown one is NVGA_ST_NO_SURFACE) */
static void k_surface(uint32_t s, uint32_t p) { K.planes[K.nplanes++] = (struct plane_k){ .surface = s, .plane = p }; }

static int k_vram_fd(void *ctx, uint32_t s, uint32_t p, uint64_t bytes, uint64_t alloc, uint32_t type, int *fd)
{
    (void)ctx;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(s, p);
    int e = 0;
    K.last_grant = bytes;
    if (!x || !bytes || bytes < alloc || bytes % 4096 || x->refuse_grant) e = 2;   /* the grant covers the image, in pages (NVGA rounds its own reservation) */
    else if (x->reserved && bytes != x->reserved) e = 2;           /* 23rd K1: asked 65536 of a plane reserved at 28672 */
    else {
        struct nvg_device *kd = K.kd ? K.kd : K.d;
        VkDevice dev = nvg_device_vk(kd);
        if (!x->memory) {
            VkExportMemoryAllocateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ex, alloc, type };
            if (kd->vk.AllocateMemory(dev, &ai, NULL, &x->memory)) e = 12;
            else { x->size = alloc; x->type = type; x->block = ++K.next_block; }
        }
        if (!e && (alloc != x->size || type != x->type)) e = 22;
        if (!e) {
            PFN_vkGetMemoryFdKHR get = (PFN_vkGetMemoryFdKHR)nvg_dev_proc(kd, "vkGetMemoryFdKHR");
            VkMemoryGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, x->memory, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
            if (!get || get(dev, &gi, fd)) e = 5;
            else x->granted = 1;
        }
    }
    note(EV_GRANT, s, p, (uint32_t)e);
    pthread_mutex_unlock(&K.mu);
    return e;
}
static void k_close(void *ctx, int fd) { (void)ctx; close(fd); K.closed_fds++; }
static int k_state(void *ctx, struct nvga_surf_state *r)
{
    (void)ctx;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(r->surface, r->plane);
    if (x && x->pitch) { r->pitch = x->pitch; r->pitch_valid = 1; }   /* said before the grant too (0.6.43) */
    if (!x || (!x->memory && !x->reserved)) r->status = NVGA_ST_NO_SURFACE;
    else {
        r->status = NVGA_ST_OK; r->block = x->block; r->grants = x->granted;
        r->holds_open = 0; for (unsigned i = 0; i < 8; i++) if (x->holds[i]) r->holds_open++;
        r->bytes = x->state_bytes ? x->state_bytes : x->reserved ? x->reserved : x->size;
        r->ready = r->holds_open == 0; r->valid = x->valid_vram ? NVGA_VALID_VRAM : (NVGA_VALID_VRAM | NVGA_VALID_SYS);
    }
    note(EV_STATE, r->surface, r->plane, r->status);
    pthread_mutex_unlock(&K.mu);
    return 0;
}
/* the batch call: the same answers; batch_refuse plays an NVGA without it */
static int batch_calls, batch_planes, batch_refuse;
static int k_states(void *ctx, struct nvga_surf_state *s, uint32_t n)
{
    if (batch_refuse) return ENOTSUP;
    batch_calls++; batch_planes += (int)n;
    CHECK(n >= 2 && n <= NVGA_SURF_STATES_MAX);
    for (uint32_t i = 0; i < n; i++) k_state(ctx, &s[i]);
    return 0;
}
static int k_dirty(void *ctx, struct nvga_surf_share *r)
{
    (void)ctx;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(r->surface, r->plane);
    if (r->version != NVGA_SURF_SHARE_VERSION) r->status = NVGA_ST_INVALID;
    else if (!x || !x->memory) r->status = NVGA_ST_NO_SURFACE;
    else if (!x->granted) r->status = NVGA_ST_NOT_OWNER;
    else if (r->block && r->block != x->block) r->status = NVGA_ST_MOVED;
    else { r->status = NVGA_ST_OK; x->dirty++; x->valid_vram = 1; }
    note(EV_DIRTY, r->surface, r->plane, r->status);
    pthread_mutex_unlock(&K.mu);
    return 0;
}
static int k_hold(void *ctx, struct nvga_hold_req *r)
{
    (void)ctx;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(r->surface, r->plane);
    int kind = r->op == NVGA_HOLD_OPEN ? EV_OPEN : EV_CANCEL;
    if (!x || !x->memory) r->status = NVGA_ST_NO_SURFACE;
    else if (!x->granted) r->status = NVGA_ST_NOT_OWNER;
    else if (r->op == NVGA_HOLD_OPEN && x->compositor) r->status = x->compositor == 1 ? NVGA_ST_COMPOSITOR : NVGA_ST_NOT_OWNER;
    else if (r->op == NVGA_HOLD_OPEN) {
        unsigned n = 0, k = 8;
        for (unsigned i = 0; i < 8; i++) { if (x->holds[i]) n++; else if (k == 8) k = i; }
        if (n >= K.hold_limit || k == 8) r->status = NVGA_ST_LIMIT;
        else { x->holds[k] = r->hold = ++K.next_hold; r->status = NVGA_ST_OK; }
    } else if (r->op == NVGA_HOLD_CANCEL && K.fail_cancel) {
        r->status = NVGA_ST_BUSY;
    } else if (r->op == NVGA_HOLD_CANCEL) {
        r->status = NVGA_ST_INVALID;
        for (unsigned i = 0; i < 8; i++) if (r->hold && x->holds[i] == r->hold) { x->holds[i] = 0; r->status = NVGA_ST_OK; }
    } else r->status = NVGA_ST_INVALID;   /* v1 never arms */
    note(kind, r->surface, r->plane, r->status);
    pthread_mutex_unlock(&K.mu);
    return 0;
}
static int k_seed(void *ctx, void *owner, uint32_t *seed)
{
    (void)ctx;
    const uintptr_t o = (uintptr_t)owner;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find((uint32_t)(o >> 8), (uint32_t)(o & 0xff));
    *seed = x ? x->seed : 0;     /* IOSurfaceGetSeed answers for any surface */
    pthread_mutex_unlock(&K.mu);
    return 0;
}
static int k_refresh(void *ctx, uint32_t s, uint32_t p, uint64_t bytes, uint32_t *status, uint32_t *block)
{
    (void)ctx;
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(s, p);
    *block = 0;
    if (!x || !x->memory) *status = NVGA_ST_NO_SURFACE;
    else if (!bytes || bytes > x->size) *status = NVGA_ST_INVALID;
    else if (K.refresh_status) *status = K.refresh_status;
    else { *status = NVGA_ST_OK; *block = x->block; x->refreshed++; }
    note(EV_REFRESH, s, p, *status);
    pthread_mutex_unlock(&K.mu);
    return 0;
}
static void cpu_write(uint32_t s, uint32_t p)   /* IOSurfaceUnlock after a write: the seed moves */
{
    pthread_mutex_lock(&K.mu);
    find(s, p)->seed++;
    pthread_mutex_unlock(&K.mu);
}
static unsigned g_logs_protected;
static void k_log(void *ctx, const char *line)
{
    (void)ctx; K.logs++;
    if (strstr(line, "a protected surface")) g_logs_protected++;
    snprintf(K.last_log, sizeof K.last_log, "%s", line);
    fprintf(stderr, "test_present: log: %s\n", line);
}
static unsigned holds_out(uint32_t s, uint32_t p)
{
    pthread_mutex_lock(&K.mu);
    struct plane_k *x = find(s, p); unsigned n = 0;
    if (x) for (unsigned i = 0; i < 8; i++) if (x->holds[i]) n++;
    pthread_mutex_unlock(&K.mu);
    return n;
}
static unsigned count(int kind, uint32_t s, int cb_status)
{
    unsigned n = 0;
    pthread_mutex_lock(&K.mu);
    for (unsigned i = 0; i < K.nev; i++)
        if (K.ev[i].kind == kind && K.ev[i].surface == s && (cb_status < 0 || (int)K.ev[i].cb_status == cb_status)) n++;
    pthread_mutex_unlock(&K.mu);
    return n;
}

/* ---- the device tests --------------------------------------------------------------------------------------------- */
static void use_image(struct nvg_cmd *c, struct nvg_texture *t, uint64_t access, uint32_t layout)
{
    struct nvg_hz_use u = { t->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, access, layout };
    CHECK(nvg_cmd_point(c, &u, 1) == 0);
}
static void use_buffer(struct nvg_cmd *c, struct nvg_buffer *b, uint64_t access)
{
    struct nvg_hz_use u = { b->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, access, 0 };
    CHECK(nvg_cmd_point(c, &u, 1) == 0);
}
/* commit the way the frontal does (hook first), wait */
static int surf_uses, surf_unuses;
static void k_use(void *ctx, void *owner) { (void)ctx; (void)owner; __atomic_add_fetch(&surf_uses, 1, __ATOMIC_SEQ_CST); }
static void k_unuse(void *ctx, void *owner) { (void)ctx; (void)owner; __atomic_add_fetch(&surf_unuses, 1, __ATOMIC_SEQ_CST); }
static int submit(struct nvg_cmd *c, int *held)
{
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    K.watch = cb;
    const uint64_t before = nvg_present_stats(K.d).holds_opened;
    CHECK(nvg_cmd_commit_hooks(c) == 0);   /* what the frontal's -commit does: presentation's hook runs here */
    *held = (int)(nvg_present_stats(K.d).holds_opened - before);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    int st = nvg_cb_status(cb);
    /* the waiters are woken before the completion handlers run: wait until every opened hold was released */
    for (int i = 0; i < 2000; i++) {
        struct nvg_present_stats x = nvg_present_stats(K.d);
        if (x.holds_released + x.release_refused >= x.holds_opened) break;
        struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL);
    }
    K.watch = NULL;
    nvg_cb_release(cb);
    return st;
}
static void wait_released(uint32_t s, uint32_t p)
{
    for (int i = 0; i < 2000 && holds_out(s, p); i++) { struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }
}

static void device_tests(struct nvg_device *d, struct nvg_cq *q)
{
    char why[256];
    K.d = d;
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(d, "vkCmdClearColorImage");
    PFN_vkCmdCopyImageToBuffer to_buffer = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    PFN_vkMapMemory map = (PFN_vkMapMemory)nvg_dev_proc(d, "vkMapMemory");
    PFN_vkUnmapMemory unmap = (PFN_vkUnmapMemory)nvg_dev_proc(d, "vkUnmapMemory");

    /* without NVGAccelerator there is no IOSurface texture */
    struct nvg_texture_desc t64 = tdesc(BGRA8, 64, 32);
    struct nvg_surface_plane s7 = one_plane(7, 64, 32, 256, 4), s8 = one_plane(8, 64, 32, 256, 4), s9 = one_plane(9, 64, 32, 256, 4);
    struct nvg_surface_texture *a = NULL, *b = NULL, *x = NULL;
    CHECK(nvg_present_texture_create(d, &t64, &s7, &a, why, sizeof why) == -1 && strstr(why, "NVGAccelerator") && !a);
    struct nvg_present_kernel k = { NULL, k_vram_fd, k_close, k_state, k_dirty, k_hold, k_seed, k_refresh, k_log, 0, NULL, NULL, NULL, NULL, k_states, k_use, k_unuse };
    k.reader_timeout_ns = 2000000;
    CHECK(nvg_present_attach(d, &k) == 0);
    CHECK(nvg_present_attach(d, &k) == 0);                     /* the same functions again: fine */
    struct nvg_present_kernel other = k; other.hold = NULL;
    CHECK(nvg_present_attach(d, &other) == -1);
    other = k; other.refresh = NULL;
    CHECK(nvg_present_attach(d, &other) == -1);                /* no way to bring CPU writes up: refused */
    k_surface(7, 0); k_surface(8, 0);

    /* the formats of CoreAnimation's drawables and WindowServer's buffers import as the very image the textures package
     * makes (sRGB format list, usage), and NVGA's grant covers it */
    {
        const struct { uint32_t fmt, bpe, usage; } f[] = {
            { BGRA8_SRGB, 4, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET },
            { BGRA8, 4, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET | NVG_TEX_USAGE_PIXEL_FORMAT_VIEW },
            { BGR10A2, 4, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET },
            { RGBA16F, 8, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_WRITE | NVG_TEX_USAGE_RENDER_TARGET },
        };
        for (uint32_t i = 0; i < sizeof f / sizeof f[0]; i++) {
            const uint32_t id = 30 + i;
            k_surface(id, 0);
            struct nvg_texture_desc fd = tdesc(f[i].fmt, 64, 32); fd.usage = f[i].usage;
            struct nvg_surface_plane fp = one_plane(id, 64, 32, 64 * f[i].bpe, f[i].bpe);
            struct nvg_surface_texture *ft = NULL;
            int fr = nvg_present_texture_create(d, &fd, &fp, &ft, why, sizeof why);
            if (fr) fprintf(stderr, "  format %u: %s\n", f[i].fmt, why);
            CHECK(fr == 0 && ft && ft->tex);
            if (ft) nvg_present_texture_destroy(d, ft);
        }
        /* a row the driver lays out longer than the surface's (lavapipe: rows of 64 bytes, so 40 texels take 192, the
         * surface has 160): refused before anything reaches the kernel, with both numbers (NVG-ACC's ask for D1) */
        k_surface(40, 0);
        struct nvg_texture_desc nd = tdesc(BGRA8, 40, 16);
        struct nvg_surface_plane np = one_plane(40, 40, 16, 160, 4);
        struct nvg_surface_texture *nt = NULL;
        const uint64_t refused = nvg_present_stats(d).import_refused;
        /* the exact import is refused before anything reaches the kernel (and with no CPU side here, so is the texture) */
        int nr = nvg_present_texture_create(d, &nd, &np, &nt, why, sizeof why);
        CHECK(nr != 0 && !nt && strstr(why, "rows of 192") && strstr(why, "160 bytes a row"));
        CHECK(count(EV_GRANT, 40, -1) == 0);
        CHECK(nvg_present_stats(d).import_refused == refused);   /* the exact import never reached the kernel */
        /* a surface with the pitch the driver uses: the exact import */
        k_surface(43, 0);
        struct nvg_surface_plane wp = one_plane(43, 40, 16, 192, 4);
        nr = nvg_present_texture_create(d, &nd, &wp, &nt, why, sizeof why);
        CHECK(nr == 0 && nt);
        if (nt) nvg_present_texture_destroy(d, nt);
        nt = NULL;
        /* NVGA 0.6.43: a surface of the same 160-byte rows whose video memory NVGA gives the driver's rows (192 here, as
         * lavapipe lays them out): the exact import, at that pitch; and no buffer over it (a buffer
         * would read the driver's rows as the surface's) */
        k_surface(44, 0);
        find(44, 0)->pitch = 192;
        struct nvg_surface_plane vp = one_plane(44, 40, 16, 160, 4);
        nr = nvg_present_texture_create(d, &nd, &vp, &nt, why, sizeof why);
        if (nr) fprintf(stderr, "  pitched video memory: %s\n", why);
        CHECK(nr == 0 && nt && nt->tex && !nt->cpu && nt->bytes == 192u * 16);
        CHECK(count(EV_GRANT, 44, -1) == 1);
        if (nt) nvg_present_texture_destroy(d, nt);
        nt = NULL;
        CHECK(nvg_present_buffer_create(d, &vp, NULL, &nt, why, sizeof why) == -1 && !nt && strstr(why, "rows of 192"));
        CHECK(count(EV_GRANT, 44, -1) == 1);   /* refused before the kernel */
        /* K1 17-dic: a pitched plane another grant reserved (pitch x height, 64 KiB) while SURF_STATE says the
         * IOSurface's bytes (15x888: 57344 against 113664): the import at the reservation, not a refusal */
        k_surface(45, 0);
        find(45, 0)->pitch = 192; find(45, 0)->reserved = 65536; find(45, 0)->state_bytes = 160u * 16;
        struct nvg_surface_plane rp = one_plane(45, 40, 16, 160, 4);
        nr = nvg_present_texture_create(d, &nd, &rp, &nt, why, sizeof why);
        if (nr) fprintf(stderr, "  pitched reserved: %s\n", why);
        CHECK(nr == 0 && nt && nt->tex && !nt->cpu);
        if (nt) nvg_present_texture_destroy(d, nt);
        nt = NULL;
        /* K1 17-dic: rows that are not 32-byte aligned (144 here; RGBA16Float 38x32 has 304) on video memory of the
         * driver's rows (192): the rules hold for the video memory's rows, the exact import */
        k_surface(46, 0);
        find(46, 0)->pitch = 192;
        struct nvg_surface_plane up = one_plane(46, 36, 16, 144, 4);
        struct nvg_texture_desc ud = tdesc(BGRA8, 36, 16);
        CHECK(nvg_present_check(&ud, &up, why, sizeof why) == -1);
        nr = nvg_present_texture_create(d, &ud, &up, &nt, why, sizeof why);
        if (nr) fprintf(stderr, "  unaligned pitched: %s\n", why);
        CHECK(nr == 0 && nt && nt->tex && !nt->cpu && nt->bytes == 192u * 16);
        if (nt) nvg_present_texture_destroy(d, nt);
        nt = NULL;
    }

    /* a plane the kernel does not know: the descriptor is refused, the texture with it */
    CHECK(nvg_present_texture_create(d, &t64, &s9, &x, why, sizeof why) == -1 && strstr(why, "no descriptor") && !x);

    /* import: the texture is the plane's video memory */
    int r = nvg_present_texture_create(d, &t64, &s7, &a, why, sizeof why);
    if (r) fprintf(stderr, "  create: %s\n", why);
    CHECK(r == 0 && a && a->tex && a->memory && a->surface == 7 && a->block == find(7, 0)->block && a->bytes == 256u * 32);
    CHECK(K.last_grant == 8192);   /* the image's size (8192), page-rounded, asked of NVGA */
    r = nvg_present_texture_create(d, &t64, &s8, &b, why, sizeof why);
    CHECK(r == 0 && b);
    if (!a || !b) return;
    /* imports: 2 here, 4 formats, the pitch-192 surface, the reserved pitched one, the unaligned one; refused: surface 9 */
    CHECK(nvg_present_stats(d).textures == 2 && nvg_present_stats(d).imports == 2 + 8 && nvg_present_stats(d).import_refused == 1);

    /* a plane another grant already reserved larger than the image needs (23rd K1: WindowServer's planes, 28672 for an
     * alloc of 26624): the grant asks exactly that reservation, which NVGA accepts; anything else it refuses */
    {
        k_surface(64, 0);
        find(64, 0)->reserved = 28672;
        struct nvg_surface_plane rp = one_plane(64, 64, 32, 256, 4);
        struct nvg_surface_texture *rt = NULL;
        r = nvg_present_texture_create(d, &t64, &rp, &rt, why, sizeof why);
        if (r) fprintf(stderr, "  reserved: %s\n", why);
        CHECK(r == 0 && rt && K.last_grant == 28672);   /* not the image's 8192 */
        if (rt) nvg_present_texture_destroy(d, rt);
    }

    /* a plane another grant already reserved larger than the image needs (23rd K1: WindowServer's planes, 28672 for an
     * alloc of 26624): the grant asks exactly that reservation, which NVGA accepts; anything else it refuses */
    {
        k_surface(64, 0);
        find(64, 0)->reserved = 28672;
        struct nvg_surface_plane rp = one_plane(64, 64, 32, 256, 4);
        struct nvg_surface_texture *rt = NULL;
        r = nvg_present_texture_create(d, &t64, &rp, &rt, why, sizeof why);
        if (r) fprintf(stderr, "  reserved: %s\n", why);
        CHECK(r == 0 && rt && K.last_grant == 28672);   /* not the image's 8192 */
        if (rt) nvg_present_texture_destroy(d, rt);
    }

    /* 1. the GPU writes the IOSurface texture: the bytes land in the plane's own memory (zero copy), the hold is opened
     *    and DIRTY sent before the submission, and released once the command buffer completed. Surface 8 is not used:
     *    no hold for it. */
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    VkClearColorValue red = { .float32 = { 1.0f, 0.0f, 0.0f, 1.0f } };   /* BGRA8 bytes 00 00 ff ff */
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    clear(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    int held = -1;
    CHECK(submit(c, &held) == NVG_CB_COMPLETED);
    /* every IOSurface the command buffer named was in use, and is free once its handlers ran */
    for (int w = 0; w < 2000 && __atomic_load_n(&surf_unuses, __ATOMIC_SEQ_CST) != surf_uses; w++) { struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }
    CHECK(surf_uses > 0 && __atomic_load_n(&surf_unuses, __ATOMIC_SEQ_CST) == surf_uses);
    CHECK(held == 1);
    wait_released(7, 0);
    CHECK(count(EV_OPEN, 7, NVG_CB_NOT_ENQUEUED) == 1);       /* opened while the command buffer was not yet submitted */
    CHECK(count(EV_DIRTY, 7, NVG_CB_NOT_ENQUEUED) == 1);
    CHECK(count(EV_CANCEL, 7, NVG_CB_COMPLETED) == 1);         /* released once the GPU was done */
    CHECK(count(EV_OPEN, 8, -1) == 0 && count(EV_DIRTY, 8, -1) == 0);
    CHECK(holds_out(7, 0) == 0 && find(7, 0)->dirty == 1);
    CHECK(count(EV_REFRESH, 7, -1) == 0);                       /* the seed did not move: no grant again */
    {
        void *m = NULL;
        CHECK(map(nvg_device_vk(d), find(7, 0)->memory, 0, VK_WHOLE_SIZE, 0, &m) == 0 && m);
        int ok = 1;
        for (uint32_t y = 0; m && y < 32; y++)
            for (uint32_t i = 0; i < 64; i++) {
                const uint8_t *px = (const uint8_t *)m + y * 256u + i * 4u;
                if (px[0] != 0 || px[1] != 0 || px[2] != 0xff || px[3] != 0xff) ok = 0;
            }
        CHECK(ok);
        /* 2. the other way: what the plane holds (a CPU write after a page-on, in NVGA) is what the GPU reads */
        for (uint32_t y = 0; m && y < 32; y++)
            for (uint32_t i = 0; i < 256; i++) ((uint8_t *)m)[y * 256u + i] = (uint8_t)(y * 7 + i);
        if (m) unmap(nvg_device_vk(d), find(7, 0)->memory);
        cpu_write(7, 0);
    }
    struct nvg_buffer *out = NULL;
    CHECK(nvg_buffer_create(d, 256u * 32, NVG_STORAGE_SHARED, &out) == 0 && out);
    c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    use_buffer(c, out, NVG_ACCESS_TRANSFER_WRITE);
    VkBufferImageCopy region = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { 64, 32, 1 } };
    to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->buffer, 1, &region);
    CHECK(submit(c, &held) == NVG_CB_COMPLETED);
    wait_released(7, 0);
    {
        int ok = 1;
        for (uint32_t y = 0; y < 32; y++)
            for (uint32_t i = 0; i < 256; i++) if (((uint8_t *)out->contents)[y * 256u + i] != (uint8_t)(y * 7 + i)) ok = 0;
        CHECK(ok);
    }
    /* a command buffer that only reads the surface holds nothing and marks nothing dirty; the CPU wrote it, so it was
     * granted again (NVGA uploads the CPU's writes) before the submission, once */
    CHECK(held == 0 && count(EV_OPEN, 7, -1) == 1 && count(EV_DIRTY, 7, -1) == 1 && count(EV_CANCEL, 7, -1) == 1);
    CHECK(count(EV_REFRESH, 7, NVG_CB_NOT_ENQUEUED) == 1 && find(7, 0)->refreshed == 1 && nvg_present_stats(d).refreshed == 1);
    CHECK(a->seed == find(7, 0)->seed);
    /* again without a CPU write: no grant */
    c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    use_buffer(c, out, NVG_ACCESS_TRANSFER_WRITE);
    to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->buffer, 1, &region);
    CHECK(submit(c, &held) == NVG_CB_COMPLETED && held == 0 && count(EV_REFRESH, 7, -1) == 1);

    /* 3. NVGA moved the plane: reject the command before submission and unwind holds. */
    find(7, 0)->block = ++K.next_block;
    c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    clear(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    CHECK(nvg_cmd_commit_hooks(c) == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "VRAM moved"));
    nvg_cmd_release(c);
    CHECK(a->stale == 1 && nvg_present_stats(d).moved == 1 && holds_out(7, 0) == 0);
    c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    CHECK(nvg_cmd_commit_hooks(c) == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "stale import"));
    nvg_cmd_release(c);

    /* 4. the kernel refuses a hold (its per-plane limit): counted and logged once, and the command buffer is refused
     *    before submission with the reason (a write nobody holds could be read half drawn) */
    K.hold_limit = 0;
    const unsigned logs = K.logs;
    c = nvg_cmd_create(d, q);
    use_image(c, b->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    clear(nvg_cb_vk(nvg_cmd_cb(c)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    CHECK(nvg_cmd_commit_hooks(c) == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "write hold refused"));
    nvg_cmd_release(c);
    CHECK(nvg_present_stats(d).holds_refused == 1 && nvg_present_stats(d).last_status == NVGA_ST_LIMIT && K.logs == logs + 1);
    CHECK(holds_out(8, 0) == 0);
    K.hold_limit = 8;

    /* 4b. NVGA F4: the plane is WindowServer's. ABI 1.3 answers COMPOSITOR, an older NVGA NOT_OWNER: each counted apart
     *     (not a refused hold), logged once per kind; another process's write to it is refused before submission, and
     *     no hold is left to release */
    for (uint32_t kind = 1; kind <= 2; kind++) {
        find(8, 0)->compositor = kind;
        const unsigned logs2 = K.logs;
        for (int k = 0; k < 2; k++) {
            c = nvg_cmd_create(d, q);
            use_image(c, b->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
            clear(nvg_cb_vk(nvg_cmd_cb(c)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
            CHECK(nvg_cmd_commit_hooks(c) == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "write hold refused"));
            nvg_cmd_release(c);
        }
        CHECK(nvg_present_stats(d).holds_compositor == 2 && nvg_present_stats(d).holds_not_owner == (kind == 2 ? 2u : 0u));
        CHECK(nvg_present_stats(d).holds_refused == 1 && K.logs == logs2 + 1 && holds_out(8, 0) == 0);
        CHECK(nvg_present_stats(d).last_status == (kind == 1 ? NVGA_ST_COMPOSITOR : NVGA_ST_NOT_OWNER));
    }
    find(8, 0)->compositor = 0;

    /* 5. a command buffer with no IOSurface texture asks the kernel nothing, even after a CPU write of a surface */
    cpu_write(8, 0);
    const unsigned events = K.nev;
    c = nvg_cmd_create(d, q);
    use_buffer(c, out, NVG_ACCESS_TRANSFER_WRITE);
    CHECK(submit(c, &held) == NVG_CB_COMPLETED && held == 0 && K.nev == events);

    /* 6. two command buffers in flight on the same plane: two holds, both released */
    struct nvg_cmd *c1 = nvg_cmd_create(d, q), *c2 = nvg_cmd_create(d, q);
    use_image(c1, b->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    clear(nvg_cb_vk(nvg_cmd_cb(c1)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    use_image(c2, b->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    clear(nvg_cb_vk(nvg_cmd_cb(c2)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    struct nvg_cb *cb1 = nvg_cmd_cb(c1), *cb2 = nvg_cmd_cb(c2);
    nvg_cb_retain(cb1); nvg_cb_retain(cb2);
    CHECK(nvg_present_commit(c1, why, sizeof why) == 1 && nvg_present_commit(c2, why, sizeof why) == 1);
    CHECK(count(EV_REFRESH, 8, -1) == 1);                       /* surface 8's CPU write, granted again by c1 only */
    CHECK(holds_out(8, 0) == 2);
    CHECK(nvg_cb_commit(cb1) == 0 && nvg_cb_commit(cb2) == 0);
    nvg_cmd_release(c1); nvg_cmd_release(c2);
    nvg_cb_wait_completed(cb2);
    wait_released(8, 0);
    CHECK(holds_out(8, 0) == 0 && nvg_cb_status(cb1) == NVG_CB_COMPLETED);
    nvg_cb_release(cb1); nvg_cb_release(cb2);

    /* 7. NVGA refuses to bring a CPU write up (no video memory left): the command buffer fails with the reason, opens no
     *    hold and is not run; the texture keeps its old seed, so the next commit asks again */
    cpu_write(8, 0);
    K.refresh_status = NVGA_ST_NO_VRAM;
    const uint64_t opened = nvg_present_stats(d).holds_opened;
    c = nvg_cmd_create(d, q);
    use_image(c, b->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    clear(nvg_cb_vk(nvg_cmd_cb(c)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
    const int hr = nvg_cmd_commit_hooks(c);
    if (nvg_cmd_error(c)) fprintf(stderr, "  refused: %s\n", nvg_cmd_error_text(c));
    CHECK(hr == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "old pixels") &&
          strstr(nvg_cmd_error_text(c), "0x80000006"));
    CHECK(nvg_present_stats(d).holds_opened == opened && nvg_present_stats(d).refresh_refused == 1 && b->seed != find(8, 0)->seed);
    nvg_cmd_release(c);
    K.refresh_status = 0;
    c = nvg_cmd_create(d, q);
    use_image(c, b->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    use_buffer(c, out, NVG_ACCESS_TRANSFER_WRITE);
    to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), b->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->buffer, 1, &region);
    CHECK(submit(c, &held) == NVG_CB_COMPLETED && b->seed == find(8, 0)->seed && find(8, 0)->refreshed == 2);

    /* two planes read together are asked in one call; a foreign write out on one is still waited for; an NVGA without
     * the batch call is asked one plane at a time */
    k_surface(50, 0); k_surface(51, 0);
    struct nvg_surface_plane p50 = one_plane(50, 64, 32, 256, 4), p51 = one_plane(51, 64, 32, 256, 4);
    struct nvg_surface_texture *s50 = NULL, *s51 = NULL;
    CHECK(nvg_present_texture_create(d, &t64, &p50, &s50, why, sizeof why) == 0 && s50);
    CHECK(nvg_present_texture_create(d, &t64, &p51, &s51, why, sizeof why) == 0 && s51);
    for (int refuse = 0; refuse < 2; refuse++) {
        batch_refuse = refuse; batch_calls = batch_planes = 0;
        const uint64_t waits = nvg_present_stats(d).reader_waits, outs = nvg_present_stats(d).reader_timeouts;
        find(51, 0)->holds[0] = 999;
        c = nvg_cmd_create(d, q);
        use_image(c, s50->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        use_image(c, s51->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        CHECK(submit(c, &held) == NVG_CB_COMPLETED);
        find(51, 0)->holds[0] = 0;
        CHECK(nvg_present_stats(d).reader_waits == waits + 1 && nvg_present_stats(d).reader_timeouts == outs + 1);
        CHECK(refuse ? batch_calls == 0 : batch_calls == 1 && batch_planes == 2);
        c = nvg_cmd_create(d, q);   /* ready again: the stuck mark goes */
        use_image(c, s50->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        use_image(c, s51->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        CHECK(submit(c, &held) == NVG_CB_COMPLETED);
    }
    batch_refuse = 0;
    nvg_present_texture_destroy(d, s50);
    nvg_present_texture_destroy(d, s51);

    struct nvg_present_stats st = nvg_present_stats(d);
    CHECK(st.holds_opened == st.holds_released && st.release_refused == 0 && st.dirty_refused == 0);
    printf("test_present: holds opened %llu released %llu refused %llu, dirty %llu, moved %llu\n",
           (unsigned long long)st.holds_opened, (unsigned long long)st.holds_released, (unsigned long long)st.holds_refused,
           (unsigned long long)st.dirty, (unsigned long long)st.moved);

    nvg_buffer_destroy(d, out);
    nvg_present_texture_destroy(d, a);
    nvg_present_texture_destroy(d, b);
    nvg_device_collect(d);
    CHECK(nvg_present_stats(d).textures == 0);
    /* a texture the frontal never destroyed goes with the device */
    r = nvg_present_texture_create(d, &t64, &s8, &x, why, sizeof why);
    CHECK(r == 0 && x);
}

static void free_planes(struct nvg_device *d)
{
    for (unsigned i = 0; i < K.nplanes; i++)
        if (K.planes[i].memory) d->vk.FreeMemory(nvg_device_vk(d), K.planes[i].memory, NULL);
}

/* -newBufferWithIOSurface: (SkyLight, F4): a buffer on the plane's video memory, by the same grant, with the same holds */
static void buffer_tests(struct nvg_device *d, struct nvg_cq *q)
{
    char why[320];
    PFN_vkCmdFillBuffer fill = (PFN_vkCmdFillBuffer)nvg_dev_proc(d, "vkCmdFillBuffer");
    PFN_vkCmdCopyBuffer copy = (PFN_vkCmdCopyBuffer)nvg_dev_proc(d, "vkCmdCopyBuffer");
    PFN_vkMapMemory map = (PFN_vkMapMemory)nvg_dev_proc(d, "vkMapMemory");
    PFN_vkUnmapMemory unmap = (PFN_vkUnmapMemory)nvg_dev_proc(d, "vkUnmapMemory");
    const struct nvg_present_stats s0 = nvg_present_stats(d);
    static uint8_t cpu[16384];   /* stands for IOSurfaceGetBaseAddress */

    /* a surface of two planes: refused, nothing asked of the kernel */
    k_surface(61, 0); k_surface(61, 1);
    struct nvg_surface_plane two = nv12(61, 0);
    struct nvg_surface_texture *x = NULL;
    CHECK(nvg_present_buffer_create(d, &two, cpu, &x, why, sizeof why) == -1 && !x && strstr(why, "2 planes"));
    CHECK(count(EV_GRANT, 61, -1) == 0);
    /* a surface the kernel does not know: no descriptor */
    struct nvg_surface_plane unknown = one_plane(63, 4096, 4, 4096, 1);
    CHECK(nvg_present_buffer_create(d, &unknown, cpu, &x, why, sizeof why) == -1 && !x && strstr(why, "no descriptor"));

    /* a buffer surface of 4 rows of 4096 bytes: the buffer is those 16384 bytes, granted in pages */
    k_surface(60, 0);
    struct nvg_surface_plane bp = one_plane(60, 4096, 4, 4096, 1);
    struct nvg_surface_texture *sb = NULL;
    int r = nvg_present_buffer_create(d, &bp, cpu, &sb, why, sizeof why);
    if (r) fprintf(stderr, "  buffer: %s\n", why);
    CHECK(r == 0 && sb && sb->buf && !sb->tex && sb->memory && sb->surface == 60 && sb->plane == 0);
    if (!sb) return;
    struct nvg_buffer *b = sb->buf;
    CHECK(b->length == 16384 && b->contents == cpu && b->address && b->storage == NVG_STORAGE_SHARED && b->foreign);
    CHECK(sb->block == find(60, 0)->block && K.last_grant == 16384);
    struct nvg_present_stats s1 = nvg_present_stats(d);
    CHECK(s1.buffers == s0.buffers + 1 && s1.textures == s0.textures + 1 && s1.imports == s0.imports + 1);

    /* 1. the GPU writes the buffer: hold opened and DIRTY before the submission, released after; the bytes are the
     *    plane's own memory */
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    use_buffer(c, b, NVG_ACCESS_TRANSFER_WRITE);
    fill(nvg_cb_vk(nvg_cmd_cb(c)), b->buffer, 0, VK_WHOLE_SIZE, 0xa5a5a5a5u);
    int held = -1;
    CHECK(submit(c, &held) == NVG_CB_COMPLETED);
    CHECK(held == 1);
    wait_released(60, 0);
    CHECK(count(EV_OPEN, 60, NVG_CB_NOT_ENQUEUED) == 1 && count(EV_DIRTY, 60, NVG_CB_NOT_ENQUEUED) == 1);
    CHECK(count(EV_CANCEL, 60, NVG_CB_COMPLETED) == 1);
    CHECK(holds_out(60, 0) == 0 && find(60, 0)->dirty == 1);
    {
        void *m = NULL;
        CHECK(map(nvg_device_vk(d), find(60, 0)->memory, 0, VK_WHOLE_SIZE, 0, &m) == 0 && m);
        int ok = 1;
        for (uint32_t i = 0; m && i < 16384; i++) if (((const uint8_t *)m)[i] != 0xa5) { ok = 0; break; }
        CHECK(m && ok);
        if (m) unmap(nvg_device_vk(d), find(60, 0)->memory);
    }

    /* 2. the CPU wrote the surface (seed moved), then a command buffer only reads the buffer: granted again first, no
     *    hold (nothing written) */
    struct nvg_buffer *dst = NULL;
    CHECK(nvg_buffer_create(d, 16384, NVG_STORAGE_SHARED, &dst) == 0 && dst);
    cpu_write(60, 0);
    c = nvg_cmd_create(d, q);
    use_buffer(c, b, NVG_ACCESS_TRANSFER_READ);
    if (dst) use_buffer(c, dst, NVG_ACCESS_TRANSFER_WRITE);
    VkBufferCopy region = { 0, 0, 16384 };
    if (dst) copy(nvg_cb_vk(nvg_cmd_cb(c)), b->buffer, dst->buffer, 1, &region);
    held = -1;
    CHECK(submit(c, &held) == NVG_CB_COMPLETED);
    CHECK(held == 0 && count(EV_REFRESH, 60, -1) == 1 && count(EV_OPEN, 60, -1) == 1);
    if (dst) {
        int ok = 1;
        for (uint32_t i = 0; i < 16384; i++) if (((const uint8_t *)dst->contents)[i] != 0xa5) { ok = 0; break; }
        CHECK(ok);   /* the GPU read the plane's memory */
        nvg_buffer_destroy(d, dst);
    }

    /* 3. the frontal's way out (NVGMTLBuffer destroys the buffer itself): forget, then the owner's destroy */
    nvg_present_buffer_forget(d, sb);
    nvg_buffer_destroy(d, b);
    CHECK(nvg_present_stats(d).buffers == s0.buffers && nvg_present_stats(d).textures == s0.textures);

    /* 4. again on the same plane, gone with nvg_present_texture_destroy */
    r = nvg_present_buffer_create(d, &bp, cpu, &sb, why, sizeof why);
    CHECK(r == 0 && sb && sb->buf);
    if (sb) nvg_present_texture_destroy(d, sb);
    CHECK(nvg_present_stats(d).buffers == s0.buffers);
}

/* ---- route P3: a private image the CPU keeps in step with the plane (no NVGA at all) --------------------------------- */
/* the IOSurface's CPU side: memory per plane, a seed that a write lock moves, and the locks counted */
static struct cpu_plane { uint32_t surface; uint8_t *mem; size_t size; uint32_t seed; int open_r, open_w, fail_r, fail_w; } CP[256];
static unsigned ncp, cp_retained, cp_released, cp_locks_r, cp_locks_w;
static struct cpu_plane *cpf(void *owner) { const uint32_t id = (uint32_t)((uintptr_t)owner >> 8); for (unsigned i = 0; i < ncp; i++) if (CP[i].surface == id) return &CP[i]; return NULL; }
static struct cpu_plane *cp_add(uint32_t id, size_t size)
{
    CP[ncp] = (struct cpu_plane){ .surface = id, .mem = calloc(1, size), .size = size, .seed = 1 };
    return &CP[ncp++];
}
static int c_seed(void *ctx, void *owner, uint32_t *seed) { (void)ctx; struct cpu_plane *x = cpf(owner); if (!x) return 22; *seed = x->seed; return 0; }
static int c_begin(void *ctx, void *owner, uint32_t plane, int write, void **base)
{
    (void)ctx;
    struct cpu_plane *x = cpf(owner);
    if (!x || (write ? x->fail_w : x->fail_r)) return 35;
    pthread_mutex_lock(&K.mu);                  /* IOSurfaceLock pages the plane off: the system copy is valid again */
    struct plane_k *pk = find(x->surface, plane);
    if (pk) pk->valid_vram = 0;
    pthread_mutex_unlock(&K.mu);
    if (write) { x->open_w++; cp_locks_w++; } else { x->open_r++; cp_locks_r++; }
    *base = x->mem;
    return 0;
}
static int c_end(void *ctx, void *owner, uint32_t plane, int write, uint32_t *seed)
{
    (void)ctx; (void)plane;
    struct cpu_plane *x = cpf(owner);
    if (!x) return 22;
    if (write) { x->open_w--; x->seed++; } else x->open_r--;
    *seed = x->seed;
    return 0;
}
static void c_retain(void *ctx, void *owner) { (void)ctx; (void)owner; cp_retained++; }
static void c_release(void *ctx, void *owner) { (void)ctx; (void)owner; cp_released++; }
static void cp_write(struct cpu_plane *x, size_t off, uint8_t v) { x->mem[off] = v; x->seed++; }
static void cp_write_noseed(struct cpu_plane *x, size_t off, uint8_t v) { x->mem[off] = v; }   /* a GPU write paged off: the seed stays */
/* commit like the frontal, wait for the completion handlers' copy out too (the waiters wake before them) */
static int submit3(struct nvg_device *d, struct nvg_cmd *c, uint64_t outs_after)
{
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    const int hr = nvg_cmd_commit_hooks(c);
    int st = -1;
    if (!hr) {
        CHECK(nvg_cb_commit(cb) == 0);
        nvg_cmd_release(c);
        nvg_cb_wait_completed(cb);
        st = nvg_cb_status(cb);
        for (int i = 0; i < 2000; i++) {
            struct nvg_present_stats x = nvg_present_stats(d);
            if (x.cpu_outs + x.cpu_out_failed >= outs_after) break;
            struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL);
        }
    } else nvg_cmd_release(c);
    nvg_cb_release(cb);
    /* the staging buffers of the copies are recycled by the next ones: syncval 1.3.275 does not follow the host waits
     * on the timeline that made it safe, so the device is waited for in its own terms */
    d->vk.DeviceWaitIdle(d->dev);
    return hr ? -1 : st;
}
static int read_all(struct nvg_device *d, struct nvg_cq *q, struct nvg_surface_texture *st, uint32_t w, uint32_t h, uint8_t *out,
                    uint64_t outs_after)
{
    PFN_vkCmdCopyImageToBuffer to_buffer = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");
    struct nvg_buffer *dst = NULL;
    if (nvg_buffer_create(d, (uint64_t)w * h * 4, NVG_STORAGE_SHARED, &dst) || !dst) return -2;
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    use_image(c, st->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    use_buffer(c, dst, NVG_ACCESS_TRANSFER_WRITE);
    VkBufferImageCopy rg = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { w, h, 1 } };
    to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->buffer, 1, &rg);
    const int r = submit3(d, c, outs_after);
    if (r == NVG_CB_COMPLETED) memcpy(out, dst->contents, (size_t)w * h * 4);
    nvg_buffer_destroy(d, dst);
    return r;
}
static int g_after;
static void after_fn(void *ctx) { (void)ctx; g_after++; }


/* A texture over a buffer the driver cannot alias (K1 0648: WindowServer's rows of 32/64/192/1984 B, offset 1968): the
 * copy route keeps a private image in step: a use reads the buffer's rows, a write lands back in them. */
static void buffer_view_test(void)
{
    char why[600];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_bview", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    CHECK(d != NULL);
    if (!d) return;
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    enum { W = 36, H = 16, ROW = 192, OFF = 1968 };
    struct nvg_texture_desc td = tdesc(BGRA8, W, H);
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(d, OFF + (uint64_t)ROW * (H - 1) + W * 4, NVG_STORAGE_SHARED, &b) == 0 && b);
    struct nvg_buffer_view *v = NULL;
    CHECK(nvg_present_buffer_view_create(d, &td, b, OFF, ROW, &v, why, sizeof why) == -1 && !v);   /* not attached */
    struct nvg_present_kernel k = { NULL, NULL, NULL, NULL, NULL, NULL, c_seed, NULL, k_log, 0, c_begin, c_end, c_retain, c_release, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &k) == 0);
    CHECK(nvg_present_buffer_view_create(d, &td, b, OFF + 1, ROW, &v, why, sizeof why) == -1 && !v);   /* not in texels */
    CHECK(nvg_present_buffer_view_create(d, &td, b, OFF + 4, ROW, &v, why, sizeof why) == -1 && !v);   /* past the end */
    { struct nvg_texture_desc tb = td; tb.type = NVG_TEX_BUFFER; tb.height = 1;   /* no image to copy into */
      CHECK(nvg_present_buffer_view_create(d, &tb, b, OFF, ROW, &v, why, sizeof why) == -1 && !v && strstr(why, "2D")); }
    int r = nvg_present_buffer_view_create(d, &td, b, OFF, ROW, &v, why, sizeof why);
    if (r) fprintf(stderr, "  buffer view: %s\n", why);
    CHECK(r == 0 && v && nvg_present_buffer_view_texture(v));
    if (!v || !q || !b) { if (q) nvg_cq_destroy(q); nvg_device_destroy(d); return; }
    struct nvg_texture *t = nvg_present_buffer_view_texture(v);
    uint8_t *m = (uint8_t *)b->contents;
    for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W * 4; x++) m[OFF + y * ROW + x] = (uint8_t)(x * 3u + y * 11u);
    struct nvg_surface_texture fake = { 0 }; fake.tex = t;
    uint8_t px[W * H * 4];
    CHECK(read_all(d, q, &fake, W, H, px, 0) == NVG_CB_COMPLETED);
    { int ok = 1; for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W * 4; x++) if (px[y * W * 4 + x] != (uint8_t)(x * 3u + y * 11u)) ok = 0; CHECK(ok); }
    m[OFF + 5] = 0xAB;                                      /* a CPU write to the buffer: the next use sees it */
    CHECK(read_all(d, q, &fake, W, H, px, 0) == NVG_CB_COMPLETED && px[5] == 0xAB);
    /* a GPU write to the texture lands in the buffer's rows, the padding between them untouched */
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(d, "vkCmdClearColorImage");
    m[OFF + W * 4] = 0x77;
    {
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, t, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
        VkClearColorValue cv = { .float32 = { 1.0f, 0.0f, 0.0f, 1.0f } };
        VkImageSubresourceRange sr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        clear(nvg_cb_vk(nvg_cmd_cb(c)), t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cv, 1, &sr);
        CHECK(submit3(d, c, 0) == NVG_CB_COMPLETED);
    }
    CHECK(m[OFF + 2] == 0xFF && m[OFF + 0] == 0 && m[OFF + (H - 1) * ROW + 2] == 0xFF && m[OFF + W * 4] == 0x77);
    nvg_present_buffer_view_destroy(d, v);
    {   /* A8Unorm (CoreText's glyph rows, K1 15-dic: 64 B rows the driver lays at 128): copied by rows as R8 */
        struct nvg_texture_desc ta = tdesc(A8, 25, 19);
        struct nvg_buffer_view *va = NULL;
        int ra = nvg_present_buffer_view_create(d, &ta, b, 256, 64, &va, why, sizeof why);
        if (ra) fprintf(stderr, "  A8 buffer view: %s\n", why);
        CHECK(ra == 0 && va && nvg_present_buffer_view_texture(va));
        if (va) {
            for (uint32_t y = 0; y < 19; y++) for (uint32_t x = 0; x < 25; x++) m[256 + y * 64 + x] = (uint8_t)(x + y * 7u);
            struct nvg_surface_texture fa = { 0 }; fa.tex = nvg_present_buffer_view_texture(va);
            uint8_t pa[25 * 19 * 4];
            CHECK(read_all(d, q, &fa, 25, 19, pa, 0) == NVG_CB_COMPLETED);
            { int ok = 1; for (uint32_t y = 0; y < 19; y++) for (uint32_t x = 0; x < 25; x++) if (pa[y * 25 + x] != (uint8_t)(x + y * 7u)) ok = 0; CHECK(ok); }
            nvg_present_buffer_view_destroy(d, va);
        }
    }
    nvg_buffer_destroy(d, b);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}
/* An app's GPU write to a plane NVGA knows: the seed does not move, but only the video memory is valid (NVGA's SURF_STATE).
 * The P3 image is copied in again (the CPU lock pages the plane off, so its system copy is valid again), and not again until
 * the next GPU write: WindowServer's menus and app windows stay current (K1 11-dic: apps did not refresh until reopened). */
static void cpu_gpu_newer_test(void)
{
    char why[600];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_gpu_newer", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    CHECK(d != NULL);
    if (!d) return;
    K.d = d;
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (!q) { nvg_device_destroy(d); return; }
    enum { W = 36, H = 16, ROW = 160 };
    struct nvg_texture_desc td = tdesc(BGRA8, W, H);
    struct nvg_surface_plane pl = one_plane(71, W, H, ROW, 4);
    struct nvg_present_kernel k = { NULL, k_vram_fd, k_close, k_state, k_dirty, k_hold, c_seed, k_refresh, k_log, 0, c_begin, c_end, c_retain, c_release, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &k) == 0);
    k_surface(71, 0);                                           /* NVGA knows the plane but grants none of it: the CPU route */
    struct plane_k *x71 = find(71, 0);
    x71->reserved = 4096; x71->refuse_grant = 1;
    struct cpu_plane *c71 = cp_add(71, (size_t)ROW * H);
    struct nvg_surface_texture *st = NULL;
    int r = nvg_present_texture_create(d, &td, &pl, &st, why, sizeof why);
    if (r || !st || !st->cpu) fprintf(stderr, "  gpu newer: %s\n", why);
    CHECK(r == 0 && st && st->cpu);
    if (!st || !st->cpu) { nvg_cq_destroy(q); nvg_device_destroy(d); return; }
    {   /* V9: the same plane mapped nowhere in this process (a protected surface): NVGA refuses it; the CPU route still
         * makes the texture (SkyLight aborts on nil) and says by name that it cannot carry it */
        struct nvg_surface_plane prot = one_plane(72, W, H, ROW, 4); prot.no_cpu = 1;
        k_surface(72, 0);
        struct plane_k *x72 = find(72, 0);
        x72->reserved = 4096; x72->refuse_grant = 1;
        cp_add(72, (size_t)ROW * H);
        struct nvg_surface_texture *sp = NULL;
        g_logs_protected = 0;
        CHECK(nvg_present_texture_create(d, &td, &prot, &sp, why, sizeof why) == 0 && sp && sp->cpu && g_logs_protected == 1);
        if (sp) nvg_present_texture_destroy(d, sp);
    }
    uint8_t px[W * H * 4];
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && nvg_present_stats(d).cpu_uploads == 1);
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && nvg_present_stats(d).cpu_uploads == 1);   /* nothing changed */
    x71->valid_vram = 1;                                        /* the app's GPU wrote it: only the video memory is valid */
    cp_write_noseed(c71, 3, 0x5A);                              /* (the page-off the lock does brings the new bytes) */
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && nvg_present_stats(d).cpu_uploads == 2 && px[3] == 0x5A);
    CHECK(x71->valid_vram == 0);                                /* paged off: both copies valid again */
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && nvg_present_stats(d).cpu_uploads == 2);
    x71->valid_vram = 1;
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && nvg_present_stats(d).cpu_uploads == 3);
    nvg_present_texture_destroy(d, st);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}

static void cpu_route_tests(void)
{
    char why[600];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_cpu", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    CHECK(d != NULL);
    if (!d) return;
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (!q) { nvg_device_destroy(d); return; }
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(d, "vkCmdClearColorImage");
    enum { W = 36, H = 16, ROW = 160 };
    struct nvg_texture_desc td = tdesc(BGRA8, W, H);
    struct nvg_surface_plane pl = one_plane(70, W, H, ROW, 4);
    struct nvg_surface_texture *st = NULL;
    /* no kernel side yet: refused; a kernel side that is half NVGA's, or has no CPU functions, is refused */
    CHECK(nvg_present_texture_create(d, &td, &pl, &st, why, sizeof why) == -1 && !st);
    struct nvg_present_kernel bad = { NULL, NULL, NULL, NULL, NULL, NULL, c_seed, NULL, k_log, 0, c_begin, NULL, NULL, NULL, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &bad) == -1);                 /* CPU route needs both lock calls */
    bad.cpu_end = c_end; bad.vram_fd = k_vram_fd;
    CHECK(nvg_present_attach(d, &bad) == -1);                 /* some of NVGA's functions, not all */
    struct nvg_present_kernel k = { NULL, NULL, NULL, NULL, NULL, NULL, c_seed, NULL, k_log, 0, c_begin, c_end, c_retain, c_release, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &k) == 0 && nvg_present_attach(d, &k) == 0);
    struct nvg_present_kernel other = k; other.cpu_end = NULL;
    CHECK(nvg_present_attach(d, &other) == -1);

    /* 1. a plane NVGA never held gets a private image by the CPU route, with the reasons in the log */
    struct cpu_plane *c70 = cp_add(70, (size_t)ROW * H);
    for (uint32_t i = 0; i < ROW * H; i++) c70->mem[i] = (uint8_t)(i * 7u + 3u);
    const unsigned logs = K.logs;
    int r = nvg_present_texture_create(d, &td, &pl, &st, why, sizeof why);
    if (r) fprintf(stderr, "  cpu route: %s\n", why);
    CHECK(r == 0 && st && st->cpu && st->tex && !st->buf && !st->memory && st->users == 1 && !strncmp(why, "ok (CPU route)", 14));
    CHECK(K.logs == logs + 1 && strstr(K.last_log, "IOSurface 70 plane 0") && strstr(K.last_log, "CPU route") &&
          strstr(K.last_log, "NVGAccelerator"));
    CHECK(cp_retained == 1 && nvg_present_stats(d).cpu_textures == 1 && nvg_present_stats(d).textures == 1);
    if (!st) { nvg_cq_destroy(q); nvg_device_destroy(d); return; }

    /* 2. the first use copies the plane in (rows of 40 texels into an image of 36); an unchanged seed does not again */
    uint8_t px[W * H * 4];
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED);
    {
        int ok = 1;
        for (uint32_t y = 0; y < H; y++)
            for (uint32_t x = 0; x < W * 4; x++) if (px[y * W * 4 + x] != (uint8_t)((y * ROW + x) * 7u + 3u)) ok = 0;
        CHECK(ok);
    }
    struct nvg_present_stats s = nvg_present_stats(d);
    CHECK(s.cpu_uploads == 1 && s.cpu_upload_bytes == (uint64_t)W * 4 * H && cp_locks_r == 1 && c70->open_r == 0);
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED);
    CHECK(nvg_present_stats(d).cpu_uploads == 1);              /* the seed did not move */
    /* a CPU write to the surface (another process, or IOSurfaceLock): the next use copies again */
    cp_write(c70, 5, 0xAB);
    CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && px[5] == 0xAB && nvg_present_stats(d).cpu_uploads == 2);
    /* a plane the CPU cannot lock refuses the command buffer, with the reason and one log line */
    cp_write(c70, 6, 0xCD); c70->fail_r = 1;
    {
        const unsigned l2 = K.logs;
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, st->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        CHECK(nvg_cmd_commit_hooks(c) == -1 && nvg_cmd_error(c) && strstr(nvg_cmd_error_text(c), "could not lock the plane"));
        nvg_cmd_release(c);
        CHECK(K.logs == l2 + 1);
    }
    c70->fail_r = 0;

    /* 3. a command buffer that writes it: after completion the pixels are in the plane's pages, the rows' padding is the
     *    surface's, and the seed the write lock left is the image's own (no copy back in) */
    {
        const uint64_t outs0 = nvg_present_stats(d).cpu_outs;
        const uint32_t seed0 = c70->seed;
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, st->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
        VkClearColorValue red = { .float32 = { 1.0f, 0.0f, 0.0f, 1.0f } };   /* BGRA8 bytes 00 00 ff ff */
        VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        clear(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
        g_after = 0;
        CHECK(nvg_present_after_out(c, after_fn, NULL) == 0);
        CHECK(submit3(d, c, outs0 + 1) == NVG_CB_COMPLETED);
        for (int i = 0; i < 2000 && !g_after; i++) { struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }
        CHECK(g_after == 1);                                   /* the work queued after the copy out ran, once */
        CHECK(nvg_present_stats(d).cpu_outs == outs0 + 1 && c70->seed == seed0 + 1 && c70->open_w == 0 && cp_locks_w == 1);
        int pxok = 1, pad = 1;
        for (uint32_t y = 0; y < H; y++)
            for (uint32_t x = 0; x < ROW; x++) {
                const uint8_t v = c70->mem[y * ROW + x];
                if (x < W * 4) { if (v != ((x % 4) < 2 ? 0x00 : 0xff)) pxok = 0; }
                else if (v != (uint8_t)((y * ROW + x) * 7u + 3u)) pad = 0;
            }
        CHECK(pxok && pad);
        const uint64_t up = nvg_present_stats(d).cpu_uploads;
        CHECK(read_all(d, q, st, W, H, px, 0) == NVG_CB_COMPLETED && px[2] == 0xff && nvg_present_stats(d).cpu_uploads == up);
        /* the copies went straight between the image and the plane's pages (the driver imports them), unless
         * NVG_P3_DIRECT=0 (the script's second run): then all of them through the CPU */
        const struct nvg_present_stats sd = nvg_present_stats(d);
        const char *de = getenv("NVG_P3_DIRECT");
        if (de && de[0] == '0') CHECK(sd.cpu_direct_in == 0 && sd.cpu_direct_out == 0 && sd.cpu_direct_refused == 0);
        else CHECK(sd.cpu_direct_in == sd.cpu_uploads && sd.cpu_direct_out == sd.cpu_outs && sd.cpu_direct_refused == 0);
    }
    /* the copy out cannot lock: counted and logged, the image is marked out of step (copied in again next) */
    {
        const uint64_t failed0 = nvg_present_stats(d).cpu_out_failed;
        c70->fail_w = 1;
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, st->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
        VkClearColorValue blue = { .float32 = { 0.0f, 0.0f, 1.0f, 1.0f } };
        VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        clear(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &blue, 1, &all);
        CHECK(submit3(d, c, failed0 + nvg_present_stats(d).cpu_outs + 1) == NVG_CB_COMPLETED);
        CHECK(nvg_present_stats(d).cpu_out_failed == failed0 + 1 && !st->synced);
        c70->fail_w = 0;
    }

    /* 4. the same (surface, plane, descriptor) shares the image; with no texture left it is kept, and found again */
    struct nvg_surface_texture *st2 = NULL;
    CHECK(nvg_present_texture_create(d, &td, &pl, &st2, why, sizeof why) == 0 && st2 == st && st->users == 2);
    CHECK(nvg_present_stats(d).cpu_shared == 1 && nvg_present_stats(d).cpu_textures == 1 && cp_retained == 1);
    nvg_present_texture_destroy(d, st2);
    nvg_present_texture_destroy(d, st);
    CHECK(st->users == 0 && nvg_present_stats(d).textures == 1 && cp_released == 0);   /* kept, and the surface with it */
    struct nvg_texture_desc td2 = td; td2.usage |= NVG_TEX_USAGE_WRITE;
    CHECK(nvg_present_texture_create(d, &td2, &pl, &st2, why, sizeof why) == 0 && st2 != st);   /* another descriptor: another image */
    nvg_present_texture_destroy(d, st2);
    CHECK(nvg_present_texture_create(d, &td, &pl, &st2, why, sizeof why) == 0 && st2 == st && st->users == 1);
    CHECK(nvg_present_stats(d).cpu_shared == 2);
    nvg_present_texture_destroy(d, st);

    /* 5. what the CPU route cannot hold is refused with its reason, and what it holds always gets a texture */
    struct nvg_surface_texture *bad_st = NULL;
    struct nvg_texture_desc t3 = td; t3.mip_levels = 3;
    CHECK(nvg_present_texture_create(d, &t3, &pl, &bad_st, why, sizeof why) == -1 && !bad_st && strstr(why, "CPU route failed too"));
    struct nvg_texture_desc big = tdesc(BGRA8, ROW, H);
    CHECK(nvg_present_texture_create(d, &big, &pl, &bad_st, why, sizeof why) == -1 && !bad_st && strstr(why, "does not fit"));
    struct nvg_texture_desc f16 = tdesc(RGBA16F, W, H);
    CHECK(nvg_present_texture_create(d, &f16, &pl, &bad_st, why, sizeof why) == -1 && !bad_st && strstr(why, "bytes a texel"));
    /* the plane's bytes a row read as another texel (R8 four times as wide): the CPU route holds it too */
    struct nvg_texture_desc r8w = tdesc(R8, W * 4, H);
    struct nvg_surface_texture *r8_st = NULL;
    CHECK(nvg_present_texture_create(d, &r8w, &pl, &r8_st, why, sizeof why) == 0 && r8_st);
    if (r8_st) nvg_present_texture_destroy(d, r8_st);

    /* 6. the cache is bounded: more idle images than NVG_PRESENT_P3_KEEP_MAX lose the oldest; after NVG_PRESENT_P3_KEEP_NS
     *    the rest go at the next texture */
    {
        struct nvg_texture_desc ts = tdesc(BGRA8, 8, 8);
        struct nvg_surface_texture *v[NVG_PRESENT_P3_KEEP_MAX + 6] = { 0 };
        const uint64_t ev0 = nvg_present_stats(d).cpu_evicted;
        const unsigned n = NVG_PRESENT_P3_KEEP_MAX + 6;
        for (unsigned i = 0; i < n; i++) {
            struct nvg_surface_plane ps = one_plane(100 + i, 8, 8, 32, 4);
            cp_add(100 + i, 32 * 8);
            CHECK(nvg_present_texture_create(d, &ts, &ps, &v[i], why, sizeof why) == 0 && v[i] && v[i]->cpu);
        }
        for (unsigned i = 0; i < n; i++) nvg_present_texture_destroy(d, v[i]);
        CHECK(nvg_present_stats(d).cpu_evicted > ev0);
        struct timespec ts5 = { NVG_PRESENT_P3_KEEP_NS / 1000000000ull, 300000000 };
        nanosleep(&ts5, NULL);
        struct nvg_surface_plane p0 = one_plane(100, 8, 8, 32, 4);
        struct nvg_surface_texture *y = NULL;
        CHECK(nvg_present_texture_create(d, &ts, &p0, &y, why, sizeof why) == 0 && y);
        CHECK(nvg_present_stats(d).textures == 1);               /* this one: every idle image expired */
        nvg_present_texture_destroy(d, y);
        /* an image larger than the cache's bytes (64 MiB) is not kept once idle: 4096x4096 BGRA is 64 MiB, plus a row more */
        struct nvg_texture_desc tb = tdesc(BGRA8, 4096, 4112);
        struct nvg_surface_plane pb = one_plane(300, 4096, 4112, 4096 * 4, 4);
        cp_add(300, (size_t)4096 * 4 * 4112);
        struct nvg_surface_texture *bg = NULL;
        const uint64_t ev1 = nvg_present_stats(d).cpu_evicted;
        CHECK(nvg_present_texture_create(d, &tb, &pb, &bg, why, sizeof why) == 0 && bg);
        nvg_present_texture_destroy(d, bg);
        CHECK(nvg_present_stats(d).cpu_evicted > ev1 && nvg_present_stats(d).textures == 0);   /* the oldest first, then it */
    }
    CHECK(cp_released > 0 && cp_retained > cp_released - 1);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);                                       /* the idle images go with the device */
    CHECK(cp_released == cp_retained);
    for (unsigned i = 0; i < ncp; i++) free(CP[i].mem);
}

/* B5: the planes' memory is NVGA's (here a second device's): after a loss the rebuilt device imports each plane again,
 * the exact texture's image is made again on it (its pixels are the plane's)  */
static void rebuild_test(void)
{
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_kernel", NULL, 0 };
    struct nvg_device *kd = nvg_device_create(&info, why, sizeof why);
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    info.app = "test_present";
    struct nvg_device *d = kd ? nvg_device_create(&info, why, sizeof why) : NULL;
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!kd || !d || !d->recover) {
        printf("test_present: rebuild skipped (%s)\n", d ? "no external memory fd" : why);
        if (d) nvg_device_destroy(d);
        if (kd) nvg_device_destroy(kd);
        return;
    }
    memset(K.planes, 0, sizeof K.planes); K.nplanes = 0; K.nev = 0;
    K.d = d; K.kd = kd;
    struct nvg_present_kernel k = { NULL, k_vram_fd, k_close, k_state, k_dirty, k_hold, k_seed, k_refresh, k_log, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &k) == 0);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(d, "vkCmdClearColorImage");
    PFN_vkCmdCopyImageToBuffer to_buffer = NULL;
    k_surface(70, 0);
    struct nvg_texture_desc t64 = tdesc(BGRA8, 64, 32);
    struct nvg_surface_plane s70 = one_plane(70, 64, 32, 256, 4);
    struct nvg_surface_texture *a = NULL;
    CHECK(nvg_present_texture_create(d, &t64, &s70, &a, why, sizeof why) == 0 && a);
    struct nvg_buffer *out = NULL;
    CHECK(nvg_buffer_create(d, 256u * 32, NVG_STORAGE_SHARED, &out) == 0 && out);
    if (!q || !a || !out) goto done;
    int held = 0;
    {   /* the exact texture red, through the GPU */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, a->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
        VkClearColorValue red = { .float32 = { 1, 0, 0, 1 } };
        VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        clear(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
        CHECK(submit(c, &held) == NVG_CB_COMPLETED);
        wait_released(70, 0);
    }
    {   /* a write whose hold could not be released (the fault case): the rebuild releases it */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, a->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
        VkClearColorValue red = { .float32 = { 1, 0, 0, 1 } };
        VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        clear(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &red, 1, &all);
        K.fail_cancel = 1;
        const uint64_t refused = nvg_present_stats(d).release_refused;
        CHECK(submit(c, &held) == NVG_CB_COMPLETED && held == 1);
        for (int i = 0; i < 2000 && nvg_present_stats(d).release_refused == refused; i++) { struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }
    }
    K.fail_cancel = 0;
    CHECK(holds_out(70, 0) == 1);
    nvg_pq_test_lose(nvg_device_queue(d));
    const int rb = nvg_device_rebuild(d, why, sizeof why);
    CHECK(holds_out(70, 0) == 0);
    to_buffer = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(d, "vkCmdCopyImageToBuffer");   /* the new device's */
    printf("test_present: rebuild %d (%s)\n", rb, why);
    CHECK(rb == 0);
    if (rb) goto done;
    CHECK(a->memory && a->tex->image);
    {   /* the plane's pixels through the new image */
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        use_image(c, a->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
        use_buffer(c, out, NVG_ACCESS_TRANSFER_WRITE);
        VkBufferImageCopy r = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { 64, 32, 1 } };
        to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->buffer, 1, &r);
        CHECK(submit(c, &held) == NVG_CB_COMPLETED);
        wait_released(70, 0);
        int ok = 1;
        for (uint32_t i = 0; i < 64 * 32; i++) { const uint8_t *px = (const uint8_t *)out->contents + i * 4u; ok &= px[0] == 0 && px[1] == 0 && px[2] == 0xff && px[3] == 0xff; }
        CHECK(ok);
    }
done:
    if (a) nvg_present_texture_destroy(d, a);
    nvg_buffer_destroy(d, out);
    if (q) nvg_cq_destroy(q);
    nvg_device_destroy(d);
    free_planes(kd);
    nvg_device_destroy(kd);
    K.kd = NULL; K.d = NULL;
}

/* ---- B5 on a driver that hands the values of freed memory handles out again ------------------------------------- */
/* What NVIDIA's did on the RTX 5050 (reinicio34, 25-dic, a real fault in an app): on the new device one of the core's
 * memories got the handle value an IOSurface import had on the old one, the rebuild took that import's texture for one
 * on the device's own memory, made it again there, and presentation could not give it its plane back ("package slot 3:
 * rebuild failed"; the app crashed in the half-made device). A handle of lavapipe is the address of its object, so the
 * host allocator given to the instance decides the handle values: this one keeps every freed object of the size of a
 * VkDeviceMemory and gives the oldest out again. Nothing of the driver is replaced, and it is run without the
 * validation layer, whose handles are its own counters. */
struct ra_hdr { void *base; size_t size; };
static struct {
    pthread_mutex_t mu;
    size_t size;                                              /* of the driver's VkDeviceMemory object; 0: not known */
    int learn; struct { void *p; size_t n; } seen[32]; unsigned nseen;
    void *q[1024]; unsigned nq;                               /* freed objects of that size, oldest first */
    void *given[1024]; unsigned ngiven;                       /* the ones given out again */
} RA = { .mu = PTHREAD_MUTEX_INITIALIZER };
static void *VKAPI_CALL ra_alloc(void *user, size_t size, size_t align, VkSystemAllocationScope scope)
{
    (void)user; (void)scope;
    if (align < sizeof(void *)) align = sizeof(void *);
    void *p = NULL;
    pthread_mutex_lock(&RA.mu);
    if (RA.size && size == RA.size)
        for (unsigned i = 0; i < RA.nq && !p; i++)
            if (!((uintptr_t)RA.q[i] & (align - 1))) {
                p = RA.q[i];
                memmove(&RA.q[i], &RA.q[i + 1], (RA.nq - i - 1) * sizeof RA.q[0]); RA.nq--;
                if (RA.ngiven < 1024) RA.given[RA.ngiven++] = p;
            }
    if (!p) {
        void *base = malloc(sizeof(struct ra_hdr) + align + size);
        if (base) {
            p = (void *)(((uintptr_t)base + sizeof(struct ra_hdr) + align - 1) & ~(uintptr_t)(align - 1));
            ((struct ra_hdr *)p)[-1] = (struct ra_hdr){ base, size };
        }
    }
    if (p && RA.learn && RA.nseen < 32) { RA.seen[RA.nseen].p = p; RA.seen[RA.nseen++].n = size; }
    pthread_mutex_unlock(&RA.mu);
    return p;
}
static void VKAPI_CALL ra_free(void *user, void *p)
{
    (void)user;
    if (!p) return;
    const struct ra_hdr h = ((struct ra_hdr *)p)[-1];
    pthread_mutex_lock(&RA.mu);
    const int keep = RA.size && h.size == RA.size && RA.nq < 1024;
    if (keep) RA.q[RA.nq++] = p;
    pthread_mutex_unlock(&RA.mu);
    if (!keep) free(h.base);
}
static void *VKAPI_CALL ra_realloc(void *user, void *orig, size_t size, size_t align, VkSystemAllocationScope scope)
{
    if (!orig) return ra_alloc(user, size, align, scope);
    if (!size) { ra_free(user, orig); return NULL; }
    const size_t old = ((struct ra_hdr *)orig)[-1].size;
    void *n = ra_alloc(user, size, align, scope);
    if (n) { memcpy(n, orig, old < size ? old : size); ra_free(user, orig); }
    return n;
}
static const VkAllocationCallbacks RA_CB = { NULL, ra_alloc, ra_realloc, ra_free, NULL, NULL };
static VkResult VKAPI_CALL ra_create_instance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a, VkInstance *out)
{
    (void)a;
    return vkCreateInstance(ci, &RA_CB, out);
}
static void VKAPI_CALL ra_destroy_instance(VkInstance i, const VkAllocationCallbacks *a) { (void)a; vkDestroyInstance(i, &RA_CB); }
static PFN_vkVoidFunction VKAPI_CALL ra_gipa(VkInstance i, const char *name)
{
    if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)ra_create_instance;
    if (!strcmp(name, "vkDestroyInstance")) return (PFN_vkVoidFunction)ra_destroy_instance;
    return vkGetInstanceProcAddr(i, name);
}
/* every freed object out for good: what is freed from here on is what is given out again first */
static void ra_drain(void)
{
    pthread_mutex_lock(&RA.mu);
    for (unsigned i = 0; i < RA.nq; i++) free(((struct ra_hdr *)RA.q[i])[-1].base);
    RA.nq = 0; RA.ngiven = 0;
    pthread_mutex_unlock(&RA.mu);
}
static int ra_in(void *const *v, const unsigned *n, const void *p)
{
    int in = 0;
    pthread_mutex_lock(&RA.mu);
    for (unsigned i = 0; i < *n && !in; i++) in = v[i] == p;
    pthread_mutex_unlock(&RA.mu);
    return in;
}
static int ra_queued(const void *p) { return ra_in(RA.q, &RA.nq, p); }
static int ra_given(const void *p) { return ra_in(RA.given, &RA.ngiven, p); }
static void ra_wait_queued(struct nvg_device *d, const void *p)
{
    for (int i = 0; i < 2000 && !ra_queued(p); i++) { nvg_device_collect(d); struct timespec ts = { 0, 1000000 }; nanosleep(&ts, NULL); }
}
/* GPU: the texture all of one red; then what the plane's own memory (the kernel's) holds at its first texel */
static int reuse_clear(struct nvg_device *d, struct nvg_cq *q, struct nvg_surface_texture *a, uint32_t surface, uint8_t red)
{
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(d, "vkCmdClearColorImage");
    int held = 0;
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    use_image(c, a->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    VkClearColorValue v = { .float32 = { red / 255.0f, 0, 0, 1 } };
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    clear(nvg_cb_vk(nvg_cmd_cb(c)), a->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &v, 1, &all);
    const int st = submit(c, &held);
    wait_released(surface, 0);
    return st;
}
static int reuse_plane_red(uint32_t surface)
{
    struct nvg_device *kd = K.kd;
    void *m = NULL;
    int red = -1;
    if (!find(surface, 0) || !find(surface, 0)->memory) return -1;
    if (!kd->vk.MapMemory(nvg_device_vk(kd), find(surface, 0)->memory, 0, VK_WHOLE_SIZE, 0, &m) && m) {
        const uint8_t *px = m;
        red = px[0] == 0 && px[1] == 0 && px[3] == 0xff ? px[2] : -2;
        ((PFN_vkUnmapMemory)nvg_dev_proc(kd, "vkUnmapMemory"))(nvg_device_vk(kd), find(surface, 0)->memory);
    }
    return red;
}
static void rebuild_reuse_test(void)
{
    enum { NS = 12, NB = 6 };
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_kernel", NULL, 0 };
    struct nvg_device *kd = nvg_device_create(&info, why, sizeof why);
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    info.app = "test_present"; info.gipa = ra_gipa;
    struct nvg_device *d = kd ? nvg_device_create(&info, why, sizeof why) : NULL;
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!kd || !d || !d->recover) {
        printf("test_present: rebuild with handle values given out again skipped (%s)\n", d ? "no external memory fd" : why);
        if (d) nvg_device_destroy(d);
        if (kd) nvg_device_destroy(kd);
        ra_drain();
        return;
    }
    memset(K.planes, 0, sizeof K.planes); K.nplanes = 0; K.nev = 0;
    K.d = d; K.kd = kd;
    struct nvg_present_kernel k = { NULL, k_vram_fd, k_close, k_state, k_dirty, k_hold, k_seed, k_refresh, k_log, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    CHECK(nvg_present_attach(d, &k) == 0);
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_surface_texture *a[NS + 1] = { NULL };
    struct nvg_buffer *b[NB] = { NULL }, *big = NULL;   /* b: buffers of the device, each on a memory of its own but the first */
    VkDeviceMemory was[NS];
    uint64_t key = 0;
    {   /* the size of the driver's memory object: the one whose address is the handle */
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, 4096, 0 };
        VkDeviceMemory pm = VK_NULL_HANDLE;
        RA.learn = 1;
        CHECK(d->vk.AllocateMemory(d->dev, &ai, NULL, &pm) == 0);
        RA.learn = 0;
        for (unsigned i = 0; i < RA.nseen; i++) if (RA.seen[i].p == (void *)pm) RA.size = RA.seen[i].n;
        if (pm) d->vk.FreeMemory(d->dev, pm, NULL);
    }
    CHECK(RA.size != 0);   /* else this driver's handles are not its objects' addresses and the test proves nothing */
    const struct nvg_texture_desc t64 = tdesc(BGRA8, 64, 32);
    for (unsigned i = 0; i < NS; i++) {
        k_surface(100 + i, 0);
        struct nvg_surface_plane sp = one_plane(100 + i, 64, 32, 256, 4);
        CHECK(nvg_present_texture_create(d, &t64, &sp, &a[i], why, sizeof why) == 0 && a[i]);
    }
    for (unsigned i = 0; i < NB; i++) CHECK(nvg_buffer_create(d, i ? 5u << 20 : 8192, NVG_STORAGE_SHARED, &b[i]) == 0 && b[i]);
    if (!q || !RA.size) goto done;
    for (unsigned i = 0; i < NB; i++) if (!b[i]) goto done;
    for (unsigned i = 0; i < NS; i++) if (!a[i]) goto done;
    for (unsigned i = 0; i < NS; i++) {
        CHECK(reuse_clear(d, q, a[i], 100 + i, (uint8_t)(i + 1)) == NVG_CB_COMPLETED);
        CHECK(reuse_plane_red(100 + i) == (int)i + 1);
        was[i] = a[i]->memory;
    }
    uint64_t keys[NB];   /* the device's names of the memories its buffers are on: their handles before the loss */
    for (unsigned i = 0; i < NB; i++) { keys[i] = b[i]->al.memory; memset(b[i]->contents, 0x11, 4096); }
    ra_drain();
    nvg_pq_test_lose(nvg_device_queue(d));
    const int rb = nvg_device_rebuild(d, why, sizeof why);
    printf("test_present: rebuild with handle values given out again %d (%s)\n", rb, why);
    CHECK(rb == 0);
    if (rb) goto done;
    {   /* 1: a memory of the device's own buffers has, on the new device, the handle value an import had before */
        int hit = 0;
        for (unsigned i = 0; i < NS; i++) for (unsigned j = 0; j < NB; j++) hit |= was[i] == nvg_dev_memory(d, keys[j]);
        CHECK(hit);
        for (unsigned j = 0; j < NB; j++) CHECK(b[j]->al.memory == keys[j] && ((const uint8_t *)b[j]->contents)[0] == 0x11);
    }
    for (unsigned i = 0; i < NS; i++) {   /* each texture is on its own plane again: a write through it reaches the plane */
        CHECK(a[i]->memory && a[i]->tex->image);
        CHECK(reuse_clear(d, q, a[i], 100 + i, (uint8_t)(0x40 + i)) == NVG_CB_COMPLETED);
        CHECK(reuse_plane_red(100 + i) == 0x40 + (int)i);
    }
    /* 2 and 3: the value of a buffer's key (a handle of the device that is gone) given out again, first to a memory of
     * the allocator, then to an import. An import that has it now gives it back; nothing else is waiting before it. */
    for (unsigned j = 0; j < NB && !key; j++) {
        for (unsigned i = 0; i < NS && !key; i++)
            if (a[i] && a[i]->memory == (VkDeviceMemory)(uintptr_t)keys[j]) {
                key = keys[j];
                nvg_present_texture_destroy(d, a[i]); a[i] = NULL;
                ra_wait_queued(d, (void *)(uintptr_t)key);
            }
        if (!key && ra_queued((void *)(uintptr_t)keys[j])) key = keys[j];
    }
    CHECK(ra_queued((void *)(uintptr_t)key));
    pthread_mutex_lock(&RA.mu);
    unsigned there = 0;
    for (unsigned i = 0; i < RA.nq; i++)
        if (RA.q[i] == (void *)(uintptr_t)key) there = 1;
        else free(((struct ra_hdr *)RA.q[i])[-1].base);
    RA.q[0] = (void *)(uintptr_t)key; RA.nq = there; RA.ngiven = 0;
    pthread_mutex_unlock(&RA.mu);
    if (!ra_queued((void *)(uintptr_t)key)) goto done;
    {   /* 2: a new memory of the allocator is not taken for the older one whose key is its handle's value */
        CHECK(nvg_buffer_create(d, 8u << 20, NVG_STORAGE_SHARED, &big) == 0 && big);
        CHECK(ra_given((void *)(uintptr_t)key));   /* the driver did give that value out */
        if (big) {
            PFN_vkCmdFillBuffer fill = (PFN_vkCmdFillBuffer)nvg_dev_proc(d, "vkCmdFillBuffer");
            int held = 0;
            CHECK(big->al.memory != key);
            memset(big->contents, 0x22, 4096);
            struct nvg_cmd *c = nvg_cmd_create(d, q);
            use_buffer(c, big, NVG_ACCESS_TRANSFER_WRITE);
            fill(nvg_cb_vk(nvg_cmd_cb(c)), big->buffer, 0, 4096, 0x33333333u);
            CHECK(submit(c, &held) == NVG_CB_COMPLETED);
            CHECK(((const uint8_t *)big->contents)[0] == 0x33 && ((const uint8_t *)big->contents)[4095] == 0x33);
            for (unsigned j = 0; j < NB; j++) CHECK(((const uint8_t *)b[j]->contents)[0] == 0x11 && ((const uint8_t *)b[j]->contents)[4095] == 0x11);
        }
    }
    {   /* 3: an import whose handle has that value is its own memory, not the device's memory of that key */
        ra_wait_queued(d, (void *)(uintptr_t)key);
        CHECK(ra_queued((void *)(uintptr_t)key));
        pthread_mutex_lock(&RA.mu);
        RA.ngiven = 0;
        pthread_mutex_unlock(&RA.mu);
        k_surface(100 + NS, 0);
        struct nvg_surface_plane sp = one_plane(100 + NS, 64, 32, 256, 4);
        CHECK(nvg_present_texture_create(d, &t64, &sp, &a[NS], why, sizeof why) == 0 && a[NS]);
        if (a[NS]) {
            CHECK(a[NS]->memory == (VkDeviceMemory)(uintptr_t)key);
            CHECK(reuse_clear(d, q, a[NS], 100 + NS, 0x77) == NVG_CB_COMPLETED);
            CHECK(reuse_plane_red(100 + NS) == 0x77);
            for (unsigned j = 0; j < NB; j++) CHECK(((const uint8_t *)b[j]->contents)[0] == 0x11 && ((const uint8_t *)b[j]->contents)[2] == 0x11);
        }
    }
done:
    for (unsigned i = 0; i <= NS; i++) if (a[i]) nvg_present_texture_destroy(d, a[i]);
    nvg_buffer_destroy(d, big);
    for (unsigned i = 0; i < NB; i++) nvg_buffer_destroy(d, b[i]);
    if (q) nvg_cq_destroy(q);
    nvg_device_destroy(d);
    free_planes(kd);
    nvg_device_destroy(kd);
    K.kd = NULL; K.d = NULL;
    ra_drain();
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "reuse")) {
        rebuild_reuse_test();
        printf("test_present reuse: %d checks, %d failures\n", checks, failures);
        return failures != 0;
    }
    rules();
    char why[256];
    /* Holds v1 (OPEN + CANCEL) do not need the physical timeline as an fd, and lavapipe does not always offer a
     * timeline semaphore exportable as OPAQUE_FD: asking for one there is a validation error, so do not ask. */
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d || !nvg_device_caps(d)->external_memory_fd) {
        printf("test_present: no Vulkan 1.3 device with VK_KHR_external_memory_fd here (%s): device tests skipped, %d checks, "
               "%d failures\n", d ? "no external memory" : why, checks, failures);
        if (d) nvg_device_destroy(d);
        return failures != 0;
    }
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    CHECK(q != NULL);
    if (q) { device_tests(d, q); buffer_tests(d, q); nvg_cq_destroy(q); }
    /* the planes' memory is the kernel's: it goes first (an import is a VkDeviceMemory of its own) */
    free_planes(d);
    nvg_device_destroy(d);   /* destroys the texture left behind, then its memory */
    cpu_route_tests();
    cpu_gpu_newer_test();
    buffer_view_test();
    rebuild_test();
    printf("test_present: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
