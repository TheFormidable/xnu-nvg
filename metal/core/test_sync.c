/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvg_sync (package "sincronización") on Mesa lavapipe through the Khronos loader (the test's choice;
 * NVGMetal takes the driver's vkGetInstanceProcAddr). Run under the validation layer with synchronization validation
 * by test_pkg_sync.sh: every event, fence and timestamp path here must leave it silent.
 *
 *  1. events between queues: a wait committed before its signal is held, the other queue goes, the data arrives
 *  2. a wait in the middle of a command buffer: the commands before it run while it waits for the host
 *  3. host waits, timeouts, notifications, Metal's growing value, a host signal behind a pending GPU signal
 *  4. fences between encoders
 *  5. GPU and kernel times: monotonic and coherent with the host clock; sampleTimestamps
 *  6. the timestamp counter set: samples, GPU resolve, CPU resolve, samples never taken
 *  7. two devices ("processes"): events stay on their device; export/import of shared events where the device can
 * The driver's own behaviour on the RTX 5050 is the GPU probe's job (metal/frontal/tools/nvgmetal_sync.m). */
#include "nvg_sync.h"
#include "nvg_device_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d %s: ", __FILE__, __LINE__, #c); \
                           fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static void sleep_ms(int ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&t, NULL); }

static struct nvg_buffer *mk(struct nvg_device *d, uint64_t len)
{
    struct nvg_buffer *b = NULL;
    CHECK(nvg_buffer_create(d, len, NVG_STORAGE_SHARED, &b) == 0 && b, "buffer");
    return b;
}

/* commit: the frontal's order (commit hooks, then the queue); the caller keeps its reference to the nvg_cb */
static struct nvg_cb *commit(struct nvg_cmd *c)
{
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    CHECK(nvg_cmd_error(c) == 0, "%s", nvg_cmd_error_text(c) ? nvg_cmd_error_text(c) : "");
    nvg_cmd_commit_hooks(c);
    CHECK(nvg_cb_commit(cb) == 0, "commit");
    nvg_cmd_release(c);
    return cb;
}
static int done_ok(struct nvg_cb *cb)
{
    nvg_cb_wait_completed(cb);
    int ok = nvg_cb_status(cb) == NVG_CB_COMPLETED;
    return ok;
}
static uint32_t word(const struct nvg_buffer *b, size_t i) { return __atomic_load_n(&((uint32_t *)b->contents)[i], __ATOMIC_ACQUIRE); }

struct counter { pthread_mutex_t mu; int hits, lost; };
static void on_note(void *ctx, int status)
{
    struct counter *c = ctx;
    pthread_mutex_lock(&c->mu);
    if (status) c->lost++; else c->hits++;
    pthread_mutex_unlock(&c->mu);
}
static int hits(struct counter *c) { pthread_mutex_lock(&c->mu); int n = c->hits; pthread_mutex_unlock(&c->mu); return n; }

