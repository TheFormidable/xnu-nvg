/* SPDX-License-Identifier: GPL-3.0-only */
#define _GNU_SOURCE
/* Host test of nvg_present across two processes (NVGMetal D1): an app draws into an IOSurface plane on the GPU and
 * WindowServer samples the same plane from another process, as the desktop does with every drawable.
 *
 * Two real processes, two Vulkan devices (lavapipe), one plane of video memory: the parent stands for NVGAccelerator
 * (it owns the plane's memory and hands out opaque fds of it, over a socket, as the runtime's surface token does) and
 * for WindowServer (it imports the plane too and reads it back). The child is the app: its command buffer waits for an
 * event the child sets 300 ms later, then clears the plane to green, so its write hold is out for that long. NVGA's
 * rules the processes share (holds per plane, ready, DIRTY, grants) live in shared memory under a process-shared lock:
 * the kernel double of test_present.c, cut down to what a reader needs.
 *
 * Proves: the reader's commit waits for the other task's write (SURF_STATE not ready) and then reads exactly what the
 * GPU of the other process wrote; without the wait it would read the zeros the plane started with. And the other side:
 * a reader never waits for its own holds, and a write hold that is never released stops the wait at
 * reader_timeout_ns. */
#include "nvg_present.h"
#include "nvg_device_internal.h"
#include "nvg_sync.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

static int checks, failures;
static const char *who = "parent";
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL (%s) %s:%d %s\n", who, __FILE__, __LINE__, #c); } } while (0)

enum { SURF = 42, W = 64, H = 32, ROW = 256, BGRA8 = 80 };

/* ---- NVGA's state of the plane, shared by both processes ----------------------------------------------------------- */
struct shared {
    pthread_mutex_t mu;
    uint32_t holds[8];                  /* open holds on the plane (any task) */
    uint32_t next_hold, dirty, block;
    int child_committed, child_done;    /* the test's own handshake */
};
static struct shared *S;
static struct nvg_device *D;
static int sock = -1;                   /* child: asks the parent for the plane's fd; parent: answers */
static VkDeviceMemory plane_mem;        /* parent: the plane's video memory (NVGA's) */

static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void sleep_ms(unsigned ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; nanosleep(&t, NULL); }

static int export_fd(void)
{
    PFN_vkGetMemoryFdKHR get = (PFN_vkGetMemoryFdKHR)nvg_dev_proc(D, "vkGetMemoryFdKHR");
    VkMemoryGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, plane_mem, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    int fd = -1;
    return get && !get(nvg_device_vk(D), &gi, &fd) ? fd : -1;
}
/* parent: one fd per request, by SCM_RIGHTS, until the child closes its end */
static void *serve(void *arg)
{
    (void)arg;
    char req;
    while (read(sock, &req, 1) == 1) {
        int fd = export_fd();
        char ok = fd >= 0;
        struct iovec io = { &ok, 1 };
        union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } u;
        memset(&u, 0, sizeof u);
        struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1 };
        if (fd >= 0) {
            m.msg_control = u.b; m.msg_controllen = sizeof u.b;
            struct cmsghdr *c = CMSG_FIRSTHDR(&m);
            c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof fd);
        }
        if (sendmsg(sock, &m, 0) != 1) break;
        if (fd >= 0) close(fd);
    }
    return NULL;
}
static int child_fd(void)
{
    char req = 'g', ok = 0;
    if (write(sock, &req, 1) != 1) return -1;
    struct iovec io = { &ok, 1 };
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } u;
    struct msghdr m = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = u.b, .msg_controllen = sizeof u.b };
    if (recvmsg(sock, &m, 0) != 1 || !ok) return -1;
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    int fd = -1;
    if (c && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof fd);
    return fd;
}