static void events(struct nvg_device *d, struct nvg_cq *q1, struct nvg_cq *q2)
{
    char why[160];
    struct nvg_event *e = nvg_event_create(d, 0, why, sizeof why);
    CHECK(e != NULL, "%s", why);
    if (!e) return;
    CHECK(nvg_event_value(e, NULL) == 0, "an event starts at 0");
    struct nvg_buffer *x = mk(d, 1 << 20), *y = mk(d, 1 << 20);

    /* 1. B (q2) waits for E=1 and copies x -> y; A (q1) fills x and signals E=1. B is committed first. */
    struct nvg_cmd *b = nvg_cmd_create(d, q2), *a = nvg_cmd_create(d, q1);
    CHECK(nvg_cmd_wait_event(b, e, 1) == 0, "wait");
    CHECK(nvg_blit_copy_buffer(b, x, 0, y, 0, 1 << 20) == 0, "copy");
    struct nvg_cb *cbb = commit(b);
    sleep_ms(20);
    CHECK(nvg_cb_status(cbb) == NVG_CB_COMMITTED, "B held (Committed) while nothing can signal E=1: %d", nvg_cb_status(cbb));
    struct nvg_cmd *o = nvg_cmd_create(d, q1);              /* q1 is not stopped by q2's hold */
    struct nvg_cb *cbo = commit(o);
    CHECK(done_ok(cbo), "another queue's work completes while B is held");
    CHECK(nvg_blit_fill_buffer(a, x, 0, 1 << 20, 0x5a) == 0, "fill");
    CHECK(nvg_cmd_signal_event(a, e, 1) == 0, "signal");
    struct nvg_cb *cba = commit(a);
    CHECK(done_ok(cba) && done_ok(cbb), "A and B complete");
    CHECK(word(y, 0) == 0x5a5a5a5au && word(y, (1 << 18) - 1) == 0x5a5a5a5au, "the data crossed the queues: %08x", word(y, 0));
    CHECK(nvg_event_value(e, NULL) == 1, "E is 1");
    nvg_cb_release(cba); nvg_cb_release(cbb); nvg_cb_release(cbo);

    /* 2. a wait in the middle: C fills x with 0x11, waits for E=5 (the host), then copies x -> y */
    struct nvg_cmd *c = nvg_cmd_create(d, q1);
    nvg_blit_fill_buffer(c, x, 0, 1 << 20, 0x11);
    nvg_cmd_wait_event(c, e, 5);
    nvg_blit_copy_buffer(c, x, 0, y, 0, 1 << 20);
    CHECK(nvg_cb_parts(nvg_cmd_cb(c)) == 2, "two parts (%u)", nvg_cb_parts(nvg_cmd_cb(c)));
    struct nvg_cb *cbc = commit(c);
    int ran = 0;
    for (int i = 0; i < 1000 && !ran; i++) { ran = word(x, 0) == 0x11111111u; if (!ran) sleep_ms(1); }
    CHECK(ran && nvg_cb_status(cbc) == NVG_CB_COMMITTED, "the fill before the wait ran while the copy waits (%d)", ran);
    CHECK(word(y, 0) == 0x5a5a5a5au, "the copy after the wait did not run");
    uint64_t k0, k1;
    nvg_cb_kernel_ns(cbc, &k0, &k1);
    CHECK(k0 && !k1, "kernelStartTime at the first part, no end yet");
    struct counter nt = { PTHREAD_MUTEX_INITIALIZER, 0, 0 };
    CHECK(nvg_event_notify(e, 5, on_note, &nt) == 0 && hits(&nt) == 0, "notify E=5");
    CHECK(nvg_event_wait(e, 5, 1000000) == 1, "a host wait times out (1 ms)");
    CHECK(nvg_event_set_value(e, 5) == 0, "host set 5");
    CHECK(done_ok(cbc) && word(y, 0) == 0x11111111u, "released by the host: the copy ran");
    CHECK(nvg_event_wait(e, 5, 0) == 0, "reached");
    for (int i = 0; i < 1000 && hits(&nt) < 1; i++) sleep_ms(1);
    CHECK(hits(&nt) == 1, "the listener ran");
    CHECK(nvg_event_notify(e, 3, on_note, &nt) == 0 && hits(&nt) == 2, "a value already reached notifies at once");
    nvg_cb_release(cbc);

    /* 3. Metal's growing value */
    CHECK(nvg_event_set_value(e, 4) == 1 && nvg_event_value(e, NULL) == 5, "a smaller host value changes nothing");
    struct nvg_cmd *lo = nvg_cmd_create(d, q2);
    nvg_cmd_signal_event(lo, e, 2);                          /* left out of the submission: Vulkan would refuse it */
    struct nvg_cb *cbl = commit(lo);
    CHECK(done_ok(cbl) && nvg_event_value(e, NULL) == 5, "a smaller GPU signal changes nothing");
    nvg_cb_release(cbl);
    /* a host signal behind a pending GPU signal: F gates G, which signals E=20; the host then sets E=25 */
    struct nvg_event *f = nvg_event_create(d, 0, why, sizeof why);
    struct nvg_cmd *g = nvg_cmd_create(d, q2), *h = nvg_cmd_create(d, q1);
    nvg_blit_fill_buffer(h, x, 0, 1 << 20, 0x22);
    nvg_cmd_signal_event(h, f, 1);
    nvg_cmd_wait_event(g, f, 1);
    nvg_cmd_signal_event(g, e, 20);
    struct nvg_cb *cbh = commit(h), *cbg = commit(g);
    nvg_cb_wait_scheduled(cbg);
    CHECK(nvg_event_set_value(e, 25) == 0, "host 25 after a pending 20");
    CHECK(nvg_event_wait(e, 25, 2000000000ull) == 0 && nvg_event_value(e, NULL) == 25, "E reaches 25 (%llu)",
          (unsigned long long)nvg_event_value(e, NULL));
    CHECK(done_ok(cbh) && done_ok(cbg), "both complete");
    nvg_cb_release(cbh); nvg_cb_release(cbg);
    /* signal then wait inside one command buffer, and a shared event used within the process */
    struct nvg_event *s = nvg_event_create(d, NVG_EVENT_SHARED, why, sizeof why);
    CHECK(s != NULL, "shared event: %s", why);
    struct nvg_cmd *sw = nvg_cmd_create(d, q1);
    nvg_blit_fill_buffer(sw, x, 0, 4096, 0x33);
    nvg_cmd_signal_event(sw, s, 7);
    nvg_cmd_wait_event(sw, s, 7);
    nvg_blit_copy_buffer(sw, x, 0, y, 0, 4096);
    struct nvg_cb *cbs = commit(sw);
    CHECK(done_ok(cbs) && word(y, 0) == 0x33333333u && nvg_event_value(s, NULL) == 7, "self signal then wait");
    nvg_cb_release(cbs);
    /* an event released while a held command buffer still names it stays alive until that one is done */
    struct nvg_event *t = nvg_event_create(d, 0, why, sizeof why);
    struct nvg_cmd *tw = nvg_cmd_create(d, q2);
    nvg_cmd_wait_event(tw, t, 1);
    struct nvg_cb *cbt = commit(tw);
    nvg_event_retain(t);
    nvg_event_release(t);
    CHECK(nvg_event_set_value(t, 1) == 0, "signal");
    nvg_event_release(t);                                    /* the command buffer still holds it */
    CHECK(done_ok(cbt), "held work done after its event's last outside reference went");
    nvg_cb_release(cbt);

    nvg_event_release(s);
    nvg_event_release(f);
    nvg_event_release(e);
    nvg_buffer_destroy(d, x); nvg_buffer_destroy(d, y);
}

/* the pooled events of the shared-event bridge: the same semaphore again, with a value above the reached one */
static void transients(struct nvg_device *d, struct nvg_cq *q)
{
    char why[160];
    uint64_t v1 = 0, v2 = 0;
    struct nvg_event *a = nvg_event_transient(d, &v1, why, sizeof why);
    CHECK(a != NULL && v1 == 1, "%s", why);
    if (!a) return;
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_signal_event(c, a, v1) == 0, "signal");
    struct nvg_cb *cb = commit(c);
    CHECK(nvg_event_wait(a, v1, 1000000000ull) == 0, "reached");
    nvg_cb_wait_completed(cb);
    nvg_cb_release(cb);
    nvg_event_recycle(a);
    struct nvg_event *b = nvg_event_transient(d, &v2, why, sizeof why);
    CHECK(b == a && v2 == 2, "recycled with the next value");
    CHECK(nvg_event_value(b, NULL) == 1, "not yet signaled");
    CHECK(nvg_event_set_value(b, v2) == 0 && nvg_event_wait(b, v2, 1000000000ull) == 0, "host signal");
    nvg_event_recycle(b);       /* left in the pool: the device's destroy releases it */
}

static void fences(struct nvg_device *d, struct nvg_cq *q)
{
    struct nvg_buffer *x = mk(d, 65536), *y = mk(d, 65536);
    struct nvg_fence fe = NVG_FENCE_INIT;
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    nvg_blit_fill_buffer(c, x, 0, 65536, 0x44);
    nvg_fence_update(&fe, NVG_STAGES_BLIT);
    CHECK(nvg_cmd_fence_wait(c, &fe, NVG_STAGES_BLIT) == 0, "fence wait");
    nvg_blit_copy_buffer(c, x, 0, y, 0, 65536);
    struct nvg_cb *cb = commit(c);
    CHECK(done_ok(cb) && word(y, 16383) == 0x44444444u, "fenced copy");
    nvg_cb_release(cb);
    struct nvg_hz_barriers b = { 0 };
    struct nvg_fence never = NVG_FENCE_INIT;
    nvg_fence_barrier(&never, NVG_STAGES_COMPUTE, &b);
    CHECK(b.src_stages == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT && b.dst_stages == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
          "a fence never seen updated waits for everything before");
    memset(&b, 0, sizeof b);
    nvg_fence_update(&never, nvg_render_stages(2, 0));
    nvg_fence_barrier(&never, nvg_render_stages(1, 0), &b);
    CHECK(b.src_stages == (VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                           VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT) &&
          (b.dst_stages & VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT), "render stages");
    CHECK(nvg_render_stages(8 | 16, 0) == 0 && nvg_render_stages(8 | 16, 1) ==
          (VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT | VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT), "object/mesh only with mesh");
    nvg_buffer_destroy(d, x); nvg_buffer_destroy(d, y);
}