/* ---- the kernel side, as both processes reach it ---------------------------------------------------------------- */
static int k_vram_fd(void *ctx, uint32_t s, uint32_t p, uint64_t bytes, uint64_t alloc, uint32_t type, int *fd)
{
    (void)ctx; (void)bytes; (void)alloc; (void)type;
    if (s != SURF || p) return ENOENT;
    *fd = plane_mem ? export_fd() : child_fd();
    return *fd >= 0 ? 0 : EIO;
}
static void k_close(void *ctx, int fd) { (void)ctx; close(fd); }
static int k_state(void *ctx, struct nvga_surf_state *r)
{
    (void)ctx;
    pthread_mutex_lock(&S->mu);
    r->status = r->surface == SURF && !r->plane ? NVGA_ST_OK : NVGA_ST_NO_SURFACE;
    r->holds_open = 0;
    for (int i = 0; i < 8; i++) if (S->holds[i]) r->holds_open++;
    r->ready = r->holds_open == 0; r->block = S->block; r->grants = 2; r->bytes = 65536;
    pthread_mutex_unlock(&S->mu);
    return 0;
}
static int k_dirty(void *ctx, struct nvga_surf_share *r)
{
    (void)ctx;
    pthread_mutex_lock(&S->mu);
    S->dirty++; r->status = NVGA_ST_OK;
    pthread_mutex_unlock(&S->mu);
    return 0;
}
static int k_hold(void *ctx, struct nvga_hold_req *r)
{
    (void)ctx;
    pthread_mutex_lock(&S->mu);
    r->status = NVGA_ST_LIMIT;
    if (r->op == NVGA_HOLD_OPEN) {
        for (int i = 0; i < 8; i++) if (!S->holds[i]) { S->holds[i] = r->hold = ++S->next_hold; r->status = NVGA_ST_OK; break; }
    } else if (r->op == NVGA_HOLD_CANCEL) {
        r->status = NVGA_ST_INVALID;
        for (int i = 0; i < 8; i++) if (r->hold && S->holds[i] == r->hold) { S->holds[i] = 0; r->status = NVGA_ST_OK; }
    }
    pthread_mutex_unlock(&S->mu);
    return 0;
}
static int k_seed(void *ctx, void *owner, uint32_t *seed) { (void)ctx; (void)owner; *seed = 0; return 0; }
static int k_refresh(void *ctx, uint32_t s, uint32_t p, uint64_t bytes, uint32_t *status, uint32_t *block)
{
    (void)ctx; (void)s; (void)p; (void)bytes;
    *status = NVGA_ST_OK; *block = S->block;
    return 0;
}
static void k_log(void *ctx, const char *line) { (void)ctx; fprintf(stderr, "test_present_xproc (%s): log: %s\n", who, line); }
static unsigned holds_out(void)
{
    unsigned n = 0;
    pthread_mutex_lock(&S->mu);
    for (int i = 0; i < 8; i++) if (S->holds[i]) n++;
    pthread_mutex_unlock(&S->mu);
    return n;
}

/* ---- helpers ----------------------------------------------------------------------------------------------------- */
static struct nvg_device *mk_device(struct nvg_cq **q, uint64_t reader_timeout_ns)
{
    char why[256];
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, "test_present_xproc", NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, sizeof why);
    if (!d) { fprintf(stderr, "test_present_xproc (%s): no device: %s\n", who, why); return NULL; }
    VkResult vr;
    *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_present_kernel k = { NULL, k_vram_fd, k_close, k_state, k_dirty, k_hold, k_seed, k_refresh, k_log, reader_timeout_ns, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
    CHECK(*q && nvg_present_attach(d, &k) == 0);
    return d;
}
static struct nvg_surface_texture *plane_texture(struct nvg_device *d)
{
    char why[256];
    struct nvg_texture_desc t = { NVG_TEX_2D, BGRA8, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET,
                                  NVG_STORAGE_SHARED, 0, 0 };
    struct nvg_surface_plane p = { 0 };
    p.owner = (void *)1; p.surface = SURF; p.width = W; p.height = H; p.bytes_per_row = ROW; p.bytes_per_element = 4;
    p.element_w = p.element_h = 1; p.alloc = (uint64_t)ROW * H;
    struct nvg_surface_texture *st = NULL;
    int r = nvg_present_texture_create(d, &t, &p, &st, why, sizeof why);
    if (r) fprintf(stderr, "test_present_xproc (%s): texture: %s\n", who, why);
    CHECK(r == 0 && st);
    return st;
}
static void use_image(struct nvg_cmd *c, struct nvg_texture *t, uint64_t access, uint32_t layout)
{
    struct nvg_hz_use u = { t->rid, 0, 1, 0, 1, NVG_STAGE_TRANSFER, access, layout };
    CHECK(nvg_cmd_point(c, &u, 1) == 0);
}
/* the reader's read: the plane into a buffer; returns how long the commit (hooks) took. refused: the commit is expected
 * to have waited its bound for a write that was never confirmed complete and then to go on, reading the plane as it is */