static void times(struct nvg_device *d, struct nvg_cq *q)
{
    struct nvg_sync_clock clk;
    nvg_sync_clock(d, &clk);
    printf("clock: timestamps %d, calibrated %d, same clock %d, domain %d, deviation %llu ns, period %.3f ns, bits %u (%s)\n",
           clk.timestamps, clk.calibrated, clk.same_clock, (int)clk.host_domain, (unsigned long long)clk.deviation_ns,
           clk.period_ns, clk.valid_bits, clk.why);
    {   /* SEL-003: the timestamp frequency the device reports is the driver's tick rate, 0 without timestamps */
        struct nvg_sync_clock k = clk;
        k.timestamps = 1; k.period_ns = 1.0;
        CHECK(nvg_sync_timestamp_hz(&k) == 1000000000ull, "SEL-003 1 ns period");
        k.period_ns = 32.0;
        CHECK(nvg_sync_timestamp_hz(&k) == 31250000ull, "SEL-003 32 ns period");
        k.timestamps = 0;
        CHECK(nvg_sync_timestamp_hz(&k) == 0, "SEL-003 no timestamps");
        k.timestamps = 1; k.period_ns = 0;
        CHECK(nvg_sync_timestamp_hz(&k) == 0, "SEL-003 no period");
    }
    if (!clk.timestamps || !clk.calibrated) {
        printf("test_sync: GPU times not available on this device (%s): those checks skipped\n", clk.why);
        return;
    }
    struct nvg_buffer *x = mk(d, 8 << 20);
    double dev = (double)clk.deviation_ns * 1e-9 + 2e-6;
    double prev_end = 0;
    for (int i = 0; i < 4; i++) {
        double before = nvg_host_seconds(nvg_host_ns());
        struct nvg_cmd *c = nvg_cmd_create(d, q);
        nvg_blit_fill_buffer(c, x, 0, 8 << 20, (uint8_t)i);
        struct nvg_cb *cb = commit(c);
        CHECK(done_ok(cb), "done");
        double after = nvg_host_seconds(nvg_host_ns());
        double g0, g1, ks, ke;
        CHECK(nvg_sync_gpu_times(d, cb, &g0, &g1) == 0, "GPU times measured");
        nvg_sync_kernel_times(cb, &ks, &ke);
        CHECK(before <= ks && ks <= ke && ke <= after, "kernel times inside commit..completion: %.6f %.6f %.6f %.6f", before, ks, ke, after);
        CHECK(g0 <= g1, "GPU start <= end: %.9f %.9f", g0, g1);
        CHECK(g0 >= ks - dev && g1 <= after + dev, "GPU times between the submit and the completion: %.6f..%.6f in %.6f..%.6f",
              g0, g1, ks, after);
        CHECK(g0 >= prev_end - dev, "one queue: this one started after the previous ended (%.9f >= %.9f)", g0, prev_end);
        if (!i) printf("GPU time of an 8 MiB fill: %.1f us (kernel submit %.1f us)\n", (g1 - g0) * 1e6, (ke - ks) * 1e6);
        prev_end = g1;
        nvg_cb_release(cb);
    }
    uint64_t c0, t0, c1, t1, h;
    CHECK(nvg_sync_sample_timestamps(d, &c0, &t0) == 0, "sample");
    sleep_ms(2);
    CHECK(nvg_sync_sample_timestamps(d, &c1, &t1) == 0, "sample");
    CHECK(c1 > c0 && t1 > t0, "both clocks advance");
    double ratio = (double)(t1 - t0) * clk.period_ns / (double)(c1 - c0);
    CHECK(ratio > 0.98 && ratio < 1.02, "the GPU clock runs at the host's rate (%.4f)", ratio);
    CHECK(nvg_sync_ticks_to_host(d, t1, &h) == 0 && (h > c1 ? h - c1 : c1 - h) <= clk.deviation_ns * 2 + 2000,
          "ticks -> host agrees with the pair (%lld ns)", (long long)(h - c1));
    nvg_buffer_destroy(d, x);
}

static void counters(struct nvg_device *d, struct nvg_cq *q)
{
    char why[160];
    struct nvg_sync_clock clk;
    nvg_sync_clock(d, &clk);
    struct nvg_counter_buffer *cb = nvg_counter_buffer_create(d, 6, why, sizeof why);
    if (!clk.timestamps) { CHECK(!cb, "no counter buffer without timestamps"); return; }
    CHECK(cb != NULL, "%s", why);
    if (!cb) return;
    struct nvg_buffer *x = mk(d, 4 << 20), *r = mk(d, 64);
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_sample_counter(c, cb, 0, 1) == 0, "sample 0");
    nvg_blit_fill_buffer(c, x, 0, 4 << 20, 7);
    CHECK(nvg_cmd_sample_counter(c, cb, 1, 1) == 0, "sample 1");
    CHECK(nvg_cmd_sample_counter(c, cb, 3, 0) == 0, "sample 3 without barrier");
    CHECK(nvg_cmd_resolve_counters(c, cb, 0, 6, r, 8) == 0, "resolve 0..5 at offset 8");
    struct nvg_cb *k = commit(c);
    CHECK(done_ok(k), "done");
    const uint64_t *v = (const uint64_t *)r->contents;
    CHECK(v[0] == 0, "nothing before the offset");
    CHECK(v[1] != NVG_COUNTER_ERROR && v[2] != NVG_COUNTER_ERROR && v[1] <= v[2], "sample 0 <= sample 1 (%llu, %llu)",
          (unsigned long long)v[1], (unsigned long long)v[2]);
    CHECK(v[3] == NVG_COUNTER_ERROR && v[5] == NVG_COUNTER_ERROR && v[6] == NVG_COUNTER_ERROR, "samples not taken: error value");
    CHECK(v[4] != NVG_COUNTER_ERROR, "sample 3");
    uint64_t cpu[6];
    CHECK(nvg_counter_buffer_read(d, cb, 0, 6, cpu) == 0 && cpu[0] == v[1] && cpu[1] == v[2] && cpu[2] == NVG_COUNTER_ERROR &&
          cpu[3] == v[4], "CPU resolve equals the GPU's");
    uint64_t h0, h1;
    if (clk.calibrated) {
        CHECK(nvg_sync_ticks_to_host(d, v[1], &h0) == 0 && nvg_sync_ticks_to_host(d, v[2], &h1) == 0 && h1 >= h0, "to host time");
        printf("counter samples around an 4 MiB fill: %.1f us\n", (double)(h1 - h0) * 1e-3);
    }
    nvg_cb_release(k);
    /* a later command buffer resolves what the first one wrote (copied without WAIT: available by then) */
    struct nvg_buffer *r2 = mk(d, 64);
    struct nvg_cmd *c2 = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_resolve_counters(c2, cb, 0, 6, r2, 0) == 0, "later resolve");
    struct nvg_cb *k2 = commit(c2);
    CHECK(done_ok(k2), "later resolve done");
    const uint64_t *v2 = (const uint64_t *)r2->contents;
    CHECK(v2[0] == v[1] && v2[1] == v[2] && v2[2] == NVG_COUNTER_ERROR && v2[3] == v[4] && v2[5] == NVG_COUNTER_ERROR,
          "a later command buffer's resolve equals the first one's");
    nvg_cb_release(k2);
    nvg_buffer_destroy(d, r2);
    /* refusals: a sample index out of range fails the command buffer with the reason */
    struct nvg_cmd *bad = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_sample_counter(bad, cb, 6, 1) == -1 && nvg_cmd_error(bad) && strstr(nvg_cmd_error_text(bad), "index"), "refused");
    struct nvg_cb *kb = nvg_cmd_cb(bad);
    nvg_cb_retain(kb);
    nvg_cb_commit(kb);
    nvg_cmd_release(bad);
    nvg_cb_wait_completed(kb);
    nvg_cb_release(kb);
    nvg_counter_buffer_destroy(d, cb);
    nvg_buffer_destroy(d, x); nvg_buffer_destroy(d, r);
}