static uint64_t read_plane(struct nvg_cq *q, struct nvg_surface_texture *st, struct nvg_buffer *out, int refused, const char **why)
{
    PFN_vkCmdCopyImageToBuffer to_buffer = (PFN_vkCmdCopyImageToBuffer)nvg_dev_proc(D, "vkCmdCopyImageToBuffer");
    struct nvg_cmd *c = nvg_cmd_create(D, q);
    use_image(c, st->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    struct nvg_hz_use u = { out->rid, 0, 0, 0, 0, NVG_STAGE_TRANSFER, NVG_ACCESS_TRANSFER_WRITE, 0 };
    CHECK(nvg_cmd_point(c, &u, 1) == 0);
    VkBufferImageCopy region = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    to_buffer(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out->buffer, 1, &region);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    const uint64_t t0 = now_ns();
    const int hr = nvg_cmd_commit_hooks(c);
    const uint64_t dt = now_ns() - t0;
    (void)refused; (void)why;   /* a writer that never finishes no longer refuses the commit (c09a739): the plane is read as it is */
    CHECK(hr == 0);
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    nvg_cb_wait_completed(cb);
    CHECK(nvg_cb_status(cb) == NVG_CB_COMPLETED);
    nvg_cb_release(cb);
    return dt;
}
static int all_green(const struct nvg_buffer *b)
{
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++) {
            const uint8_t *px = (const uint8_t *)b->contents + y * ROW + x * 4;
            if (px[0] != 0 || px[1] != 0xff || px[2] != 0 || px[3] != 0xff) return 0;
        }
    return 1;
}