static void two_devices(struct nvg_device *d1, struct nvg_device *d2, struct nvg_cq *q1, struct nvg_cq *q2)
{
    (void)q2;
    char why[160];
    struct nvg_event *s1 = nvg_event_create(d1, NVG_EVENT_SHARED, why, sizeof why);
    CHECK(s1 != NULL, "%s", why);
    if (!s1) return;
    /* an event of another device is refused with the reason (Metal: undefined; NVGMetal: visible) */
    struct nvg_cmd *c = nvg_cmd_create(d2, q2);
    CHECK(nvg_cmd_wait_event(c, s1, 1) == -1 && strstr(nvg_cmd_error_text(c), "another device"), "cross-device event refused");
    struct nvg_cb *kb = nvg_cmd_cb(c);
    nvg_cb_retain(kb); nvg_cb_commit(kb); nvg_cmd_release(c); nvg_cb_wait_completed(kb); nvg_cb_release(kb);
    int fd = -1;
    VkResult r = nvg_event_export_fd(s1, &fd);
    if (!nvg_event_exportable(s1)) {
        /* no VK_KHR_external_semaphore_fd, or the driver does not export a timeline as OPAQUE_FD (CI's lavapipe) */
        CHECK(r == VK_ERROR_FEATURE_NOT_PRESENT && fd == -1, "not exportable: export refused");
        struct nvg_event *im = nvg_event_import_fd(d2, -1, why, sizeof why);
        CHECK(im == NULL, "import refused: %s", why);
        printf("test_sync: this device does not export timeline semaphores as OPAQUE_FD (external_semaphore_fd %u): "
               "export/import between processes checked as refusals only (test_queue covers the foreign-timeline holds; "
               "the GPU probe covers the driver)\n", nvg_device_caps(d1)->external_semaphore_fd);
        nvg_event_release(s1);
        return;
    }
    CHECK(r == VK_SUCCESS && fd >= 0, "export");
    struct nvg_event *s2 = nvg_event_import_fd(d2, fd, why, sizeof why);
    CHECK(s2 && nvg_event_foreign(s2), "import: %s", why);
    if (!s2) { close(fd); nvg_event_release(s1); return; }
    /* d2 waits for 3 from d1's GPU */
    struct nvg_buffer *x = mk(d1, 4096);
    struct nvg_cmd *w = nvg_cmd_create(d2, q2);
    nvg_cmd_wait_event(w, s2, 3);
    struct nvg_cb *cw = commit(w);
    sleep_ms(20);
    CHECK(nvg_cb_status(cw) == NVG_CB_COMMITTED, "held on the other device's value");
    struct nvg_cmd *g = nvg_cmd_create(d1, q1);
    nvg_blit_fill_buffer(g, x, 0, 4096, 1);
    nvg_cmd_signal_event(g, s1, 3);
    struct nvg_cb *cg = commit(g);
    CHECK(done_ok(cg) && done_ok(cw), "released across devices");
    CHECK(nvg_event_value(s2, NULL) == 3, "the imported event reads 3");
    nvg_cb_release(cg); nvg_cb_release(cw);
    nvg_buffer_destroy(d1, x);
    nvg_event_release(s2); nvg_event_release(s1);
}

static struct nvg_device *open_dev(const char *app, char *why, size_t n)
{
    struct nvg_device_info info = { vkGetInstanceProcAddr, 0, 0, app, NULL, 0 };
    struct nvg_device *d = nvg_device_create(&info, why, n);
    if (d && nvg_sync_device_init(d, why, n)) { nvg_device_destroy(d); return NULL; }
    return d;
}

/* B5: events and counter buffers on a rebuilt device keep their values and work again; a shared event keeps it lost */
static void rebuild(void)
{
    char why[256];
    setenv("NVG_RECOVER", "1", 1); setenv("NVG_RECOVER_TEST", "1", 1);
    struct nvg_device *d = open_dev("test_sync rebuild", why, sizeof why);
    unsetenv("NVG_RECOVER"); unsetenv("NVG_RECOVER_TEST");
    if (!d) { printf("test_sync: rebuild skipped (%s)\n", why); return; }
    VkResult vr;
    struct nvg_cq *q = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    struct nvg_event *e = nvg_event_create(d, 0, why, sizeof why);
    CHECK(e != NULL, "%s", why);
    struct nvg_cmd *c = nvg_cmd_create(d, q);
    CHECK(nvg_cmd_signal_event(c, e, 7) == 0, "signal 7");
    struct nvg_cb *k = commit(c);
    CHECK(done_ok(k), "signal done");
    nvg_cb_release(k);
    CHECK(nvg_event_value(e, NULL) == 7, "value 7");
    struct nvg_sync_clock clk;
    nvg_sync_clock(d, &clk);
    struct nvg_counter_buffer *cbuf = clk.timestamps ? nvg_counter_buffer_create(d, 4, why, sizeof why) : NULL;
    nvg_pq_test_lose(nvg_device_queue(d));
    int rb = nvg_device_rebuild(d, why, sizeof why);
    printf("test_sync: rebuild %d (%s)\n", rb, why);
    CHECK(rb == 0, "rebuilt: %s", why);
    if (!rb) {
        CHECK(nvg_event_value(e, NULL) == 7, "the event's value survives (%llu)", (unsigned long long)nvg_event_value(e, NULL));
        CHECK(nvg_event_set_value(e, 9) == 0 && nvg_event_value(e, NULL) == 9, "host signal on the new device");
        c = nvg_cmd_create(d, q);
        CHECK(nvg_cmd_wait_event(c, e, 9) == 0 && nvg_cmd_signal_event(c, e, 11) == 0, "wait 9, signal 11");
        if (cbuf) CHECK(nvg_cmd_sample_counter(c, cbuf, 0, 1) == 0, "a counter sample on the new device");
        k = commit(c);
        CHECK(done_ok(k), "GPU work on the new device");
        nvg_cb_release(k);
        CHECK(nvg_event_value(e, NULL) == 11, "value 11");
        struct counter n = { PTHREAD_MUTEX_INITIALIZER, 0, 0 };
        CHECK(nvg_event_notify(e, 11, on_note, &n) == 0 && hits(&n) == 1, "notification on the new device");
    }
    /* an exported event: another process holds its payload, the device stays lost */
    if (!rb && nvg_device_caps(d)->external_semaphore_fd) {
        struct nvg_event *x = nvg_event_create(d, NVG_EVENT_SHARED, why, sizeof why);
        int fd = -1;
        if (x && nvg_event_exportable(x) && nvg_event_export_fd(x, &fd) == 0) {
            close(fd);
            nvg_pq_test_lose(nvg_device_queue(d));
            CHECK(nvg_device_rebuild(d, why, sizeof why) == -1 && strstr(why, "shared"), "shared event refuses: %s", why);
        }
        if (x) nvg_event_release(x);
    }
    if (cbuf) nvg_counter_buffer_destroy(d, cbuf);
    nvg_event_release(e);
    nvg_cq_destroy(q);
    nvg_device_destroy(d);
}

int main(void)
{
    char why[256];
    struct nvg_device *d = open_dev("test_sync", why, sizeof why);
    if (!d) {
        printf("test_sync: no Vulkan 1.3 device here (%s): skipped, %d checks, %d failures\n", why, checks, failures);
        return failures != 0;
    }
    printf("device: %s, calibrated_timestamps %u, external_semaphore_fd %u\n", nvg_device_caps(d)->props.deviceName,
           nvg_device_caps(d)->calibrated_timestamps, nvg_device_caps(d)->external_semaphore_fd);
    VkResult vr;
    struct nvg_cq *q1 = nvg_cq_create(nvg_device_queue(d), 0, &vr), *q2 = nvg_cq_create(nvg_device_queue(d), 0, &vr);
    events(d, q1, q2);
    transients(d, q1);
    fences(d, q1);
    times(d, q1);
    counters(d, q2);
    struct nvg_device *d2 = open_dev("test_sync 2", why, sizeof why);
    CHECK(d2 != NULL, "second device: %s", why);
    if (d2) {
        struct nvg_cq *r2 = nvg_cq_create(nvg_device_queue(d2), 0, &vr);
        two_devices(d, d2, q1, r2);
        nvg_cq_destroy(r2);
        nvg_device_destroy(d2);
    }
    nvg_cq_destroy(q1); nvg_cq_destroy(q2);
    nvg_device_destroy(d);
    rebuild();
    printf("test_sync: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