/* ---- the app ----------------------------------------------------------------------------------------------------- */
static int app(void)
{
    who = "app";
    struct nvg_cq *q = NULL;
    D = mk_device(&q, 0);
    if (!D || !q) return 1;
    char why[160];
    CHECK(nvg_sync_device_init(D, why, sizeof why) == 0);
    struct nvg_event *e = nvg_event_create(D, 0, why, sizeof why);
    struct nvg_surface_texture *st = plane_texture(D);
    if (!e || !st) return 1;
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(D, "vkCmdClearColorImage");
    struct nvg_cmd *c = nvg_cmd_create(D, q);
    CHECK(nvg_cmd_wait_event(c, e, 1) == 0);   /* the GPU write stays in flight until the app sets the event */
    use_image(c, st->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    VkClearColorValue green = { .float32 = { 0.0f, 1.0f, 0.0f, 1.0f } };   /* BGRA8 bytes 00 ff 00 ff */
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    clear(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &green, 1, &all);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cmd_commit_hooks(c) == 0);       /* opens the write hold, sends DIRTY */
    CHECK(nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    CHECK(holds_out() == 1);
    pthread_mutex_lock(&S->mu); S->child_committed = 1; pthread_mutex_unlock(&S->mu);
    sleep_ms(300);
    CHECK(nvg_event_set_value(e, 1) == 0);
    nvg_cb_wait_completed(cb);
    CHECK(nvg_cb_status(cb) == NVG_CB_COMPLETED);
    nvg_cb_release(cb);
    for (int i = 0; i < 2000 && holds_out(); i++) sleep_ms(1);   /* released by the completion thread */
    CHECK(holds_out() == 0);
    nvg_present_texture_destroy(D, st);
    nvg_event_release(e);
    nvg_cq_destroy(q);
    nvg_device_destroy(D);
    close(sock);
    printf("test_present_xproc (app): %d checks, %d failures\n", checks, failures);
    fflush(stdout);   /* the app leaves by _exit */
    return failures != 0;
}

/* ---- WindowServer (and NVGA's memory) ---------------------------------------------------------------------------- */
static int window_server(pid_t child)
{
    struct nvg_cq *q = NULL;
    D = mk_device(&q, 400000000ull);   /* a write that never ends is given up after 400 ms here */
    if (!D || !q) return 1;
    /* the plane's video memory: the requirements of the texture that imports it */
    char why[256];
    struct nvg_texture_desc t = { NVG_TEX_2D, BGRA8, W, H, 1, 1, 1, 1, NVG_TEX_USAGE_READ | NVG_TEX_USAGE_RENDER_TARGET,
                                  NVG_STORAGE_SHARED, 0, 0 };
    uint64_t alloc = 0; uint32_t type = 0;
    CHECK(nvg_present_import_shape(D, &t, ROW, &alloc, &type, why, sizeof why) == 0);
    VkExportMemoryAllocateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ex, alloc, type };
    CHECK(D->vk.AllocateMemory(nvg_device_vk(D), &ai, NULL, &plane_mem) == 0);
    pthread_t server;
    pthread_create(&server, NULL, serve, NULL);
    struct nvg_surface_texture *st = plane_texture(D);
    struct nvg_buffer *out = NULL;
    CHECK(nvg_buffer_create(D, (uint64_t)ROW * H, NVG_STORAGE_SHARED, &out) == 0 && out);
    if (!st || !out) return 1;

    /* 1. the app's write is in flight (its hold is out): the read waits for it, then sees green */
    int committed = 0;
    for (int i = 0; i < 5000 && !committed; i++) {
        pthread_mutex_lock(&S->mu); committed = S->child_committed; pthread_mutex_unlock(&S->mu);
        if (!committed) sleep_ms(1);
    }
    CHECK(committed);
    const uint64_t waited = read_plane(q, st, out, 0, NULL);
    struct nvg_present_stats ps = nvg_present_stats(D);
    printf("test_present_xproc: the reader's commit waited %llu ms for the app's write\n", (unsigned long long)(waited / 1000000));
    CHECK(waited >= 150000000ull);            /* the app sets its event 300 ms after committing */
    CHECK(ps.reader_waits == 1 && ps.reader_timeouts == 0 && ps.reader_wait_ns >= 150000000ull);
    CHECK(all_green(out));                    /* without the wait: the zeros the plane started with */
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);

    /* 2. this process's own write hold: its next read does not wait for it (its queue orders them) */
    PFN_vkCmdClearColorImage clear = (PFN_vkCmdClearColorImage)nvg_dev_proc(D, "vkCmdClearColorImage");
    struct nvg_event *e = NULL;
    CHECK(nvg_sync_device_init(D, why, sizeof why) == 0 && (e = nvg_event_create(D, 0, why, sizeof why)));
    struct nvg_cmd *c = nvg_cmd_create(D, q);
    CHECK(nvg_cmd_wait_event(c, e, 1) == 0);
    use_image(c, st->tex, NVG_ACCESS_TRANSFER_WRITE, NVG_LAYOUT_TRANSFER_DST);
    VkClearColorValue green = { .float32 = { 0.0f, 1.0f, 0.0f, 1.0f } };
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    clear(nvg_cb_vk(nvg_cmd_cb(c)), st->tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &green, 1, &all);
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cmd_commit_hooks(c) == 0 && nvg_cb_commit(cb) == 0);
    nvg_cmd_release(c);
    CHECK(holds_out() == 1);
    struct nvg_cmd *r = nvg_cmd_create(D, q);   /* committed behind the held one: only its timing is looked at */
    use_image(r, st->tex, NVG_ACCESS_TRANSFER_READ, NVG_LAYOUT_TRANSFER_SRC);
    const uint64_t t0 = now_ns();
    CHECK(nvg_cmd_commit_hooks(r) == 0);
    CHECK(now_ns() - t0 < 100000000ull);         /* no wait for its own hold */
    struct nvg_cb *rcb = nvg_cmd_cb(r);
    nvg_cb_retain(rcb);
    CHECK(nvg_cb_commit(rcb) == 0);
    nvg_cmd_release(r);
    CHECK(nvg_event_set_value(e, 1) == 0);
    nvg_cb_wait_completed(cb); nvg_cb_wait_completed(rcb);
    nvg_cb_release(cb); nvg_cb_release(rcb);
    for (int i = 0; i < 2000 && holds_out(); i++) sleep_ms(1);
    CHECK(holds_out() == 0 && nvg_present_stats(D).reader_waits == 1);

    /* 3. a hold nobody releases (a writer that died before NVGA gave it up, or whose channel faulted): the read waits to
     *    the timeout once and then goes on with the plane as it is (K1 24H241: a refused command buffer sent SkyLight to
     *    the CPU route); the next read of that plane does not wait again */
    pthread_mutex_lock(&S->mu); S->holds[3] = 999; pthread_mutex_unlock(&S->mu);
    const uint64_t gave_up = read_plane(q, st, out, 1, NULL);
    ps = nvg_present_stats(D);
    CHECK(gave_up >= 400000000ull && gave_up < 2000000000ull);
    CHECK(ps.reader_waits == 2 && ps.reader_timeouts == 1);
    const uint64_t again = read_plane(q, st, out, 1, NULL);   /* the plane is known stuck: no second wait */
    ps = nvg_present_stats(D);
    CHECK(again < 100000000ull && ps.reader_waits == 2 && ps.reader_timeouts == 1);
    pthread_mutex_lock(&S->mu); S->holds[3] = 0; pthread_mutex_unlock(&S->mu);

    nvg_event_release(e);
    nvg_present_texture_destroy(D, st);
    nvg_buffer_destroy(D, out);
    shutdown(sock, SHUT_RDWR);
    pthread_join(server, NULL);
    nvg_cq_destroy(q);
    D->vk.DeviceWaitIdle(nvg_device_vk(D));
    D->vk.FreeMemory(nvg_device_vk(D), plane_mem, NULL);
    nvg_device_destroy(D);
    printf("test_present_xproc: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}

int main(void)
{
    S = mmap(NULL, sizeof *S, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (S == MAP_FAILED) return 1;
    memset(S, 0, sizeof *S);
    pthread_mutexattr_t ma;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setpshared(&ma, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&S->mu, &ma);
    S->block = 7;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv)) return 1;
    /* no Vulkan before the fork: each process makes its own instance and device */
    fflush(NULL);
    pid_t child = fork();
    if (child < 0) return 1;
    if (!child) { close(sv[0]); sock = sv[1]; _exit(app()); }
    close(sv[1]); sock = sv[0];
    return window_server(child);
}
